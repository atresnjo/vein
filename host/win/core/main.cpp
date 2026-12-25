// The program: starting, the message loop, time, threads, and what every file asks of the system.
#include "core.h"
#include "../text/input.h"
#include <crtdbg.h>
#include <dwmapi.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <atomic>
#include <cstdarg>
#include <deque>
#include <set>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace vein {

// ---- Words

std::wstring wide(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string narrow(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::string variable(const char *name) {
    std::wstring key = wide(name), value(256, 0);
    for (;;) {
        DWORD n = GetEnvironmentVariableW(key.c_str(), value.data(), DWORD(value.size()));
        if (n < value.size()) { value.resize(n); return narrow(value); }
        value.resize(n);
    }
}

static HANDLE errors() {
    static const HANDLE h = [] {
        HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
        // A program with windows has no console; the one that started it from one wants to read along.
        if ((!h || h == INVALID_HANDLE_VALUE) && developing() && AttachConsole(ATTACH_PARENT_PROCESS))
            h = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        return h;
    }();
    return h;
}
void sayPlainly(std::string line) {
    OutputDebugStringW(wide(line).c_str());
    DWORD n;
    if (HANDLE h = errors(); h && h != INVALID_HANDLE_VALUE) WriteFile(h, line.data(), DWORD(line.size()), &n, nullptr);
}
static std::string written(const char *format, va_list all) {
    va_list again;
    va_copy(again, all);
    int n = _vscprintf(format, again);
    va_end(again);
    std::string s(size_t(std::max(n, 0)) + 1, 0);
    vsnprintf(s.data(), s.size(), format, all);
    s.pop_back();
    return s;
}
void log(const char *format, ...) {
    va_list all;
    va_start(all, format);
    sayPlainly("vein: " + written(format, all) + "\n");
    va_end(all);
}
void die(const char *format, ...) {
    va_list all;
    va_start(all, format);
    std::string s = written(format, all);
    va_end(all);
    VeinHalt(reinterpret_cast<const uint8_t *>(s.data()), s.size());
}
void notYet(std::string_view what) {
    static auto &said = *new std::set<std::string, std::less<>>;
    if (said.emplace(what).second) log("not on Windows yet: %.*s", int(what.size()), what.data());
}

bool developing() { static const bool yes = !variable("VEIN_RUN").empty(); return yes; }
bool scripted() { static const bool yes = !variable("VEIN_SCRIPT").empty(); return yes; }

// ---- The app

static const std::wstring &program() {
    static const auto &path = *[] {
        auto *s = new std::wstring(MAX_PATH, 0);
        for (;;) {
            DWORD n = GetModuleFileNameW(nullptr, s->data(), DWORD(s->size()));
            if (n < s->size()) { s->resize(n); return s; }
            s->resize(s->size() * 2);
        }
    }();
    return path;
}
static std::vector<std::string> words(std::string_view s) {
    std::vector<std::string> all;
    while (!s.empty()) {
        auto one = s.substr(0, s.find(' '));
        s.remove_prefix(std::min(s.size(), one.size() + 1));
        if (!one.empty()) all.emplace_back(one);
    }
    return all;
}
const App &app() {
    static const App &known = *[] {
        auto *a = new App;
        if (HRSRC r = FindResourceW(nullptr, L"VEIN", RT_RCDATA)) {
            std::string_view all(static_cast<const char *>(LockResource(LoadResource(nullptr, r))), SizeofResource(nullptr, r));
            while (!all.empty()) {
                auto line = all.substr(0, all.find('\n'));
                all.remove_prefix(std::min(all.size(), line.size() + 1));
                while (!line.empty() && (line.back() == '\r' || line.back() == 0)) line.remove_suffix(1);
                size_t is = line.find('=');
                if (is == line.npos) continue;
                auto key = line.substr(0, is);
                std::string value(line.substr(is + 1));
                auto number = [&](float &n) { float v = strtof(value.c_str(), nullptr); if (v > 0) n = v; };
                if (key == "id") a->id = value;
                else if (key == "name") a->name = value;
                else if (key == "version") a->version = value;
                else if (key == "build") a->build = value;
                else if (key == "schemes") a->schemes = words(value);
                else if (key == "languages") a->languages = words(value);
                else if (key == "files") a->files = words(value);
                else if (key == "width") number(a->width);
                else if (key == "height") number(a->height);
                else if (key == "min_width") number(a->minWidth);
                else if (key == "min_height") number(a->minHeight);
            }
        }
        std::wstring stem = program().substr(program().rfind(L'\\') + 1);
        if (size_t dot = stem.rfind(L'.'); dot != stem.npos) stem.resize(dot);
        if (a->name.empty()) a->name = narrow(stem);
        if (a->id.empty()) a->id = "vein." + narrow(stem);
        return a;
    }();
    return known;
}
static std::wstring local() {
    PWSTR p = nullptr;
    std::wstring s;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &p))) s = p;
    CoTaskMemFree(p);
    return s;
}
const std::wstring &dataFolder() {
    static const auto &path = *new std::wstring([] { std::string own = variable("VEIN_DATA"); return own.empty() ? local() + L"\\" + wide(app().id) : wide(own); }());
    return path;
}
const std::wstring &cacheFolder() { static const auto &path = *new std::wstring(dataFolder() + L"\\cache"); return path; }
const std::wstring &resourceFolder() { static const auto &path = *new std::wstring(program().substr(0, program().rfind(L'\\')) + L"\\resources"); return path; }
std::wstring file(std::string_view path) {
    std::wstring p = wide(path);
    for (wchar_t &c : p) if (c == L'/') c = L'\\';
    bool whole = p.size() > 1 && (p[1] == L':' || (p[0] == L'\\' && p[1] == L'\\'));
    return whole ? p : resourceFolder() + L"\\" + p;
}
DWORD openOutside(const std::wstring &what) {
    if (scripted()) { log("open: %s", narrow(what).c_str()); return 0; }
    SHELLEXECUTEINFOW e{sizeof e};
    e.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    e.lpVerb = L"open";
    e.lpFile = what.c_str();
    e.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&e) ? 0 : GetLastError();
}

static auto &begins() { static auto &all = *new std::vector<std::function<bool()>>; return all; }
static auto &ends() { static auto &all = *new std::vector<std::function<void()>>; return all; }
void atLaunch(std::function<bool()> fn) { begins().push_back(std::move(fn)); }
void atEnd(std::function<void()> fn) { ends().push_back(std::move(fn)); }
static bool ending;
bool quitting() { return ending; }
void quit() {
    if (ending) return;
    lifeQuitting();
    ending = true;
    closeAll();
    PostQuitMessage(0);
}
void maybeQuit() { if (!ending && (!hooks().mayQuit || hooks().mayQuit())) quit(); }
/// What parts do at the end, once.
static void finish() {
    ending = true;
    while (!ends().empty()) { auto fn = std::move(ends().back()); ends().pop_back(); fn(); }
}
void quitNow() {
    quit();
    finish();
    ExitProcess(0);
}
Hooks &hooks() { static auto &h = *new Hooks; return h; }

// ---- Time and threads

double now() {
    static const double each = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / double(f.QuadPart); }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) * each;
}

enum { RUN = WM_APP + 1, FRAME };
/// Hears of what waits. A window's messages come through also while the user drags one, or a menu is open.
static HWND ear;

static std::mutex postLock;
static auto &posted() { static auto &all = *new std::deque<std::function<void()>>; return all; }
void post(std::function<void()> fn) {
    std::lock_guard l(postLock);
    posted().push_back(std::move(fn));
    if (posted().size() == 1 && ear) PostMessageW(ear, RUN, 0, 0);
}
static void runPosted() {
    std::unique_lock l(postLock);
    // Those there are now. What they post in turn waits for the next time.
    for (size_t n = posted().size(); n && !posted().empty() && !ending; n--) {
        auto fn = std::move(posted().front());
        posted().pop_front();
        const bool more = !posted().empty();
        l.unlock();
        // One that waits for the user, a dialog or a drag, runs a loop of its own: the others go on in there.
        if (more) PostMessageW(ear, RUN, 0, 0);
        fn();
        fn = nullptr;
        l.lock();
    }
}

struct Due { Timer id; uint32_t each; std::function<void()> fn; };
static auto &timers() { static auto &all = *new std::multimap<double, Due>; return all; }
static Timer lastTimer;
static void arm() {
    if (!ear) return;
    if (timers().empty()) { KillTimer(ear, 1); return; }
    SetTimer(ear, 1, UINT(std::clamp(std::ceil(timers().begin()->first - now()), 1.0, 1e9)), nullptr);
}
static Timer add(uint32_t ms, uint32_t each, std::function<void()> fn) {
    Timer id = ++lastTimer;
    timers().emplace(now() + ms, Due{id, each, std::move(fn)});
    arm();
    return id;
}
Timer after(uint32_t ms, std::function<void()> fn) { return add(ms, 0, std::move(fn)); }
Timer every(uint32_t ms, std::function<void()> fn) { ms = std::max(ms, 1u); return add(ms, ms, std::move(fn)); }
void cancel(Timer t) {
    if (!t) return;
    for (auto i = timers().begin(); i != timers().end(); ++i) if (i->second.id == t) { timers().erase(i); return; }
}
static void ring() {
    // Those due when it rang: one that starts itself anew waits for the next time.
    const double until = now() + 0.5;
    const Timer newest = lastTimer;
    while (!ending) {
        auto i = timers().begin();
        while (i != timers().end() && i->first <= until && i->second.id > newest) ++i;
        if (i == timers().end() || i->first > until) break;
        Due d = std::move(i->second);
        const double was = i->first;
        timers().erase(i);
        auto fn = d.fn;
        // Back in line first, so that it can cancel itself; behind time it does not catch up.
        if (d.each) { const double next = std::max(was + d.each, until + 0.5); timers().emplace(next, std::move(d)); }
        fn();
    }
    arm();
}

// The frame clock: a thread waits for the compositor and tells this one, once at a time, while something moves.
static struct {
    std::vector<std::pair<Ticket, std::function<bool(double)>>> all;
    Ticket last = 0;
    HANDLE wanted = nullptr;
    std::atomic<bool> awake = false, waiting = false;
    bool any = false; // a window asked
} frameClock;
static DWORD WINAPI beat(void *) {
    SetThreadDescription(GetCurrentThread(), L"vein.frames");
    for (;;) {
        WaitForSingleObject(frameClock.wanted, INFINITE);
        bool first = true;
        while (frameClock.awake) {
            // The first after a rest comes at once.
            if (!std::exchange(first, false)) {
                const double t = now();
                // It returns at once when there is no compositor, or no screen that is on.
                if (FAILED(DwmFlush()) || now() - t < 0.5) Sleep(10);
            }
            if (frameClock.awake && !frameClock.waiting.exchange(true) && !PostMessageW(ear, FRAME, 0, 0)) frameClock.waiting = false;
        }
    }
}
void wakeFrames() {
    frameClock.any = true;
    if (frameClock.wanted && !frameClock.awake.exchange(true)) SetEvent(frameClock.wanted);
}
Ticket frames(std::function<bool(double)> tick) {
    frameClock.all.emplace_back(++frameClock.last, std::move(tick));
    wakeFrames();
    return frameClock.last;
}
void stopFrames(Ticket t) {
    for (size_t i = 0; i < frameClock.all.size(); i++) if (frameClock.all[i].first == t) { frameClock.all.erase(frameClock.all.begin() + i); return; }
}
static void frame() {
    const double t = now();
    frameClock.any = false;
    std::vector<Ticket> turn;
    for (auto &one : frameClock.all) turn.push_back(one.first);
    for (Ticket id : turn) {
        auto i = std::find_if(frameClock.all.begin(), frameClock.all.end(), [&](auto &one) { return one.first == id; });
        if (i == frameClock.all.end()) continue;
        auto tick = i->second;
        if (!tick(t)) stopFrames(id);
    }
    drawWindows();
    frameClock.waiting = false;
    if (frameClock.all.empty() && !frameClock.any) frameClock.awake = false;
}

static LRESULT CALLBACK hear(HWND h, UINT msg, WPARAM w, LPARAM l) {
    Working at(true);
    Handling one;
    switch (msg) {
        case RUN: runPosted(); return 0;
        case FRAME: if (!ending) frame(); return 0;
        case WM_TIMER: ring(); return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
static void startClock() {
    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = hear; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"VeinCore";
    RegisterClassExW(&c);
    ear = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, c.hInstance, nullptr);
    if (!ear) die("no window to hear with: %lu", GetLastError());
    frameClock.wanted = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CloseHandle(CreateThread(nullptr, 256 << 10, beat, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr));
    if (!posted().empty()) PostMessageW(ear, RUN, 0, 0);
    arm();
}

extern "C" void vein_host_load();
static int run() {
    vein_host_load(); // the `load` of each file in Blood: before COM, for they only register
    if (hooks().instead()) return 0;
    SetThreadDescription(GetCurrentThread(), L"vein.main");
    const std::string crashes = narrow(cacheFolder() + L"\\crashes"), about = app().name + " (" + app().id + ") " + app().version + ", build " + app().build;
    VeinCrashReports(crashes.data(), crashes.size(), app().name.data(), app().name.size(), about.data(), about.size());
    if (HRESULT hr = OleInitialize(nullptr); FAILED(hr)) die("no COM: 0x%08lx", hr);
    SetCurrentProcessExplicitAppUserModelID(wide(app().id).c_str());
    startClock();
    auto first = begins();
    for (auto &fn : first) if (!fn()) return 0;
    startDevices();
    startApp();
    startWindows();
    openMain();
    startLoop();
    showMain();
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        // An input method has a key before the app: it may change the text in here.
        { Working at; Handling one; if (text::eats(m)) continue; }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    finish();
    return 0;
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int code = vein::run();
    // Threads of Blood's and of parts may still run: nothing is taken apart below them.
    ExitProcess(UINT(code));
}
