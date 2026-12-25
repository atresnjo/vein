#include "system.h"
#include <bcrypt.h>
#include <winhttp.h>
#include <algorithm>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace vein {

namespace sys {

const std::wstring &program() {
    static const auto &path = *new std::wstring(filled([](wchar_t *room, DWORD size) {
        DWORD n = GetModuleFileNameW(nullptr, room, size);
        return n < size ? n : size * 2;
    }));
    return path;
}
const std::wstring &programFolder() { static const auto &path = *new std::wstring(folderOf(program())); return path; }

// ---- Fields and words

uint64_t take64(Reader &r) { uint64_t low = r.u32(); return low | uint64_t(r.u32()) << 32; }
std::vector<std::string> takeList(Reader &r) {
    std::vector<std::string> all;
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) all.emplace_back(r.str());
    return all;
}
Pairs takePairs(Reader &r) {
    Pairs all;
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) { std::string name(r.str()); all.emplace_back(std::move(name), r.str()); }
    return all;
}
void put64(Bytes &b, uint64_t n) { b.u32(uint32_t(n)); b.u32(uint32_t(n >> 32)); }
Bytes list(const std::vector<std::string> &all) {
    Bytes b;
    b.u32(uint32_t(all.size()));
    for (auto &s : all) b.str(s);
    return b;
}

std::string lower(std::string_view s) { std::string t(s); for (char &c : t) if (c >= 'A' && c <= 'Z') c += 32; return t; }
bool same(std::string_view a, std::string_view b) { return a.size() == b.size() && lower(a) == lower(b); }
std::string joined(const std::vector<std::string> &all, std::string_view between) {
    std::string s;
    for (auto &one : all) { if (&one != &all.front()) s += between; s += one; }
    return s;
}
std::wstring uniqueName() {
    uint8_t random[16];
    BCryptGenRandom(nullptr, random, sizeof random, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    std::wstring s;
    for (uint8_t b : random) { s += L"0123456789abcdef"[b >> 4]; s += L"0123456789abcdef"[b & 15]; }
    return s;
}
std::wstring filled(const std::function<DWORD(wchar_t *, DWORD)> &fill) {
    std::wstring s(MAX_PATH, 0);
    for (;;) {
        DWORD n = fill(s.data(), DWORD(s.size()));
        if (n < s.size()) { s.resize(n); return s; }
        s.resize(n + 1);
    }
}

// ---- Outcomes

static int32_t outcome(DWORD e) {
    switch (e) {
        case ERROR_SUCCESS: return DONE;
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_DRIVE: case ERROR_NOT_FOUND: case ERROR_NO_ASSOCIATION: return NOTHING;
        case ERROR_CANCELLED: case ERROR_OPERATION_ABORTED: case ERROR_WINHTTP_OPERATION_CANCELLED: return CANCELLED;
        case ERROR_ACCESS_DENIED: case ERROR_WRITE_PROTECT: case ERROR_PRIVILEGE_NOT_HELD: case ERROR_ELEVATION_REQUIRED: return DENIED;
        case ERROR_NOT_SUPPORTED: case ERROR_CALL_NOT_IMPLEMENTED: return UNSUPPORTED;
        case WSAENETDOWN: case WSAENETUNREACH: case ERROR_NETWORK_UNREACHABLE: return OFFLINE;
        case ERROR_WINHTTP_TIMEOUT: case WSAETIMEDOUT: case ERROR_TIMEOUT: case ERROR_SEM_TIMEOUT: return TIMED_OUT;
    }
    return FAILED;
}
Failure failure(DWORD e) {
    if (FAILED(HRESULT(e)) && HRESULT_FACILITY(e) == FACILITY_WIN32) e = HRESULT_CODE(e);
    Failure f{outcome(e), {}};
    if (!e) return f;
    wchar_t *words = nullptr;
    HMODULE http = e >= WINHTTP_ERROR_BASE && e <= WINHTTP_ERROR_LAST ? GetModuleHandleW(L"winhttp.dll") : nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS | (http ? FORMAT_MESSAGE_FROM_HMODULE : FORMAT_MESSAGE_FROM_SYSTEM),
                             http, e, 0, reinterpret_cast<wchar_t *>(&words), 0, nullptr);
    while (n && words[n - 1] <= ' ') n--;
    f.words = n ? narrow({words, n}) : "Windows error " + std::to_string(e);
    LocalFree(words);
    return f;
}
void answer(uint32_t request, int32_t status, std::string body) {
    if (onMain()) reply(request, status, body);
    else post([=, body = std::move(body)] { reply(request, status, body); });
}

// ---- The ear

static const DWORD mainThread = GetCurrentThreadId();
bool onMain() { return GetCurrentThreadId() == mainThread; }

static auto &heard() { static auto &all = *new std::map<UINT, std::vector<Heard>>; return all; }
void onMessage(UINT message, Heard h) { heard()[message].push_back(std::move(h)); }
UINT ownMessage() { static UINT next = WM_APP + 100; return next++; }

static LRESULT CALLBACK listen(HWND w, UINT m, WPARAM a, LPARAM b) {
    std::optional<LRESULT> said;
    if (auto it = heard().find(m); it != heard().end()) {
        auto all = it->second;
        for (auto &h : all) if (auto one = h(a, b)) said = one;
    }
    return said ? *said : DefWindowProcW(w, m, a, b);
}
HWND ear() {
    // Not one for messages alone: that kind does not hear what Windows tells all of them.
    static const HWND w = [] {
        WNDCLASSEXW c{sizeof c};
        c.lpfnWndProc = listen; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"VeinEar";
        RegisterClassExW(&c);
        return CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
    }();
    return w;
}

// ---- Threads

struct Queue::Inside {
    std::mutex turn;
    std::condition_variable idle;
    std::deque<std::function<void()>> waiting;
    bool there = false;
    void work() {
        std::unique_lock l(turn);
        while (!waiting.empty()) {
            auto next = std::move(waiting.front());
            waiting.pop_front();
            l.unlock(); next(); next = nullptr; l.lock();
        }
        there = false;
        idle.notify_all();
    }
};
Queue::Queue() : inside(std::make_shared<Inside>()) { atEnd([this] { finish(); }); }
void Queue::run(std::function<void()> work) {
    std::lock_guard l(inside->turn);
    inside->waiting.push_back(std::move(work));
    if (inside->there) return;
    inside->there = true;
    aside([in = inside] { in->work(); });
}
void Queue::finish() { std::unique_lock l(inside->turn); inside->idle.wait(l, [&] { return !inside->there; }); }
Queue &disk() { static auto &q = *new Queue; return q; }

void aside(std::function<void()> work) {
    auto run = [](PTP_CALLBACK_INSTANCE i, void *p) {
        if (i) CallbackMayRunLong(i);
        std::unique_ptr<std::function<void()>> held(static_cast<std::function<void()> *>(p));
        Apartment com(COINIT_MULTITHREADED);
        (*held)();
    };
    auto *held = new std::function<void()>(std::move(work));
    if (!TrySubmitThreadpoolCallback(run, held, nullptr)) run(nullptr, held);
}
void apart(std::function<void()> work) {
    auto run = [](void *p) -> DWORD {
        std::unique_ptr<std::function<void()>> held(static_cast<std::function<void()> *>(p));
        Apartment com;
        (*held)();
        return 0;
    };
    auto *held = new std::function<void()>(std::move(work));
    if (HANDLE t = CreateThread(nullptr, 0, run, held, 0, nullptr)) CloseHandle(t); else delete held;
}

// ---- States and mail

void onState(const char *name, Now now, Follow follow) {
    onCall(name, [=](uint32_t request, Reader) {
        if (auto d = now()) { reply(request, DONE, *d); return; }
        struct Once { Stop stop; bool told = false; };
        auto once = std::make_shared<Once>();
        once->stop = follow([=] {
            auto d = once->told ? std::nullopt : now();
            if (!d) return;
            once->told = true;
            reply(request, DONE, *d);
            post([once] { if (once->stop) std::exchange(once->stop, nullptr)(); });
        });
    });
    onSource(name, [=](uint32_t slot, Reader) -> Stop {
        auto last = std::make_shared<std::optional<std::string>>();
        auto tell = [=] {
            auto d = now();
            if (!d || d->b == *last) return;
            *last = d->b;
            emit(slot, 0, 0, *d);
        };
        tell();
        return follow(tell);
    });
}
Stop Followers::add(std::function<void()> f) {
    uint64_t id = next++;
    all.emplace(id, std::move(f));
    return [this, id] { all.erase(id); };
}
void Followers::tell() const {
    auto now = all;
    for (auto &[id, f] : now) if (all.count(id)) f();
}

Stop claim(const char *name, std::function<void()> gone) {
    static auto &turns = *new std::map<std::string, uint64_t>;
    uint64_t turn = ++turns[name];
    return [name = std::string(name), turn, gone = std::move(gone)] { afterCommit([=] { if (turns[name] == turn) gone(); }); };
}

namespace { struct Box { std::deque<std::string> waiting; std::set<uint32_t> listeners; }; }
static auto &boxes() { static auto &all = *new std::map<std::string, Box>; return all; }
void onMail(const char *name) {
    Box &box = boxes()[name];
    onSource(name, [&box](uint32_t slot, Reader) -> Stop {
        box.listeners.insert(slot);
        for (auto &d : std::exchange(box.waiting, {})) emit(slot, 0, 0, d);
        return [&box, slot] { box.listeners.erase(slot); };
    });
}
void mail(const char *name, std::string body) {
    Box &box = boxes()[name];
    if (!box.listeners.empty()) { auto all = box.listeners; for (uint32_t slot : all) emit(slot, 0, 0, body); return; }
    if (box.waiting.size() == 16) box.waiting.pop_front();
    box.waiting.push_back(std::move(body));
}

HWND owner() { Window *w = front(); return w && IsWindowVisible(w->hwnd()) ? w->hwnd() : nullptr; }

}
}
