// `vein dev`: shows new code in the running app and keeps its state. Only what bin/vein builds with --dev has this file.
//
// The program is two things. Started by hand beside the file `dev`, it is the link: it finds the Mac named in there, fetches
// what bin/vein built, starts it, and hands on what either says; tools/windows/dev.pl is the other end. What the link starts
// is the app, with VEIN_DEV naming the pipes to the link. New code comes as a .dll with a `vein_send` of its own, which shares
// Blood's runtime with the program (tools/windows/shared.pl).
#include <winsock2.h>
#include <ws2tcpip.h>
#include "core.h"
#include "../access/access.h"
#include "../system/system.h"
#include <array>
#include <atomic>
#include <bcrypt.h>
#include <mstcpip.h>
#include <thread>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ws2_32.lib")

extern "C" void __blood_trap_guard_reset(void);

namespace vein {

// ---- The app: a red bar at the lower edge of its first window, for what went wrong

namespace {
class Sorry final : public Node, public access::Speaks {
public:
    std::string words;
    Com<IDWriteTextLayout> text;
    /// How high it is in a window of this width.
    float take(const std::string &what, float width) {
        words = what;
        text.Reset();
        Com<IDWriteTextFormat> font;
        const std::wstring s = wide(what);
        gfx().dwrite->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12, L"", &font);
        if (font) gfx().dwrite->CreateTextLayout(s.data(), UINT32(s.size()), font.Get(), std::max(width - 24, 1.f), 10000, &text);
        DWRITE_TEXT_METRICS m{};
        if (text) text->GetMetrics(&m);
        redraw();
        return std::min(std::ceil(m.height), 90.f) + 12;
    }
    void draw(Draw &d) override {
        const Rect all{0, 0, drawn.w, drawn.h};
        d.dc->FillRectangle(all.d2d(), brush(D2D1_COLOR_F{0.78f, 0.15f, 0.12f, 1}));
        if (!text) return;
        d.dc->PushAxisAlignedClip({12, 6, all.w - 12, all.h - 6}, D2D1_ANTIALIAS_MODE_ALIASED);
        d.dc->DrawTextLayout({12, 6}, text.Get(), brush(D2D1_COLOR_F{1, 1, 1, 1}));
        d.dc->PopAxisAlignedClip();
    }
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_TEXT; a.name = words; }
};
}
static struct { Window *panel = nullptr, *over = nullptr; Sorry *face = nullptr; } sorry;

static void placeSorry() {
    if (!sorry.panel) return;
    if (!sorry.over->open()) { hidePanel(sorry.panel); return; }
    const Size all = sorry.over->size();
    const float k = sorry.over->scale(), h = sorry.face->take(sorry.face->words, all.w);
    sorry.face->setFrame({0, 0, all.w, h}, false);
    const POINT a = sorry.over->screen({0, all.h - h}), b = sorry.over->screen({all.w, all.h});
    placePanel(sorry.panel, {a.x, a.y, b.x, b.y}, k);
}
/// Shows a text, or with none takes the bar away.
static void bar(const std::string &text) {
    if (Window *was = std::exchange(sorry.panel, nullptr)) {
        putAway(std::exchange(sorry.face, nullptr));
        closePanel(was);
        sorry.over = nullptr;
    }
    Win *w = mainWindow();
    if (text.empty() || !w || !w->window) return;
    sorry.over = w;
    sorry.panel = openPanel(w, true, false);
    sorry.face = new Sorry;
    sorry.face->words = text;
    putIn(sorry.face, sorry.panel->root());
    placeSorry();
}

// ---- The app: rounds that may trap

using Send = uint64_t (*)(uint64_t app, const uint8_t *events, size_t length);
/// `newest` is the newest code that works and `trial` new code that has not drawn yet. `past` is every round so far, as the
/// state is what they add up to.
static struct {
    uint64_t app = 0;
    Send newest = vein_send, trial = nullptr;
    std::vector<std::pair<Send, std::string>> past;
    HANDLE said = nullptr; // to the link
} live;

static void put(HANDLE pipe, std::string_view text) {
    Bytes b;
    b.u32(uint32_t(text.size()));
    b.b.append(text);
    DWORD n;
    WriteFile(pipe, b.b.data(), DWORD(b.b.size()), &n, nullptr);
}
static std::optional<std::string> get(HANDLE pipe) {
    auto all = [&](char *to, uint32_t left) {
        for (DWORD n; left; to += n, left -= n) if (!ReadFile(pipe, to, left, &n, nullptr) || !n) return false;
        return true;
    };
    uint32_t length;
    if (!all(reinterpret_cast<char *>(&length), 4) || length > 64 << 20) return {};
    std::string s(length, 0);
    if (!all(s.data(), length)) return {};
    return s;
}
/// Tells `vein dev`: `ok`, `trap`, or `restart` and why.
static void answer(std::string_view what) { if (live.said) put(live.said, what); }

/// Has code handle events, or work when there is no app. False after a trap, and `why` says which.
static bool handle(Send with, uint64_t app, const uint8_t *events, uint64_t length, uint64_t &made, std::string &why) {
    made = with(app, events, size_t(length));
    if (!blood_cdylib_last_trap()) return true;
    const char *said = blood_last_trap_msg();
    why = said && *said ? said : "no reason given";
    __blood_trap_guard_reset();
    return false;
}
/// Makes the state again from the start, as a trap takes it along. What Blood asks for on the way was done and drawn the
/// first time, so it is dropped. False when that fails or takes too long.
static bool again() {
    const double end = now() + 5000;
    live.app = vein_open();
    if (blood_cdylib_last_trap()) { __blood_trap_guard_reset(); return false; }
    std::string out, why;
    for (auto &[with, events] : live.past) {
        uint64_t n = 0;
        if (!handle(with, live.app, reinterpret_cast<const uint8_t *>(events.data()), events.size(), n, why) || n == ~0ull || now() > end) return false;
        if (n > out.size()) out.resize(size_t(n));
        if (n) vein_take(live.app, reinterpret_cast<uint8_t *>(out.data()), size_t(n));
    }
    return true;
}
static uint64_t send(uint64_t, const uint8_t *events, uint64_t length) {
    const bool first = live.trial != nullptr;
    const Send with = first ? std::exchange(live.trial, nullptr) : live.newest;
    uint64_t n = 0;
    std::string how;
    const bool went = handle(with, live.app, events, length, n, how);
    if (went && n != ~0ull) {
        live.newest = with;
        live.past.emplace_back(with, std::string(reinterpret_cast<const char *>(events), size_t(length)));
        if (first) { answer("ok"); post([] { bar({}); }); }
        return n;
    }
    if (went) {
        // Without anyone who could start it anew.
        if (!live.said) endTrapped();
        answer("restart State or Msg changed");
        return 0;
    }
    std::string why = std::string(first ? "The new code" : "The code") + " trapped: " + how;
    sayPlainly(why + "\n");
    if (first) answer("trap");
    if (live.past.empty()) {} // it never started; `hear` has it start afresh
    else if (again()) why += first ? "\nThe code before it keeps running." : "\nThe app is as it was before.";
    else answer("restart the state could not be made again");
    post([why] { bar(why); });
    return 0;
}
static uint64_t labor(uint64_t with, const uint8_t *said, uint64_t length) {
    uint64_t n = 0;
    std::string why;
    if (handle(reinterpret_cast<Send>(with), 0, said, length, n, why)) {
        if (n != ~0ull) return n;
        why = "`c.work` needs a `vein_send` that calls `vein.send_working` with the same `Job`";
    } else why = "The work trapped: " + why;
    sayPlainly(why + "\n");
    post([why] { bar(why); });
    return ~0ull;
}

/// Word from the link: `load`, `texts`, `error` or `quit`, then a path or a text.
static void hear(const std::string &word) {
    const size_t line = std::min(word.find('\n'), word.size());
    const std::string what = word.substr(0, line), rest = line < word.size() ? word.substr(line + 1) : std::string();
    if (what == "quit") { quit(); return; }
    if (what == "error") { bar(rest); return; }
    if (what == "texts") { bar({}); answer("ok"); tellTexts(); return; }
    if (what != "load") return;
    if (started() && live.past.empty()) { answer("restart it could not start before"); return; }
    // It stays: the state may point into it.
    HMODULE image = LoadLibraryExW(wide(rest).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    const std::string why = image ? "it has no vein_send" : sys::failureNow().words;
    live.trial = image ? reinterpret_cast<Send>(reinterpret_cast<void *>(GetProcAddress(image, "vein_send"))) : nullptr;
    if (!live.trial) { answer("restart the new code did not load: " + why); return; }
    // The least that has a round: where the app is, once more.
    event(EV_ENV, 0, 0, 0, environment());
}
static DWORD WINAPI listen(void *pipe) {
    SetThreadDescription(GetCurrentThread(), L"vein.dev");
    while (auto word = get(pipe)) post([word = std::move(*word)] { hear(word); });
    post(quit);
    return 0;
}

// ---- The link: what goes over the network, signed with the secret of this build

namespace {
using Sum = std::array<uint8_t, 32>;
std::string_view plain(const Sum &s) { return {reinterpret_cast<const char *>(s.data()), s.size()}; }
Sum signature(std::string_view key, std::string_view what) {
    Sum s{};
    auto bytes = [](std::string_view v) { return reinterpret_cast<PUCHAR>(const_cast<char *>(v.data())); };
    if (BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, bytes(key), ULONG(key.size()), bytes(what), ULONG(what.size()), s.data(), ULONG(s.size())) < 0) die("Windows cannot make an HMAC");
    return s;
}
std::string sumOf(std::string_view what) {
    Sum s{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char *>(what.data())), ULONG(what.size()), s.data(), ULONG(s.size())) < 0) die("Windows cannot make a SHA-256");
    std::string hex;
    char two[3];
    for (uint8_t b : s) { sprintf_s(two, "%02x", b); hex += two; }
    return hex;
}
bool equal(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    uint8_t all = 0;
    for (size_t i = 0; i < a.size(); i++) all |= uint8_t(a[i] ^ b[i]);
    return !all;
}

/// A connection to the Mac. A frame is the length of what it says, a signature over the direction, its number and that, and
/// that: a letter and the rest. Sending is for any thread.
class Line {
public:
    ~Line() { close(); }
    bool open(const std::string &host, const std::string &port, const std::string &secret) {
        ADDRINFOW hints{}, *all = nullptr;
        hints.ai_socktype = SOCK_STREAM;
        if (GetAddrInfoW(wide(host).c_str(), wide(port).c_str(), &hints, &all)) return false;
        for (auto *a = all; a && at == INVALID_SOCKET; a = a->ai_next) reach(*a);
        FreeAddrInfoW(all);
        if (at == INVALID_SOCKET) return false;
        DWORD patience = 5000;
        setsockopt(at, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char *>(&patience), sizeof patience);
        std::string mine(16, 0), theirs(16, 0), proof(32, 0);
        BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(mine.data()), 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        if (!write("VEINDEV1" + mine) || !read(theirs) || !read(proof) || !equal(proof, plain(signature(secret, "mac" + mine + theirs)))) { close(); return false; }
        if (!write(plain(signature(secret, "pc" + mine + theirs)))) { close(); return false; }
        key = plain(signature(secret, "key" + mine + theirs));
        patience = 0;
        setsockopt(at, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char *>(&patience), sizeof patience);
        // A Mac that went to sleep says nothing any more.
        tcp_keepalive alive{1, 10000, 2000};
        DWORD n = 0;
        WSAIoctl(at, SIO_KEEPALIVE_VALS, &alive, sizeof alive, nullptr, 0, &n, nullptr, nullptr);
        return true;
    }
    bool send(char what, std::string_view rest) {
        std::lock_guard l(turn);
        if (at == INVALID_SOCKET || broken) return false;
        const std::string body = what + std::string(rest);
        Bytes b;
        b.u32(uint32_t(body.size()));
        b.b.append(plain(signature(key, numbered('p', sent++) + body)));
        b.b += body;
        if (!write(b.b)) broken = true;
        return !broken;
    }
    std::optional<std::string> take() {
        std::string head(4, 0), sum(32, 0);
        uint32_t length;
        if (!read(head)) return {};
        memcpy(&length, head.data(), 4);
        if (!length || length > 4 << 20) return {};
        std::string body(length, 0);
        if (!read(sum) || !read(body) || !equal(sum, plain(signature(key, numbered('m', taken++) + body)))) return {};
        return body;
    }
    void close() { std::lock_guard l(turn); if (at != INVALID_SOCKET) closesocket(std::exchange(at, INVALID_SOCKET)); }
private:
    SOCKET at = INVALID_SOCKET;
    std::mutex turn;
    std::string key;
    uint64_t sent = 0, taken = 0;
    bool broken = false;

    static std::string numbered(char way, uint64_t n) { std::string s(1, way); s.append(reinterpret_cast<const char *>(&n), 8); return s; }
    /// One that does not answer within a second is not there.
    void reach(const ADDRINFOW &a) {
        SOCKET s = socket(a.ai_family, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) return;
        u_long on = 1, off = 0;
        ioctlsocket(s, FIONBIO, &on);
        connect(s, a.ai_addr, int(a.ai_addrlen));
        fd_set done, failed;
        FD_ZERO(&done); FD_ZERO(&failed); FD_SET(s, &done); FD_SET(s, &failed);
        timeval second{1, 0};
        if (select(0, nullptr, &done, &failed, &second) < 1 || !FD_ISSET(s, &done)) { closesocket(s); return; }
        ioctlsocket(s, FIONBIO, &off);
        BOOL now = TRUE;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char *>(&now), sizeof now);
        at = s;
    }
    bool write(std::string_view s) { for (int n; !s.empty(); s.remove_prefix(size_t(n))) if ((n = ::send(at, s.data(), int(std::min<size_t>(s.size(), 1 << 20)), 0)) <= 0) return false; return true; }
    bool read(std::string &to) { size_t have = 0; for (int n; have < to.size(); have += size_t(n)) if ((n = recv(at, to.data() + have, int(to.size() - have), 0)) <= 0) return false; return true; }
};
}

// ---- The link: the app it watches over

static std::vector<std::string> split(std::string_view all, char at) {
    std::vector<std::string> parts;
    while (!all.empty()) { const size_t n = std::min(all.find(at), all.size()); parts.emplace_back(all.substr(0, n)); all.remove_prefix(std::min(n + 1, all.size())); }
    return parts;
}
/// To the console of the link, as the bytes are.
static void show(std::string_view s) { DWORD n; if (HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE); h && h != INVALID_HANDLE_VALUE) WriteFile(h, s.data(), DWORD(s.size()), &n, nullptr); }

namespace {
/// What the Mac wants to run: files by their SHA-256, with where they go in the app's folder.
struct Order {
    struct File { std::string sum; std::wstring path; };
    std::string id, exe;
    bool once = false; // a script: the app ends when nobody is there any more
    std::vector<std::string> env;
    std::vector<File> files;
};
std::wstring home() { return dataFolder() + L"-dev"; } // beside the app's own files, which it goes on using
std::wstring stored(const std::string &sum) { return home() + L"\\store\\" + wide(sum); }
bool isSum(const std::string &s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == s.npos; }
/// A path inside of the folder, or empty.
std::wstring safe(std::string path) {
    std::replace(path.begin(), path.end(), '/', '\\');
    for (auto &part : split(path, '\\')) if (part.empty() || part == "." || part == ".." || part.find(':') != part.npos) return {};
    return wide(path);
}
void clear(const std::wstring &folder) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(sys::longPath(folder + L"\\*").c_str(), &f);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = f.cFileName, path = folder + L"\\" + name;
            if (name == L"." || name == L"..") continue;
            if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) clear(path);
            else if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(sys::longPath(path).c_str());
            else DeleteFileW(sys::longPath(path).c_str());
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    RemoveDirectoryW(sys::longPath(folder).c_str());
}
std::vector<std::wstring> inside(const std::wstring &folder) {
    std::vector<std::wstring> all;
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(sys::longPath(folder + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return all;
    do if (wcscmp(f.cFileName, L".") && wcscmp(f.cFileName, L"..")) all.push_back(f.cFileName); while (FindNextFileW(h, &f));
    FindClose(h);
    return all;
}

/// An app that runs.
struct Child {
    std::string id;
    std::wstring folder;
    bool once = false;
    sys::Handle process, job, word;
    std::thread watch;
    std::atomic<bool> dropped = false, ended = false; // by us; at all
    int loads = 0;
};
}
static struct {
    std::mutex turn;             // of `line`, which the child's threads use
    std::shared_ptr<Line> line;
    std::unique_ptr<Child> child;
} link;
static void tellMac(char what, std::string_view rest) {
    std::shared_ptr<Line> l;
    { std::lock_guard g(link.turn); l = link.line; }
    if (l) l->send(what, rest);
}
static const size_t PIECE = 1 << 20;

/// Waits for the end of the app, and sends what is left to say: its log, the files its script wrote, and its exit code.
static void watchOver(Child *c, HANDLE log, HANDLE did) {
    std::thread reads([log] {
        char room[16 << 10];
        for (DWORD n; ReadFile(log, room, sizeof room, &n, nullptr) && n;) { show({room, n}); tellMac('O', {room, n}); }
        CloseHandle(log);
    });
    std::thread hears([did] { while (auto word = get(did)) tellMac('A', *word); CloseHandle(did); });
    WaitForSingleObject(c->process.get(), INFINITE);
    // Its end closes the pipes, unless a program it started has them.
    HANDLE both[] = {reads.native_handle(), hears.native_handle()};
    if (WaitForMultipleObjects(2, both, TRUE, 2000) == WAIT_TIMEOUT) for (HANDLE h : both) CancelSynchronousIo(h);
    reads.join();
    hears.join();
    if (!c->dropped) for (auto &name : inside(c->folder + L"\\out")) if (auto bytes = sys::readFile(c->folder + L"\\out\\" + name)) {
        const std::string head = narrow(name) + "\n";
        for (size_t at = 0;;) {
            const size_t n = std::min(PIECE, bytes->size() - at);
            const bool last = at + n == bytes->size();
            tellMac('G', head + (last ? "e" : "m") + bytes->substr(at, n));
            if (last) break;
            at += n;
        }
    }
    DWORD code = 0;
    GetExitCodeProcess(c->process.get(), &code);
    c->ended = true;
    if (c->dropped) return;
    show("-- ended (" + std::to_string(code) + ")\n");
    tellMac('E', std::to_string(code));
}
static bool running() { return link.child && !link.child->ended; }
static void stopChild() {
    auto c = std::move(link.child);
    if (!c) return;
    if (!c->ended) {
        c->dropped = true;
        put(c->word.get(), "quit");
        if (WaitForSingleObject(c->process.get(), 2000) == WAIT_TIMEOUT) TerminateProcess(c->process.get(), 1);
    }
    c->watch.join();
}
/// Starts `exe` as the app. False when Windows does not, and the reason is told.
static bool startChild(const std::wstring &exe, const std::wstring &folder, const Order &o) {
    stopChild();
    auto c = std::make_unique<Child>();
    c->id = o.id;
    c->folder = folder;
    c->once = o.once;
    sys::Handle ours[3], theirs[3]; // the word for it, what it did, its log
    SECURITY_ATTRIBUTES open{sizeof open, nullptr, TRUE};
    for (int i = 0; i < 3; i++) {
        HANDLE in, out;
        if (!CreatePipe(&in, &out, &open, 0)) die("no pipe: %lu", GetLastError());
        (i ? ours : theirs)[i].reset(in);
        (i ? theirs : ours)[i].reset(out);
        SetHandleInformation(ours[i].get(), HANDLE_FLAG_INHERIT, 0);
    }
    static std::vector<std::wstring> set;
    for (auto &name : std::exchange(set, {})) SetEnvironmentVariableW(name.c_str(), nullptr);
    auto env = o.env;
    char pipes[48];
    sprintf_s(pipes, "VEIN_DEV=%llu,%llu", static_cast<unsigned long long>(uintptr_t(theirs[0].get())), static_cast<unsigned long long>(uintptr_t(theirs[1].get())));
    env.push_back(pipes);
    for (auto &one : env) if (const size_t is = one.find('='); is != one.npos) {
        set.push_back(wide(one.substr(0, is)));
        SetEnvironmentVariableW(set.back().c_str(), wide(one.substr(is + 1)).c_str());
    }
    // It gets these handles and no others, and goes when the link does.
    HANDLE hands[] = {theirs[0].get(), theirs[1].get(), theirs[2].get()};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> room(size);
    STARTUPINFOEXW s{};
    s.StartupInfo.cb = sizeof s;
    s.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    s.StartupInfo.hStdOutput = s.StartupInfo.hStdError = theirs[2].get();
    s.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    InitializeProcThreadAttributeList(s.lpAttributeList, 1, 0, &size);
    UpdateProcThreadAttribute(s.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, hands, sizeof hands, nullptr, nullptr);
    std::wstring line = L"\"" + exe + L"\"";
    PROCESS_INFORMATION p{};
    const BOOL went = CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, folder.c_str(), &s.StartupInfo, &p);
    const DWORD error = GetLastError();
    DeleteProcThreadAttributeList(s.lpAttributeList);
    if (!went) {
        const std::string why = "Windows does not start it: " + sys::failure(error).words;
        show("-- " + why + "\n");
        tellMac('X', why);
        return false;
    }
    c->process.reset(p.hProcess);
    c->job.reset(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
    SetInformationJobObject(c->job.get(), JobObjectExtendedLimitInformation, &limit, sizeof limit);
    AssignProcessToJobObject(c->job.get(), p.hProcess);
    AllowSetForegroundWindow(p.dwProcessId);
    c->word = std::move(ours[0]);
    c->watch = std::thread(watchOver, c.get(), ours[2].release(), ours[1].release());
    ResumeThread(p.hThread);
    CloseHandle(p.hThread);
    link.child = std::move(c);
    show("-- started\n");
    tellMac('S', {});
    return true;
}

// ---- The link: files

static std::optional<Order> readOrder(std::string_view text) {
    Order o;
    for (auto &line : split(text, '\n')) {
        const size_t gap = std::min(line.find(' '), line.size());
        const std::string what = line.substr(0, gap), rest = gap < line.size() ? line.substr(gap + 1) : std::string();
        if (what == "id") o.id = rest;
        else if (what == "exe") o.exe = rest;
        else if (what == "once") o.once = true;
        else if (what == "env") o.env.push_back(rest);
        else if (what == "file" && rest.size() > 65) {
            Order::File f{rest.substr(0, 64), safe(rest.substr(65))};
            if (!isSum(f.sum) || f.path.empty()) return {};
            o.files.push_back(std::move(f));
        }
    }
    if (o.id.empty() || safe(o.exe).empty()) return {};
    return o;
}
static bool isThere(const std::wstring &path) { return GetFileAttributesW(sys::longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES; }
/// Puts the files of an order in a folder of their own, and starts the app there.
static void carryOut(const Order &o) {
    stopChild();
    const std::wstring runs = home() + L"\\runs";
    clear(runs);
    // One that still has a file open keeps its folder.
    std::wstring folder = runs + L"\\" + sys::uniqueName().substr(0, 8);
    sys::makeFolder(folder + L"\\out");
    std::set<std::wstring> wanted;
    for (auto &f : o.files) {
        const std::wstring from = stored(f.sum), to = folder + L"\\" + f.path;
        wanted.insert(wide(f.sum));
        sys::makeFolder(sys::folderOf(to));
        if (!CreateHardLinkW(sys::longPath(to).c_str(), sys::longPath(from).c_str(), nullptr) && !CopyFileW(sys::longPath(from).c_str(), sys::longPath(to).c_str(), FALSE)) {
            const std::string why = narrow(f.path) + " could not be written: " + sys::failureNow().words;
            show("-- " + why + "\n");
            tellMac('X', why);
            return;
        }
    }
    for (auto &name : inside(home() + L"\\store")) if (!wanted.count(name)) DeleteFileW((home() + L"\\store\\" + name).c_str());
    startChild(folder + L"\\" + safe(o.exe), folder, o);
}

/// The Mac's words, until the line ends. True when it said goodbye.
static bool serve(Line &line) {
    std::optional<Order> order;
    std::set<std::string> missing;
    std::string coming; // the file whose pieces come now
    while (auto word = line.take()) {
        const char what = word->front();
        const std::string rest = word->substr(1);
        if (what == 'B') { stopChild(); return true; }
        if (what == 'R') {
            order = readOrder(rest);
            if (!order) return false;
            missing.clear();
            for (auto &f : order->files) if (!isThere(stored(f.sum))) missing.insert(f.sum);
            std::string all;
            for (auto &sum : missing) all += sum + "\n";
            line.send('W', all);
            if (missing.empty()) { carryOut(*order); order.reset(); }
        } else if (what == 'D') {
            if (rest.size() < 65 || !isSum(rest.substr(0, 64))) return false;
            const std::string sum = rest.substr(0, 64);
            coming.append(rest, 65);
            if (rest[64] != 'e') continue;
            const std::string bytes = std::exchange(coming, {});
            if (sumOf(bytes) != sum) return false;
            sys::makeFolder(home() + L"\\store");
            if (!sys::writeFile(stored(sum), bytes)) { line.send('X', "a file could not be written: " + sys::failureNow().words); return false; }
            missing.erase(sum);
            if (order && missing.empty()) { carryOut(*order); order.reset(); }
        } else if (what == 'L') {
            if (!running()) { line.send('A', "restart it was not running"); continue; }
            Child &c = *link.child;
            const size_t gap = std::min(rest.find('\n'), rest.size());
            const std::string kind = rest.substr(0, gap), of = gap < rest.size() ? rest.substr(gap + 1) : std::string();
            if (kind == "error") { put(c.word.get(), rest); continue; }
            if (!isSum(of)) return false;
            const bool code = kind == "load";
            const std::wstring to = c.folder + (code ? L"\\" + std::to_wstring(++c.loads) + L".dll" : L"\\resources\\locales.bin");
            // Not over what is there: that is the store's file as well.
            DeleteFileW(sys::longPath(to).c_str());
            if (!CopyFileW(sys::longPath(stored(of)).c_str(), sys::longPath(to).c_str(), FALSE)) { line.send('A', "restart the new code could not be written: " + sys::failureNow().words); continue; }
            DeleteFileW(stored(of).c_str());
            put(c.word.get(), kind + "\n" + narrow(to));
        }
    }
    return false;
}

/// The file `dev` beside the program: `port`, `secret`, and `at` for each address of the Mac.
struct Mac { std::string port, secret; std::vector<std::string> at; };
static std::optional<Mac> readMac() {
    auto text = sys::readFile(sys::programFolder() + L"\\dev");
    if (!text) return {};
    Mac m;
    for (auto &line : split(*text, '\n')) {
        if (!line.compare(0, 5, "port=")) m.port = line.substr(5);
        else if (!line.compare(0, 7, "secret=")) m.secret = line.substr(7);
        else if (!line.compare(0, 3, "at=")) m.at.push_back(line.substr(3));
    }
    if (m.port.empty() || m.secret.size() < 32 || m.at.empty()) return {};
    return m;
}
static bool watchesOver() {
    if (!variable("VEIN_DEV").empty()) return false;
    const auto mac = readMac();
    if (!mac) return false;
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) AllocConsole();
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleW(wide(app().name + ": vein dev").c_str());
    HANDLE out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (out != INVALID_HANDLE_VALUE) SetStdHandle(STD_OUTPUT_HANDLE, out);
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w)) die("no network: %d", WSAGetLastError());
    show("-- Looking for vein dev on the Mac. Close this window to end the app.\n");
    const double since = now();
    bool alone = false, met = false;
    for (;;) {
        auto line = std::make_shared<Line>();
        std::string at;
        for (auto &host : mac->at) if (line->open(host, mac->port, mac->secret)) { at = host; break; }
        if (at.empty()) {
            // Nobody works on it now: it is an app as any other, until somebody does.
            if (!met && !alone && now() - since > 3000) {
                alone = true;
                Order own;
                own.id = "own";
                own.env = {"VEIN_RUN=1"};
                show("-- No Mac answers yet. The app starts as it is.\n");
                startChild(sys::program(), sys::programFolder(), own);
            }
            if (alone && !met && link.child && link.child->ended) { stopChild(); return true; }
            Sleep(1000);
            continue;
        }
        met = true;
        show("-- Connected to " + at + "\n");
        { std::lock_guard g(link.turn); link.line = line; }
        line->send('H', running() ? link.child->id : "-");
        const bool bye = serve(*line);
        { std::lock_guard g(link.turn); link.line = nullptr; }
        line->close();
        if (!bye && link.child && link.child->once) stopChild();
        show(bye ? "-- vein dev ended. Waiting for the next one.\n" : "-- The connection ended.\n");
        Sleep(1000);
    }
}

VEIN_LOAD {
    useCode({[] { live.app = vein_open(); return blood_cdylib_last_trap() ? ~0ull : live.app; }, send,
            [](uint64_t, uint8_t *out, uint64_t length) { return vein_take(live.app, out, size_t(length)); },
            [] { return uint64_t(uintptr_t(live.newest)); }, labor, true});
    hooks().instead = watchesOver;
    hooks().closing = [](Window &w) { if (&w == sorry.over) bar({}); };
    hooks().message = [](Window &w, UINT msg, WPARAM, LPARAM, LRESULT &) {
        if (&w == sorry.over && (msg == WM_WINDOWPOSCHANGED || msg == WM_SHOWWINDOW)) post(placeSorry);
        return false;
    };
    atLaunch([] {
        const std::string pipes = variable("VEIN_DEV");
        const size_t gap = pipes.find(',');
        if (gap == pipes.npos) return true;
        // What the app starts itself is not part of this.
        SetEnvironmentVariableW(L"VEIN_DEV", nullptr);
        HANDLE in = reinterpret_cast<HANDLE>(uintptr_t(strtoull(pipes.c_str(), nullptr, 10)));
        live.said = reinterpret_cast<HANDLE>(uintptr_t(strtoull(pipes.c_str() + gap + 1, nullptr, 10)));
        for (HANDLE h : {in, live.said}) SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);
        if (HANDLE t = CreateThread(nullptr, 0, listen, in, 0, nullptr)) CloseHandle(t);
        return true;
    });
}
}
