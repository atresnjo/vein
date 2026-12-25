// What an app keeps by name: its settings, in one file that is read once, and its secrets, which Windows encrypts for the
// user who is signed in.
#include "settings.h"
#include <dpapi.h>
#pragma comment(lib, "crypt32.lib")

namespace vein::sys {

// ---- Files of names and values

namespace {
/// One file. Any thread may use it, under `turn`.
struct Shelf {
    std::mutex turn;
    Pairs all;
    bool read = false;
    bool stuck = false; // it is there and cannot be read: it stays as it is
    bool due = false;   // to be written
};
constexpr uint32_t MARK = 0x4e494556; // "VEIN"

std::wstring placeOf(const std::wstring &file) { return dataFolder() + L"\\" + file + L".kept"; }
Shelf &shelfOf(const std::wstring &file) {
    static std::mutex turn;
    static auto &all = *new std::map<std::wstring, Shelf>;
    std::lock_guard l(turn);
    return all[file];
}
std::string written(const Pairs &all) {
    Bytes b;
    b.u32(MARK);
    b.u32(uint32_t(all.size()));
    for (auto &[name, value] : all) { b.str(name); b.str(value); }
    return std::move(b.b);
}
/// Nothing when it is not whole.
std::optional<Pairs> readBack(std::string_view s) {
    auto number = [&](uint32_t &n) {
        if (s.size() < 4) return false;
        memcpy(&n, s.data(), 4);
        s.remove_prefix(4);
        return true;
    };
    auto text = [&](std::string &to) {
        uint32_t n = 0;
        if (!number(n) || n > s.size()) return false;
        to = s.substr(0, n);
        const size_t whole = (size_t(n) + 3) & ~size_t(3);
        if (whole > s.size()) return false;
        s.remove_prefix(whole);
        return true;
    };
    uint32_t mark = 0, count = 0;
    if (!number(mark) || mark != MARK || !number(count)) return std::nullopt;
    Pairs all;
    for (; count; count--) {
        std::string name, value;
        if (!text(name) || !text(value)) return std::nullopt;
        all.emplace_back(std::move(name), std::move(value));
    }
    return s.empty() ? std::optional(std::move(all)) : std::nullopt;
}
/// What the file has, empty when there is none; `error` when it is there and cannot be read.
Pairs loaded(const std::wstring &path, DWORD &error) {
    error = 0;
    std::optional<std::string> bytes;
    for (DWORD wait = 10; !(bytes = readFile(path)); wait *= 2) {
        error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) { error = 0; return {}; }
        // A virus scanner has it for a moment.
        if ((error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION && error != ERROR_ACCESS_DENIED) || wait > 160) return {};
        Sleep(wait);
    }
    error = 0;
    if (auto all = readBack(*bytes)) return std::move(*all);
    // A damaged one is kept, for whoever wants to look at it.
    log("%s is damaged: what was in it is in .damaged beside it", narrow(nameOf(path)).c_str());
    if (!moveOver(path, path + L".damaged")) error = GetLastError();
    return {};
}
/// Under `turn`.
void readOnce(Shelf &s, const std::wstring &file) {
    if (std::exchange(s.read, true)) return;
    DWORD error = 0;
    s.all = loaded(placeOf(file), error);
    s.stuck = error;
    if (error) log("cannot read %s, and changes to it last only until the app ends: %s", narrow(file).c_str(), failure(error).words.c_str());
}
DWORD store(const std::wstring &file, const std::string &bytes) {
    if (!makeFolder(dataFolder())) return GetLastError();
    return writeFile(placeOf(file), bytes) ? 0 : GetLastError();
}
void write(const std::wstring &file) {
    Shelf &s = shelfOf(file);
    std::string bytes;
    {
        std::lock_guard l(s.turn);
        s.due = false;
        bytes = written(s.all);
    }
    if (DWORD e = store(file, bytes)) log("could not keep %s: %s", narrow(file).c_str(), failure(e).words.c_str());
}
/// `how` answers whether it changed something. All that changes before the disk's turn is written once.
void change(const std::wstring &file, const std::function<bool(Pairs &)> &how) {
    Shelf &s = shelfOf(file);
    std::lock_guard l(s.turn);
    readOnce(s, file);
    if (!how(s.all) || s.stuck || std::exchange(s.due, true)) return;
    disk().run([file] { write(file); });
}
Pairs::iterator named(Pairs &all, std::string_view name) { return std::find_if(all.begin(), all.end(), [&](auto &one) { return one.first == name; }); }
}

Pairs keptPairs(const wchar_t *file) {
    Shelf &s = shelfOf(file);
    std::lock_guard l(s.turn);
    readOnce(s, file);
    return s.all;
}
void keepPairs(const wchar_t *file, Pairs all) {
    change(file, [&](Pairs &now) {
        if (now == all) return false;
        now = std::move(all);
        return true;
    });
}

// ---- Encrypted by Windows

/// Other programs of the same user cannot open it by mistake: they would have to know whose it is.
static std::optional<std::string> guarded(std::string_view in, bool closes) {
    std::string bytes(in), whose = "vein:" + app().id;
    DATA_BLOB from{DWORD(bytes.size()), reinterpret_cast<BYTE *>(bytes.data())}, more{DWORD(whose.size()), reinterpret_cast<BYTE *>(whose.data())}, to{};
    const BOOL done = closes ? CryptProtectData(&from, nullptr, &more, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to)
                             : CryptUnprotectData(&from, nullptr, &more, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to);
    const DWORD error = done ? 0 : GetLastError();
    SecureZeroMemory(bytes.data(), bytes.size());
    if (!done) { SetLastError(error); return std::nullopt; }
    std::string out(reinterpret_cast<char *>(to.pbData), to.cbData);
    SecureZeroMemory(to.pbData, to.cbData);
    LocalFree(to.pbData);
    return out;
}
std::optional<std::string> sealed(std::string_view open) {
    // A letter in front says how it is sealed, and there is always something to seal.
    return guarded("1" + std::string(open), true);
}
std::optional<std::string> unsealed(std::string_view sealed) {
    auto open = guarded(sealed, false);
    if (!open) return open;
    if (open->empty() || open->front() != '1') { SetLastError(ERROR_INVALID_DATA); return std::nullopt; }
    open->erase(0, 1);
    return open;
}

// ---- Secrets

namespace {
/// As `Guard` of system/settings.blood has them. For Windows the first two are the same: what it encrypts for a user can
/// be read from when they sign in, also while the screen is locked.
enum : uint32_t { UNLOCKED, STARTED, OWNER };

const wchar_t *const SECRETS = L"secrets";
/// One after the other. The app does not end before they are done.
Queue &vault() { static auto &q = *new Queue; return q; }

/// On the vault's turn: another copy of the app may have changed them, so they are read anew each time.
DWORD changeSecrets(const std::function<bool(Pairs &)> &how) {
    DWORD error = 0;
    Pairs all = loaded(placeOf(SECRETS), error);
    if (error) return error;
    if (!how(all)) return ERROR_NOT_FOUND;
    return store(SECRETS, written(all));
}
void put(uint32_t request, const std::string &name, uint32_t guard, std::string_view what) {
    Bytes b;
    b.u32(guard);
    b.str(what);
    auto closed = sealed(b);
    SecureZeroMemory(b.b.data(), b.b.size());
    if (!closed) { answer(request, failureNow()); return; }
    answerError(request, changeSecrets([&](Pairs &all) {
        if (auto it = named(all, name); it != all.end()) it->second = std::move(*closed); else all.emplace_back(name, std::move(*closed));
        return true;
    }));
}
const Failure &noSecret() { static auto &f = *new Failure{NOTHING, "there is no secret of that name"}; return f; }

void keep(uint32_t request, Reader r) {
    std::string name(r.str());
    const uint32_t guard = r.u32();
    std::string secret(r.data());
    if (guard != OWNER) { vault().run([=] { put(request, name, guard, secret); }); return; }
    vault(); // it is made here, on the main thread
    // It waits for the user, and the others need not.
    aside([=] {
        Failure why;
        auto locked = lockedToOwner(secret, why);
        if (!locked) { answer(request, why); return; }
        vault().run([=] { put(request, name, OWNER, *locked); });
    });
}
void get(uint32_t request, Reader r) {
    std::string name(r.str());
    vault().run([=] {
        DWORD error = 0;
        Pairs all = loaded(placeOf(SECRETS), error);
        if (error) { answerError(request, error); return; }
        auto it = named(all, name);
        if (it == all.end()) { answer(request, noSecret()); return; }
        // What another user or another computer sealed cannot be opened here: for the app there is none.
        auto open = unsealed(it->second);
        if (!open) { log("a secret cannot be opened: %s", failureNow().words.c_str()); answer(request, noSecret()); return; }
        Reader in{reinterpret_cast<const uint8_t *>(open->data()), reinterpret_cast<const uint8_t *>(open->data() + open->size())};
        const uint32_t guard = in.u32();
        std::string secret(in.data());
        if (guard != OWNER) { answer(request, DONE, std::move(secret)); return; }
        aside([=] {
            Failure why;
            if (auto open = openedByOwner(secret, why)) answer(request, DONE, std::move(*open)); else answer(request, why);
        });
    });
}
void forget(uint32_t request, Reader r) {
    std::string name(r.str());
    vault().run([=] {
        const DWORD e = changeSecrets([&](Pairs &all) {
            auto it = named(all, name);
            if (it == all.end()) return false;
            all.erase(it);
            return true;
        });
        if (e == ERROR_NOT_FOUND) answer(request, noSecret()); else answerError(request, e);
    });
}

const wchar_t *const SETTINGS = L"settings";
}

VEIN_LOAD {
    // Before what others do at the end, so that it is there to write what they keep then.
    disk();
    onCall("setting.set", [](uint32_t, Reader r) {
        const std::string name(r.str()), value(r.str());
        change(SETTINGS, [&](Pairs &all) {
            auto it = named(all, name);
            if (it == all.end()) { all.emplace_back(name, value); return true; }
            if (it->second == value) return false;
            it->second = value;
            return true;
        });
    });
    onCall("setting.unset", [](uint32_t, Reader r) {
        const auto name = r.str();
        change(SETTINGS, [&](Pairs &all) {
            auto it = named(all, name);
            if (it == all.end()) return false;
            all.erase(it);
            return true;
        });
    });
    onCall("setting.clear", [](uint32_t, Reader) { keepPairs(SETTINGS, {}); });
    onCall("setting.all", [](uint32_t request, Reader) {
        Bytes b;
        for (auto &[name, value] : keptPairs(SETTINGS)) { b.str(name); b.str(value); }
        reply(request, DONE, b);
    });
    onCall("secret.keep", keep);
    onCall("secret.get", get);
    onCall("secret.forget", forget);
}
}
