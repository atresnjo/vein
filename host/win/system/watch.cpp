// Hearing of changes on the disk: the source `file.watch`, for a file or a folder, and the folders the app watches as a
// whole (operation 32).
#include "../blood.h"
#include "system.h"
#pragma comment(lib, "kernel32.lib")

namespace vein::sys {
namespace {

/// Hears what changes in a folder, until it is stopped or the folder goes.
class Ear : public std::enable_shared_from_this<Ear> {
public:
    struct Change { std::wstring name; DWORD action; bool folder; };
    enum How { SOME, MANY, OVER };
    /// On the UI thread: some changes; more than could be told one by one; or that it hears nothing any more.
    using Told = std::function<void(How how, const std::vector<Change> &changes)>;
    /// Null when the folder is not there, or its disk does not tell.
    static std::shared_ptr<Ear> open(const std::wstring &folder, bool deep, DWORD what, Told told) {
        auto e = std::make_shared<Ear>();
        e->folder = folder; e->deep = deep; e->what = what; e->told = std::move(told);
        // Shared with everything, so that others may still delete and rename it.
        e->handle.reset(CreateFileW(longPath(folder).c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr));
        if (e->handle.get() == INVALID_HANDLE_VALUE) return nullptr;
        e->io = CreateThreadpoolIo(e->handle.get(), done, e.get(), nullptr);
        std::lock_guard l(e->turn);
        return e->io && e->read() ? e : nullptr;
    }
    /// On the UI thread; nothing is told after it.
    void stop() {
        std::lock_guard l(turn);
        stopped = true;
        if (self) CancelIoEx(handle.get(), &wait);
    }
    ~Ear() { handle.reset(); if (io) CloseThreadpoolIo(io); }

private:
    std::wstring folder;
    bool deep = false, plain = false, stopped = false;
    DWORD what = 0;
    Told told;
    Handle handle;
    PTP_IO io = nullptr;
    OVERLAPPED wait{};
    std::mutex turn;
    std::shared_ptr<Ear> self; // while the system may still write into it
    alignas(8) uint8_t room[64 << 10]; // no more than this over a network

    /// Asks for the next changes.
    bool read() {
        for (;;) {
            wait = {};
            StartThreadpoolIo(io);
            if (plain ? ReadDirectoryChangesW(handle.get(), room, sizeof room, deep, what, nullptr, &wait, nullptr)
                      : ReadDirectoryChangesExW(handle.get(), room, sizeof room, deep, what, nullptr, &wait, nullptr, ReadDirectoryNotifyExtendedInformation)) break;
            DWORD e = GetLastError();
            if (e == ERROR_IO_PENDING) break;
            CancelThreadpoolIo(io);
            if (!simpler(e)) return false;
        }
        self = shared_from_this();
        return true;
    }
    /// Not every file system tells the longer form.
    bool simpler(DWORD e) {
        if (plain || (e != ERROR_INVALID_FUNCTION && e != ERROR_INVALID_PARAMETER && e != ERROR_NOT_SUPPORTED && e != ERROR_CALL_NOT_IMPLEMENTED)) return false;
        plain = true;
        return true;
    }
    std::vector<Change> changes() const {
        std::vector<Change> all;
        for (const uint8_t *p = room;;) {
            DWORD next;
            if (plain) {
                auto &n = *reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(p);
                std::wstring name(n.FileName, n.FileNameLength / 2);
                const bool is = isFolder(under(folder, name));
                all.push_back({std::move(name), n.Action, is});
                next = n.NextEntryOffset;
            } else {
                auto &n = *reinterpret_cast<const FILE_NOTIFY_EXTENDED_INFORMATION *>(p);
                all.push_back({std::wstring(n.FileName, n.FileNameLength / 2), n.Action, (n.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
                next = n.NextEntryOffset;
            }
            if (!next) return all;
            p += next;
        }
    }
    static void CALLBACK done(PTP_CALLBACK_INSTANCE, void *context, void *, ULONG result, ULONG_PTR bytes, PTP_IO) {
        auto *e = static_cast<Ear *>(context);
        std::shared_ptr<Ear> me;
        How how = SOME;
        std::vector<Change> all;
        {
            std::lock_guard l(e->turn);
            me = std::exchange(e->self, nullptr);
            if (me->stopped) result = ERROR_OPERATION_ABORTED;
            else if (result == NO_ERROR && bytes) all = me->changes();
            else if (result == NO_ERROR || result == ERROR_NOTIFY_ENUM_DIR) how = MANY;
            else if (!me->simpler(result)) how = OVER;
            if (!me->stopped && how != OVER && !me->read()) how = OVER;
        }
        if (result == ERROR_OPERATION_ABORTED) return;
        post([me, how, all = std::move(all)] { if (!me->stopped && (how != SOME || !all.empty())) me->told(how, all); });
    }
};

// ---- One file, or what is right in a folder

const DWORD NAMES = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME;
const DWORD ALL = NAMES | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_CREATION;

/// What tells one state of a file from another: which file it is, its size and when it was written. A folder is
/// written when something in it comes, goes or is renamed.
struct State {
    bool there = false;
    uint64_t file = 0, size = 0, written = 0;
    bool operator==(const State &) const = default;
};
State stateOf(const std::wstring &path) {
    Handle h(CreateFileW(longPath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    BY_HANDLE_FILE_INFORMATION i;
    if (h.get() == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(h.get(), &i)) return {};
    auto both = [](DWORD high, DWORD low) { return uint64_t(high) << 32 | low; };
    return {true, both(i.nFileIndexHigh, i.nFileIndexLow), both(i.nFileSizeHigh, i.nFileSizeLow), both(i.ftLastWriteTime.dwHighDateTime, i.ftLastWriteTime.dwLowDateTime)};
}

/// A file is watched through the folder it lies in, since most programs replace a file instead of writing in it.
class Watch : public std::enable_shared_from_this<Watch> {
public:
    Watch(uint32_t slot, std::wstring file) : slot(slot), file(std::move(file)) {}
    void start() { listen(); was = stateOf(file); }
    void stop() {
        stopped = true;
        cancel(due);
        for (auto &e : ears) e.second->stop();
        ears.clear();
    }

private:
    uint32_t slot;
    std::wstring file;
    State was;
    std::vector<std::pair<std::wstring, std::shared_ptr<Ear>>> ears;
    Timer due = 0;
    bool stopped = false, soon = false;

    void listen() {
        std::vector<std::wstring> wanted;
        if (isFolder(file)) wanted.push_back(file);
        // The nearest folder that exists, to hear when what is missing comes.
        for (std::wstring in = file, up; up = folderOf(in), !up.empty() && up.size() < in.size(); in = up) if (isFolder(up)) { wanted.push_back(up); break; }
        auto before = std::exchange(ears, {});
        bool deaf = wanted.empty();
        for (auto &folder : wanted) {
            auto i = std::find_if(before.begin(), before.end(), [&](auto &e) { return e.first == folder; });
            if (i != before.end()) { ears.push_back(std::move(*i)); before.erase(i); continue; }
            auto told = [me = weak_from_this(), folder](Ear::How how, const std::vector<Ear::Change> &) { if (auto w = me.lock()) w->heard(folder, how == Ear::OVER); };
            if (auto e = Ear::open(folder, false, folder == file ? NAMES : ALL, told)) ears.emplace_back(folder, e); else deaf = true;
        }
        for (auto &e : before) e.second->stop();
        // A disk that does not tell is asked.
        if (deaf) again(2000);
    }
    void heard(const std::wstring &folder, bool over) {
        if (stopped) return;
        if (over) ears.erase(std::remove_if(ears.begin(), ears.end(), [&](auto &e) { return e.first == folder; }), ears.end());
        // Changes come in a row; they are told as one.
        if (!soon) { soon = true; again(100); }
    }
    void again(uint32_t ms) {
        cancel(due);
        due = after(ms, [me = weak_from_this()] { if (auto w = me.lock()) w->look(); });
    }
    void look() {
        soon = false;
        due = 0;
        listen();
        State now = stateOf(file);
        if (std::exchange(was, now) != now) emit(slot, 0);
    }
};

// ---- Whole folders

enum { FILES = 1, GIT = 2 };
struct Root { std::wstring path, real; bool own = false; std::shared_ptr<Ear> ear; uint32_t changed = 0; };
}
/// Of the last `watch`. `turn` tells its timers from those of the one before.
static struct { std::vector<Root> all; std::vector<std::string> asked; uint64_t turn = 0; bool due = false, missing = false; } roots;

static bool startsWith(std::string_view s, std::string_view with) { return s.substr(0, with.size()) == with; }
static bool endsWith(std::string_view s, std::string_view with) { return s.size() >= with.size() && s.substr(s.size() - with.size()) == with; }
/// What a change of `within`, a path in a folder, means. Git's own bookkeeping is told apart from the files, and its lock
/// files, logs and loose objects are nothing.
static uint32_t means(const std::string &within, bool own) {
    size_t git = within.find("/.git/");
    if (git == within.npos && !own) return within == "/.git" || endsWith(within, "/.git") ? GIT : FILES;
    std::string_view name = std::string_view(within).substr(own ? 1 : git + 6);
    if (endsWith(name, ".lock") || startsWith(name, "objects/") || startsWith(name, "logs/")) return 0;
    return name == "index" ? FILES : GIT;
}
static void tellSoon() {
    if (roots.due) return;
    roots.due = true;
    after(400, [turn = roots.turn] {
        if (turn != roots.turn) return;
        roots.due = false;
        // The app may watch others while it hears of the first.
        for (size_t i = 0; turn == roots.turn && i < roots.all.size(); i++)
            if (uint32_t what = std::exchange(roots.all[i].changed, 0)) event(EV_CHANGE, 0, float(what), float(i));
    });
}
static void heardIn(size_t at, Ear::How how, const std::vector<Ear::Change> &changes);
static bool hear(size_t at) {
    Root &r = roots.all[at];
    r.real = realPath(r.path);
    r.own = _wcsicmp(nameOf(r.real).c_str(), L".git") == 0;
    r.ear = Ear::open(r.path, true, ALL, [at, turn = roots.turn](Ear::How how, const std::vector<Ear::Change> &changes) { if (turn == roots.turn) heardIn(at, how, changes); });
    return r.ear != nullptr;
}
/// Tries those that are not there, or went, until they are.
static void lookForMissing() {
    if (roots.missing) return;
    roots.missing = true;
    after(2000, [turn = roots.turn] {
        if (turn != roots.turn) return;
        roots.missing = false;
        bool more = false;
        for (size_t i = 0; i < roots.all.size(); i++) {
            Root &r = roots.all[i];
            if (r.ear || r.path.empty()) continue;
            if (!hear(i)) { more = true; continue; }
            r.changed |= FILES | GIT;
            tellSoon();
        }
        if (more) lookForMissing();
    });
}
static void heardIn(size_t at, Ear::How how, const std::vector<Ear::Change> &changes) {
    Root &r = roots.all[at];
    if (how != Ear::SOME) {
        r.changed |= FILES | GIT;
        if (how == Ear::OVER) { r.ear = nullptr; lookForMissing(); }
    }
    for (auto &c : changes) {
        // A folder is written with everything that happens in it, which is told by itself.
        if (c.folder && c.action == FILE_ACTION_MODIFIED) continue;
        const std::wstring path = under(r.real, c.name);
        // The deepest folder that holds it: one repository can lie inside another.
        Root *in = &r;
        for (Root &o : roots.all) if (o.real.size() > in->real.size() && isInside(path, o.real)) in = &o;
        std::string within = "/" + narrow(path.substr(std::min(path.size(), in->real.size())));
        std::replace(within.begin(), within.end(), '\\', '/');
        if (within.size() > 1 && within[1] == '/') within.erase(0, 1);
        in->changed |= means(within, in->own);
    }
    for (Root &o : roots.all) if (o.changed) { tellSoon(); break; }
}
static void watchFolders(const std::vector<std::string> &paths) {
    if (paths == roots.asked) return;
    for (Root &r : roots.all) if (r.ear) r.ear->stop();
    roots.turn++;
    roots.due = roots.missing = false;
    roots.asked = paths;
    roots.all.assign(paths.size(), {});
    for (size_t i = 0; i < paths.size(); i++) {
        roots.all[i].path = roots.all[i].real = fileOf(paths[i]);
        if (!roots.all[i].path.empty() && !hear(i)) lookForMissing();
    }
}

VEIN_LOAD {
    VeinHookWatch([](plain::Reader given) {
        Reader r = given;
        std::vector<std::string> paths;
        for (uint32_t n = r.u32(); n && r.at < r.end; n--) paths.emplace_back(r.str());
        watchFolders(paths);
    });
    onSource("file.watch", [](uint32_t slot, Reader r) -> Stop {
        std::wstring file = fileOf(r.str());
        if (file.empty()) return nullptr;
        auto w = std::make_shared<Watch>(slot, std::move(file));
        w->start();
        return [w] { w->stop(); };
    });
}
}
