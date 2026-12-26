// What is left of an app that crashed, in the folder `crashes` of its cache: a minidump for a debugger, and a page of text
// with where it happened. Names of functions come from the app's .pdb when it lies beside the app or in the folder above.
//
// A thread that waits from the start on does the work: the one that crashed may have no stack left, or hold a lock.
//
// This file stays C++, while the rest of the host is Blood. Code of Blood's needs a stack, sound memory and its runtime, and after
// a crash any of these may be what broke: the report would be lost just when it matters most. For the same reason nothing here
// calls the rest of the host. It includes crash.h and what comes with Windows and C++, nothing else of the host, and what it has to
// know of the app it is told at the start.
#include "crash.h"
#include <windows.h>
#include <algorithm>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <dbghelp.h>
#pragma comment(lib, "user32.lib")

namespace {

static const DWORD TRAP = 0xE056454E; // a code of our own, for what is no exception of Windows
static struct {
    HANDLE wanted = nullptr, done = nullptr;
    std::wstring folder, stem; // of the files
    std::wstring name;         // the app's
    std::string about;         // the app and the system, written down while all is well
    // Of the crash
    volatile LONG taken = 0;
    EXCEPTION_POINTERS *at = nullptr;
    DWORD thread = 0;
    const char *why = nullptr;
} crash;

std::wstring wide(std::string_view s) {
    std::wstring w(s.size(), 0); // never more units than bytes
    w.resize(size_t(s.empty() ? 0 : MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()))));
    return w;
}
std::string narrow(std::wstring_view w) {
    std::string s(w.size() * 3, 0);
    s.resize(size_t(w.empty() ? 0 : WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr)));
    return s;
}
bool given(const wchar_t *variable) { return GetEnvironmentVariableW(variable, nullptr, 0) > 1; } // one is the end of an empty one
/// By `vein run` or `vein dev`, or by a script: nobody waits for a window then.
bool watched() { static const bool yes = given(L"VEIN_RUN") || given(L"VEIN_SCRIPT"); return yes; }
/// To where the log goes.
void say(const std::string &line) {
    OutputDebugStringW(wide(line).c_str());
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if ((!h || h == INVALID_HANDLE_VALUE) && given(L"VEIN_RUN")) {
        AttachConsole(ATTACH_PARENT_PROCESS); // it fails where the log did so before
        h = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    DWORD n;
    if (h && h != INVALID_HANDLE_VALUE) WriteFile(h, line.data(), DWORD(line.size()), &n, nullptr);
}
/// With those around it.
void makeFolder(const std::wstring &path) {
    for (size_t at = path.find(L'\\'); at != path.npos; at = path.find(L'\\', at + 1)) CreateDirectoryW(path.substr(0, at).c_str(), nullptr);
    CreateDirectoryW(path.c_str(), nullptr);
}

/// From the system's folder alone, and only once it is needed.
struct Help {
    HMODULE lib = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    template <class T> T *find(const char *name) const { return lib ? reinterpret_cast<T *>(reinterpret_cast<void *>(GetProcAddress(lib, name))) : nullptr; }
    decltype(MiniDumpWriteDump) *dump = find<decltype(MiniDumpWriteDump)>("MiniDumpWriteDump");
    decltype(SymInitializeW) *start = find<decltype(SymInitializeW)>("SymInitializeW");
    decltype(SymSetOptions) *options = find<decltype(SymSetOptions)>("SymSetOptions");
    decltype(StackWalk64) *walk = find<decltype(StackWalk64)>("StackWalk64");
    decltype(SymFunctionTableAccess64) *table = find<decltype(SymFunctionTableAccess64)>("SymFunctionTableAccess64");
    decltype(SymGetModuleBase64) *base = find<decltype(SymGetModuleBase64)>("SymGetModuleBase64");
    decltype(SymFromAddrW) *name = find<decltype(SymFromAddrW)>("SymFromAddrW");
    decltype(SymGetLineFromAddrW64) *line = find<decltype(SymGetLineFromAddrW64)>("SymGetLineFromAddrW64");
};

static std::string text(const char *format, ...) {
    char s[1024];
    va_list all;
    va_start(all, format);
    vsnprintf(s, sizeof s, format, all);
    va_end(all);
    return s;
}
static const char *meaning(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION: return "access violation";
        case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
        case EXCEPTION_BREAKPOINT: return "breakpoint";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "misaligned data";
        case EXCEPTION_INT_DIVIDE_BY_ZERO: return "division by zero";
        case EXCEPTION_IN_PAGE_ERROR: return "a page could not be read";
        case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
        case 0xE06D7363: return "C++ exception";
        case 0xC0000374: return "heap corruption";
        case TRAP: return "stopped by itself";
    }
    return "exception";
}
/// One place in the code: `Gallery.exe+0x1234 host.win.core.loop.leave +0x20 (loop.blood:150)`.
static std::string place(const Help &h, HANDLE self, DWORD64 at, bool returns) {
    HMODULE module = nullptr;
    std::string s;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(at), &module) && module) {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(module, path, MAX_PATH);
        const wchar_t *name = wcsrchr(path, L'\\');
        s = narrow(name ? name + 1 : path) + text("+0x%llx", at - reinterpret_cast<DWORD64>(module));
    } else s = text("0x%llx", at);
    // The address to return to may be the first of the next line.
    const DWORD64 in = returns && at ? at - 1 : at;
    alignas(SYMBOL_INFOW) char room[sizeof(SYMBOL_INFOW) + 512 * sizeof(wchar_t)] = {};
    auto *symbol = reinterpret_cast<SYMBOL_INFOW *>(room);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
    symbol->MaxNameLen = 511;
    DWORD64 past = 0;
    if (h.name && h.name(self, in, &past, symbol)) s += " " + narrow(symbol->Name) + text(" +0x%llx", past + (at - in));
    IMAGEHLP_LINEW64 line{};
    line.SizeOfStruct = sizeof line;
    DWORD column = 0;
    if (h.line && h.line(self, in, &column, &line) && line.FileName) {
        const std::wstring file = line.FileName;
        const size_t cut = file.find_last_of(L"/\\");
        s += " (" + narrow(cut == file.npos ? file : file.substr(cut + 1)) + text(":%lu)", line.LineNumber);
    }
    return s;
}
static std::string stack(const Help &h, HANDLE self, HANDLE thread, CONTEXT context) {
    if (!h.walk || !h.table || !h.base) return "    (no dbghelp.dll)\n";
    STACKFRAME64 f{};
    f.AddrPC.Mode = f.AddrFrame.Mode = f.AddrStack.Mode = AddrModeFlat;
#if defined(_M_ARM64)
    const DWORD machine = IMAGE_FILE_MACHINE_ARM64;
    f.AddrPC.Offset = context.Pc; f.AddrFrame.Offset = context.Fp; f.AddrStack.Offset = context.Sp;
#else
    const DWORD machine = IMAGE_FILE_MACHINE_AMD64;
    f.AddrPC.Offset = context.Rip; f.AddrFrame.Offset = context.Rbp; f.AddrStack.Offset = context.Rsp;
#endif
    std::string all;
    for (int i = 0; i < 128 && h.walk(machine, self, thread, &f, &context, nullptr, h.table, h.base, nullptr) && f.AddrPC.Offset; i++)
        all += text("%4d  ", i) + place(h, self, f.AddrPC.Offset, i > 0) + "\n";
    return all.empty() ? "    (nothing)\n" : all;
}
static bool keep(const std::wstring &path, std::string_view bytes) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool well = WriteFile(f, bytes.data(), DWORD(bytes.size()), &n, nullptr) && n == bytes.size();
    CloseHandle(f);
    return well;
}
static void write() {
    const HANDLE self = GetCurrentProcess();
    const Help h;
    SYSTEMTIME t;
    GetLocalTime(&t);
    makeFolder(crash.folder);
    const std::wstring name = crash.stem + wide(text("-%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond)), path = crash.folder + L"\\" + name;
    // The dump first: it needs nothing of what may be broken.
    bool dumped = false;
    if (h.dump) {
        HANDLE f = CreateFileW((path + L".dmp").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION at{crash.thread, crash.at, FALSE};
            const auto kind = MINIDUMP_TYPE(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpWithProcessThreadData);
            dumped = h.dump(self, GetCurrentProcessId(), f, kind, &at, nullptr, nullptr);
            CloseHandle(f);
            if (!dumped) DeleteFileW((path + L".dmp").c_str());
        }
    }
    const EXCEPTION_RECORD &r = *crash.at->ExceptionRecord;
    std::string s = crash.about + text("When:    %04d-%02d-%02d %02d:%02d:%02d\nWhat:    0x%08lx, %s", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, r.ExceptionCode, meaning(r.ExceptionCode));
    if ((r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || r.ExceptionCode == EXCEPTION_IN_PAGE_ERROR) && r.NumberParameters >= 2)
        s += text(" %s 0x%llx", r.ExceptionInformation[0] == 0 ? "reading" : r.ExceptionInformation[0] == 1 ? "writing" : "running", static_cast<unsigned long long>(r.ExceptionInformation[1]));
    s += "\n";
    if (crash.why) s += "Why:     " + std::string(crash.why) + "\n";
    // So much is kept should the rest fail, as looking up names in a broken process can.
    keep(path + L".txt", s);
    keep(crash.folder + L"\\unseen", narrow(name) + ".txt");
    if (h.options) h.options(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
    if (h.start) {
        // The build puts the symbols beside the app's folder, not in it.
        wchar_t program[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, program, MAX_PATH);
        std::wstring in = program;
        in.resize(std::min(in.size(), in.rfind(L'\\')));
        h.start(self, (in + L";" + in + L"\\..").c_str(), TRUE);
    }
    if (HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME, FALSE, crash.thread)) {
        PWSTR called = nullptr;
        s += text("Thread:  %lu", crash.thread);
        if (SUCCEEDED(GetThreadDescription(thread, &called)) && called && *called) s += " " + narrow(called);
        LocalFree(called);
        s += "\n\n" + stack(h, self, thread, *crash.at->ContextRecord);
        CloseHandle(thread);
    }
    if (dumped) s += "\nThe dump beside this file opens in WinDbg and Visual Studio. It has the parts of the memory the threads were using.\n";
    keep(path + L".txt", s);
    say("vein: crashed; what is known is in " + narrow(path) + ".txt\n" + s);
}
static DWORD WINAPI waiting(void *) {
    SetThreadDescription(GetCurrentThread(), L"vein.crash");
    WaitForSingleObject(crash.wanted, INFINITE);
    write();
    SetEvent(crash.done);
    return 0;
}
static void hand(EXCEPTION_POINTERS *at, const char *why) {
    // One crash is told of; whoever comes second waits for the end.
    if (InterlockedExchange(&crash.taken, 1)) { Sleep(20000); return; }
    crash.at = at;
    crash.thread = GetCurrentThreadId();
    crash.why = why;
    SetEvent(crash.wanted);
    // The names may take a while; a lock this thread holds may keep them from ever coming.
    WaitForSingleObject(crash.done, 15000);
}
static LONG WINAPI unhandled(EXCEPTION_POINTERS *at) {
    hand(at, nullptr);
    // A window of the system's would be in the way there.
    if (watched()) TerminateProcess(GetCurrentProcess(), at->ExceptionRecord->ExceptionCode);
    return EXCEPTION_CONTINUE_SEARCH;
}
/// The app is about to end by itself, for this reason.
static void report(const char *why) {
    if (!crash.wanted) return;
    static CONTEXT context;
    static EXCEPTION_RECORD record;
    RtlCaptureContext(&context);
    record.ExceptionCode = TRAP;
    record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
#if defined(_M_ARM64)
    record.ExceptionAddress = reinterpret_cast<void *>(context.Pc);
#else
    record.ExceptionAddress = reinterpret_cast<void *>(context.Rip);
#endif
    EXCEPTION_POINTERS at{&record, &context};
    hand(&at, why);
}
[[noreturn]] static void ended(const char *why) {
    report(why);
    TerminateProcess(GetCurrentProcess(), 3);
    for (;;) Sleep(INFINITE);
}
/// The newest reports stay, a text and a dump each.
static void tidy() {
    std::vector<std::wstring> all;
    WIN32_FIND_DATAW d;
    HANDLE f = FindFirstFileW((crash.folder + L"\\" + crash.stem + L"-*.txt").c_str(), &d);
    if (f == INVALID_HANDLE_VALUE) return;
    do all.push_back(d.cFileName); while (FindNextFileW(f, &d));
    FindClose(f);
    // Their names begin alike and go on with the time.
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i + 5 < all.size(); i++) {
        const std::wstring path = crash.folder + L"\\" + all[i].substr(0, all[i].size() - 4);
        DeleteFileW((path + L".txt").c_str());
        DeleteFileW((path + L".dmp").c_str());
    }
}
/// Without a console nobody would know why it went.
[[noreturn]] static void stop(const std::string &line) {
    say(line);
    report(line.c_str());
    if (!watched()) {
        std::wstring name = crash.name;
        if (name.empty()) { // before `VeinCrashReports`
            wchar_t path[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, path, MAX_PATH);
            const wchar_t *file = wcsrchr(path, L'\\');
            name = file ? file + 1 : path;
        }
        MessageBoxW(nullptr, wide(line).c_str(), name.c_str(), MB_ICONERROR | MB_SETFOREGROUND);
    }
    TerminateProcess(GetCurrentProcess(), 3);
    for (;;) Sleep(INFINITE);
}
}

void VeinHalt(const uint8_t *text, uint64_t length) { stop("vein: " + std::string(reinterpret_cast<const char *>(text), size_t(length)) + "\n"); }
void VeinTrapped(const char *message) { stop("vein: the host trapped: " + std::string(message ? message : "") + "\n"); }

void VeinCrashReports(const char *folder, uint64_t folderLength, const char *name, uint64_t nameLength, const char *about, uint64_t aboutLength) {
    crash.folder = wide({folder, size_t(folderLength)});
    crash.stem = crash.name = wide({name, size_t(nameLength)});
    watched(); // found out while all is well
    for (wchar_t &c : crash.stem) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'_';
    OSVERSIONINFOW v{sizeof v};
    if (HMODULE nt = GetModuleHandleW(L"ntdll.dll"))
        if (auto version = reinterpret_cast<LONG(WINAPI *)(OSVERSIONINFOW *)>(reinterpret_cast<void *>(GetProcAddress(nt, "RtlGetVersion")))) version(&v);
#if defined(_M_ARM64)
    const char *machine = "ARM64";
#else
    const char *machine = "x64";
#endif
    crash.about = "App:     " + std::string(about, size_t(aboutLength)) + text(", %s\nWindows: %lu.%lu.%lu\n", machine, v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    crash.wanted = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    crash.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE thread = crash.wanted && crash.done ? CreateThread(nullptr, 1 << 20, waiting, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr) : nullptr;
    if (!thread) { if (crash.wanted) CloseHandle(std::exchange(crash.wanted, nullptr)); return; }
    CloseHandle(thread);
    // Room for the handler where the stack ran over.
    ULONG spare = 32 << 10;
    SetThreadStackGuarantee(&spare);
    SetUnhandledExceptionFilter(unhandled);
    std::set_terminate([] { ended("std::terminate: an exception nobody caught"); });
    _set_purecall_handler([] { ended("a pure virtual function was called"); });
    _set_invalid_parameter_handler([](const wchar_t *, const wchar_t *, const wchar_t *, unsigned, uintptr_t) { ended("the C library was given an argument it does not take"); });
    signal(SIGABRT, [](int) { ended("abort"); });
    tidy();
    const std::wstring unseen = crash.folder + L"\\unseen";
    HANDLE f = CreateFileW(unseen.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char last[1024];
    DWORD n = 0;
    ReadFile(f, last, sizeof last, &n, nullptr);
    CloseHandle(f);
    DeleteFileW(unseen.c_str());
    say("vein: the app crashed the last time; see " + narrow(crash.folder) + "\\" + std::string(last, n) + "\n");
}
