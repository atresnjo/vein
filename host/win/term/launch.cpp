// Adapted from other work and changed; see THIRD_PARTY.md.
//
// Finding a program, writing its command line and its environment, and starting it in its job.
#include "launch.h"
#include <tlhelp32.h>
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "user32.lib")

namespace vein::programs {

// ---- The environment

struct NoCase { bool operator()(const std::wstring &a, const std::wstring &b) const { return CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE) == CSTR_LESS_THAN; } };
/// Sorted without their case, as Windows wants the names.
using Names = std::map<std::wstring, std::wstring, NoCase>;

static Names surroundings(const Command &c) {
    Names all;
    if (wchar_t *block = GetEnvironmentStringsW()) {
        for (const wchar_t *p = block; *p; p += wcslen(p) + 1) {
            const std::wstring_view one(p);
            // The folders of the drives have names that begin with "=".
            const size_t is = one.find(L'=', 1);
            if (is != one.npos) all[std::wstring(one.substr(0, is))] = one.substr(is + 1);
        }
        FreeEnvironmentStringsW(block);
    }
    if (c.terminal) {
        all[L"TERM"] = L"xterm-256color";
        all[L"COLORTERM"] = L"truecolor";
        // Those of the terminal the app itself was started from.
        for (auto *name : {L"COLUMNS", L"LINES", L"TERM_PROGRAM", L"TERM_PROGRAM_VERSION", L"WT_SESSION", L"WT_PROFILE_ID"}) all.erase(name);
    }
    for (auto &[name, value] : c.names) {
        const std::wstring n = wide(name), v = wide(value);
        if (n.empty() || n.find(L'=') != n.npos || n.find(L'\0') != n.npos || v.find(L'\0') != v.npos) continue;
        all[n] = v;
    }
    return all;
}
static std::wstring blockOf(const Names &all) {
    std::wstring s;
    for (auto &[name, value] : all) { s += name; s += L'='; s += value; s += L'\0'; }
    s += L'\0';
    return s;
}

// ---- The program

static bool isFile(const std::wstring &path) {
    // A program from the Store is a link without content, and one all the same.
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static std::wstring endingOf(const std::wstring &path) {
    const size_t dot = path.rfind(L'.'), cut = path.find_last_of(L"\\/");
    if (dot == path.npos || (cut != path.npos && dot < cut)) return {};
    std::wstring s = path.substr(dot);
    CharLowerBuffW(s.data(), DWORD(s.size()));
    return s;
}
/// Windows drops dots and blanks at the end of a file's name: "a.bat. " is a batch file too.
static bool isBatch(const std::wstring &path) { const auto e = endingOf(path.substr(0, path.find_last_not_of(L". ") + 1)); return e == L".cmd" || e == L".bat"; }
static bool isProgram(const std::wstring &path) { const auto e = endingOf(path); return e == L".exe" || e == L".com" || e == L".cmd" || e == L".bat"; }
/// With the ending of a program when it was left out; empty when there is none.
static std::wstring programAt(const std::wstring &path, const Names &names) {
    if (isProgram(path) && isFile(path)) return path;
    auto listed = names.find(L"PATHEXT");
    std::wstring_view all = listed != names.end() && !listed->second.empty() ? std::wstring_view(listed->second) : L".COM;.EXE;.BAT;.CMD";
    while (!all.empty()) {
        const auto one = all.substr(0, all.find(L';'));
        all.remove_prefix(std::min(all.size(), one.size() + 1));
        // The others are documents, which only the shell opens.
        const std::wstring file = path + std::wstring(one);
        if (one.size() > 1 && isProgram(file) && isFile(file)) return file;
    }
    return {};
}
static std::wstring found(const std::wstring &name, const Names &names) {
    if (name.find_first_of(L"\\/") != name.npos || name.find(L':') != name.npos) {
        std::wstring path = name;
        std::replace(path.begin(), path.end(), L'/', L'\\');
        if (!sys::isWhole(path)) return {};
        std::wstring got = programAt(path, names);
        // A program may have any name.
        return got.empty() && isFile(path) ? path : got;
    }
    auto listed = names.find(L"PATH");
    std::wstring_view all = listed != names.end() ? std::wstring_view(listed->second) : std::wstring_view();
    while (!all.empty()) {
        std::wstring folder(all.substr(0, all.find(L';')));
        all.remove_prefix(std::min(all.size(), folder.size() + 1));
        folder.erase(std::remove(folder.begin(), folder.end(), L'"'), folder.end());
        // Never the folder the app happens to be in.
        if (!sys::isWhole(folder)) continue;
        if (std::wstring got = programAt(sys::under(folder, name), names); !got.empty()) return got;
    }
    return {};
}
static std::wstring systemFolder() { return sys::filled([](wchar_t *room, DWORD size) { return DWORD(GetSystemDirectoryW(room, size)); }); }
/// Windows keeps no shell for a user: the newest PowerShell there is, as in Windows' own terminal.
static std::wstring shell(const Names &names) {
    if (std::wstring newer = found(L"pwsh", names); !newer.empty()) return newer;
    const std::wstring old = systemFolder() + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
    return isFile(old) ? old : systemFolder() + L"\\cmd.exe";
}

// ---- Its command line

/// In quotes, as the C library and `CommandLineToArgvW` take them apart again.
static void append(std::wstring &line, std::wstring_view arg) {
    if (!line.empty()) line += L' ';
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == arg.npos) { line += arg; return; }
    line += L'"';
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { slashes++; continue; }
        // Before a quote each backslash counts for half of one.
        line.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        line += c;
    }
    line.append(2 * slashes, L'\\');
    line += L'"';
}
/// For a batch file, which only cmd.exe runs, and that reads the line by rules of its own: in quotes nothing but `"` and `%` mean
/// something to it. `%cd:~,%` is nothing at all, and parts a `%` from what would be the name of a variable.
static void appendToBatch(std::wstring &line, std::wstring_view arg) {
    line += L" \"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { slashes++; line += c; continue; }
        if (c == L'"') { line.append(slashes, L'\\'); line += L'"'; }
        else if (c == L'%') line += L"%%cd:~,";
        slashes = 0;
        line += c;
    }
    line.append(slashes, L'\\');
    line += L'"';
}

// ---- Starting

sys::Handle newJob(DWORD &error) {
    sys::Handle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    error = 0;
    if (job && SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits)) return job;
    error = GetLastError();
    return nullptr;
}

/// What a process gets beyond a STARTUPINFO.
class Extras {
public:
    explicit Extras(DWORD count) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, count, 0, &size);
        room.resize(size);
        list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
        if (!InitializeProcThreadAttributeList(list, count, 0, &size)) { error = GetLastError(); list = nullptr; }
    }
    ~Extras() { if (list) DeleteProcThreadAttributeList(list); }
    Extras(const Extras &) = delete;
    Extras &operator=(const Extras &) = delete;
    void add(DWORD_PTR what, void *value, SIZE_T size) { if (!error && !UpdateProcThreadAttribute(list, 0, what, value, size, nullptr, nullptr)) error = GetLastError(); }
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    DWORD error = 0;
private:
    std::vector<char> room;
};

static sys::Failure failed(DWORD error, const std::wstring &what) {
    sys::Failure f = sys::failure(error);
    if (error == ERROR_DIRECTORY || error == ERROR_BAD_PATHNAME) f.outcome = sys::NOTHING;
    f.words = narrow(what) + ": " + f.words;
    return f;
}

std::optional<Started> launch(const Command &c, HANDLE job, HPCON console, const Ends &ends, sys::Failure &why) {
    const Names names = surroundings(c);
    const std::wstring name = wide(c.name);
    std::wstring file = name.empty() ? shell(names) : name.find(L'\0') == name.npos ? found(name, names) : std::wstring(), line, program = file;
    if (file.empty()) { why = failed(ERROR_FILE_NOT_FOUND, name); return {}; }
    if (!c.folder.empty() && !sys::isFolder(c.folder)) { why = failed(ERROR_PATH_NOT_FOUND, c.folder); return {}; }
    const bool batch = isBatch(file);
    if (batch) {
        program = systemFolder() + L"\\cmd.exe";
        line = L"cmd.exe /e:ON /v:OFF /d /c \"\"" + file + L"\"";
    } else append(line, file);
    for (auto &arg : c.args) {
        const std::wstring a = wide(arg);
        // The end of a line ends a command for cmd.exe, in quotes too.
        if (a.find(L'\0') != a.npos || (batch && a.find_first_of(L"\r\n") != a.npos)) { why = {sys::FAILED, narrow(file) + ": an argument that cannot be handed on"}; return {}; }
        if (batch) appendToBatch(line, a); else append(line, a);
    }
    if (batch) line += L'"';
    if (line.size() >= 32767) { why = failed(ERROR_FILENAME_EXCED_RANGE, file); return {}; }

    // Only what it is given, whatever else the app has open that could be handed on.
    HANDLE given[3];
    SIZE_T count = 0;
    for (HANDLE h : {ends.in, ends.out, ends.err}) if (h) given[count++] = h;
    Extras extras(3);
    extras.add(PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof job);
    if (console) extras.add(PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, console, sizeof console);
    if (count) extras.add(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, given, count * sizeof(HANDLE));
    if (extras.error) { why = failed(extras.error, file); return {}; }

    STARTUPINFOEXW s{};
    s.StartupInfo.cb = sizeof s;
    // Said also when all are null: else it would get those of the app, which may lead into a file.
    s.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    s.StartupInfo.hStdInput = ends.in; s.StartupInfo.hStdOutput = ends.out; s.StartupInfo.hStdError = ends.err;
    s.lpAttributeList = extras.list;
    // Whether Ctrl+C is ignored is handed on, and who started the app may have had it so.
    static const BOOL heard = SetConsoleCtrlHandler(nullptr, FALSE);
    (void)heard;
    std::wstring block = blockOf(names);
    PROCESS_INFORMATION p{};
    const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | (console ? 0 : CREATE_NO_WINDOW);
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, count > 0, flags, block.data(), c.folder.empty() ? nullptr : c.folder.c_str(), &s.StartupInfo, &p)) { why = failed(GetLastError(), file); return {}; }
    Started got{sys::Handle(p.hProcess), p.dwProcessId};
    const sys::Handle thread(p.hThread);
    BOOL in = FALSE;
    DWORD error = 0;
    if ((!IsProcessInJob(p.hProcess, job, &in) || !in) && !AssignProcessToJobObject(job, p.hProcess)) error = GetLastError();
    else if (ResumeThread(p.hThread) == DWORD(-1)) error = GetLastError();
    if (!error) return got;
    // One that would outlive the app never runs.
    TerminateProcess(p.hProcess, 1);
    why = failed(error, file);
    return {};
}

// ---- What runs in a job

std::vector<DWORD> inside(HANDLE job) {
    std::vector<DWORD> all;
    for (DWORD room = 64;;) {
        std::vector<ULONG_PTR> bytes((sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + room * sizeof(ULONG_PTR)) / sizeof(ULONG_PTR) + 1);
        auto *list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST *>(bytes.data());
        const BOOL got = QueryInformationJobObject(job, JobObjectBasicProcessIdList, list, DWORD(bytes.size() * sizeof(ULONG_PTR)), nullptr);
        if (!got && GetLastError() != ERROR_MORE_DATA) return all;
        if (list->NumberOfAssignedProcesses > list->NumberOfProcessIdsInList && room < 1 << 16) { room = std::max<DWORD>(room * 2, list->NumberOfAssignedProcesses + 16); continue; }
        for (DWORD i = 0; i < list->NumberOfProcessIdsInList; i++) all.push_back(DWORD(list->ProcessIdList[i]));
        return all;
    }
}
void hold(HANDLE job, bool still) {
    const auto all = inside(job);
    const sys::Handle threads(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
    if (all.empty() || threads.get() == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 t{};
    t.dwSize = sizeof t;
    for (BOOL more = Thread32First(threads.get(), &t); more; more = Thread32Next(threads.get(), &t)) {
        if (std::find(all.begin(), all.end(), t.th32OwnerProcessID) == all.end()) continue;
        const sys::Handle one(OpenThread(THREAD_SUSPEND_RESUME, FALSE, t.th32ThreadID));
        if (!one) continue;
        if (still) SuspendThread(one.get()); else ResumeThread(one.get());
    }
}
void closeWindows(HANDLE job) {
    auto all = inside(job);
    if (all.empty()) return;
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        auto &all = *reinterpret_cast<std::vector<DWORD> *>(p);
        DWORD whose = 0;
        GetWindowThreadProcessId(w, &whose);
        if (std::find(all.begin(), all.end(), whose) != all.end() && IsWindowVisible(w)) PostMessageW(w, WM_CLOSE, 0, 0);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&all));
}

// ---- Pipes

DWORD open(Pipe &p, bool reads, bool given) {
    // Those without a name know no overlapped reading and writing.
    const std::wstring name = L"\\\\.\\pipe\\vein." + std::to_wstring(GetCurrentProcessId()) + L"." + sys::uniqueName();
    const DWORD room = 1 << 16;
    HANDLE h = CreateNamedPipeW(name.c_str(), (reads ? PIPE_ACCESS_INBOUND : PIPE_ACCESS_OUTBOUND) | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, room, room, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    p.ours.reset(h);
    SECURITY_ATTRIBUTES handed{sizeof handed, nullptr, given};
    h = CreateFileW(name.c_str(), reads ? GENERIC_WRITE | FILE_READ_ATTRIBUTES : GENERIC_READ | FILE_WRITE_ATTRIBUTES, 0, &handed, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
    if (h == INVALID_HANDLE_VALUE) { const DWORD e = GetLastError(); p.ours.reset(); return e; }
    p.theirs.reset(h);
    return 0;
}

}
