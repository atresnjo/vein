// What stays C++ of the program's start: `wWinMain`, which starts the host's Blood and goes on in main.blood, and the last words
// of a program that ends itself. A trap of the host's Blood ends here, so nothing in `die` may ask Blood again.
#include "core.h"
#include <cstdarg>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace vein {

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
    return "vein: " + s + "\n";
}
void log(const char *format, ...) {
    va_list all;
    va_start(all, format);
    sayPlainly(written(format, all));
    va_end(all);
}
void die(const char *format, ...) {
    va_list all;
    va_start(all, format);
    std::string s = written(format, all);
    va_end(all);
    sayPlainly(s);
    reportCrash(s.c_str());
    // Without a console nobody would know why it went.
    if (!developing() && !scripted()) MessageBoxW(nullptr, wide(s).c_str(), wide(app().name).c_str(), MB_ICONERROR | MB_SETFOREGROUND);
    TerminateProcess(GetCurrentProcess(), 3);
    std::abort();
}
/// Whether the environment has something under that name.
static bool given(const wchar_t *name) { return GetEnvironmentVariableW(name, nullptr, 0) > 1; }
bool developing() { static const bool yes = given(L"VEIN_RUN"); return yes; }
bool scripted() { static const bool yes = given(L"VEIN_SCRIPT"); return yes; }
}

extern "C" void vein_host_load();
extern "C" void VeinKnowApp();
extern "C" void VeinRun();
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    vein_host_load(); // the `load` of each file in Blood: before COM, for they only register
    VeinKnowApp();
    VeinRun();
    // Threads of Blood's and of parts may still run: nothing is taken apart below them.
    ExitProcess(0);
}
