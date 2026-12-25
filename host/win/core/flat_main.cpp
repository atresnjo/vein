// The start, the end, time and timers are main.blood and time.blood. This is what they use in blood.h, and the functions of
// host.h and core.h that the C++ calls, a line or two each. It goes with the last C++ that calls them.
#include "blood.h"
#include "core.h"
#include <atomic>
#include <cstdarg>

namespace vein {
extern "C" {
// Exports of main.blood and time.blood that only C++ calls. Those that Blood calls too are in ../blood.h and blood.h.
void VeinFilePath(const char *path, uint64_t length, OutWide *out);
void VeinVariable(const char *name, uint64_t length, OutText *out);
void VeinMaybeQuit();
void VeinQuitNow();
void VeinLog(const uint8_t *text, uint64_t length);
void VeinAtEndWith(void (*f)(uint64_t data), uint64_t data);
void VeinWakeFrames();
void VeinPost(void (*f)(uint64_t data), uint64_t data);
}
}

using namespace vein;

namespace {
/// A `std::function` for Blood to hold: what a timer or the frame clock calls.
template <class R, class... A> struct Held final : IUnknown {
    explicit Held(std::function<R(A...)> f) : f(std::move(f)) {}
    std::function<R(A...)> f;
    std::atomic<ULONG> count{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override { *o = iid == __uuidof(IUnknown) ? this : nullptr; if (*o) AddRef(); return *o ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --count; if (!n) delete this; return n; }
    static R call(A... a, IUnknown *me) { return static_cast<Held *>(me)->f(a...); }
};
std::string written(const char *format, va_list all) {
    va_list again;
    va_copy(again, all);
    std::string s(size_t(std::max(_vscprintf(format, again), 0)) + 1, 0);
    va_end(again);
    vsnprintf(s.data(), s.size(), format, all);
    s.pop_back();
    return s;
}
/// Runs one that was handed over as a number, once.
void ran(uint64_t p) { const std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()> *>(p)); (*f)(); }
Com<IUnknown> hold(IUnknown *made) { Com<IUnknown> c; c.Attach(made); return c; }

/// main.blood's answers, for C++ to refer to.
struct { App app; std::wstring data, cache, resources; } known;
std::string word(uint32_t which) { const Reader r = VeinAppText(which); return {reinterpret_cast<const char *>(r.at), size_t(r.end - r.at)}; }
std::vector<std::string> texts(uint32_t which) {
    Reader r = VeinAppList(which);
    std::vector<std::string> all;
    for (uint32_t n = r.u32(); n; n--) all.emplace_back(r.str());
    return all;
}
}

extern "C" {
void VeinLoads() { Loader::run(); }
void VeinKnowApp() {
    known.app = {word(APP_ID), word(APP_NAME), word(APP_VERSION), word(APP_BUILD), texts(APP_SCHEMES), texts(APP_LANGUAGES), texts(APP_FILES)};
    const Size first = VeinAppSize(false), smallest = VeinAppSize(true);
    known.app.width = first.w; known.app.height = first.h; known.app.minWidth = smallest.w; known.app.minHeight = smallest.h;
    known.data = wide(word(FOLDER_DATA)); known.cache = wide(word(FOLDER_CACHE)); known.resources = wide(word(FOLDER_RESOURCES));
}
void VeinStartWindows() { startWindows(); }
void VeinOpenMain() { openMain(); }
void VeinStartLoop() { startLoop(); }
void VeinShowMain() { showMain(); }
void VeinCloseAll() { closeAll(); }
bool VeinDrawWindows() { return drawWindows(); }
void VeinHandling(bool begins) { alignas(Handling) static char it[sizeof(Handling)]; if (begins) new (it) Handling; else reinterpret_cast<Handling *>(it)->~Handling(); }
}

namespace vein {
void log(const char *format, ...) { va_list all; va_start(all, format); const std::string s = written(format, all); va_end(all); VeinLog(reinterpret_cast<const uint8_t *>(s.data()), s.size()); }
void die(const char *format, ...) { va_list all; va_start(all, format); const std::string s = written(format, all); va_end(all); VeinHalt(reinterpret_cast<const uint8_t *>(s.data()), s.size()); }
bool developing() { return VeinDeveloping(); }
bool scripted() { return VeinScripted(); }
const App &app() { return known.app; }
const std::wstring &dataFolder() { return known.data; }
const std::wstring &cacheFolder() { return known.cache; }
const std::wstring &resourceFolder() { return known.resources; }
std::wstring file(std::string_view path) { std::wstring s; VeinFilePath(path.data(), path.size(), out(s)); return s; }
std::string variable(const char *name) { std::string s; VeinVariable(name, strlen(name), out(s)); return s; }
DWORD openOutside(const std::wstring &what) { const std::string s = narrow(what); return VeinOpenOutside(s.data(), s.size()); }
void notYet(std::string_view what) { VeinNotYet(what.data(), what.size()); }
void atEnd(std::function<void()> fn) { VeinAtEndWith(ran, uint64_t(new std::function(std::move(fn)))); }
bool quitting() { return VeinQuitting(); }
void maybeQuit() { VeinMaybeQuit(); }
void quitNow() { VeinQuitNow(); ExitProcess(0); }
Hooks &hooks() { static auto &h = *new Hooks; return h; }

double now() { return VeinNow(); }
void post(std::function<void()> fn) { VeinPost(ran, uint64_t(new std::function(std::move(fn)))); }
Timer after(uint32_t ms, std::function<void()> fn) { return VeinAfter(ms, Held<void>::call, hold(new Held<void>(std::move(fn))).Get()); }
void cancel(Timer t) { VeinCancel(t); }
void wakeFrames() { VeinWakeFrames(); }
Ticket frames(std::function<bool(double)> tick) { return VeinFrames(Held<bool, double>::call, hold(new Held<bool, double>(std::move(tick))).Get()); }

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
}
