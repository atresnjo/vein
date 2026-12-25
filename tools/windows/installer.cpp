// The installer of `vein package --windows`: a small program with the app in it, as the resource `APP` (a .zip). It puts the
// app into the user's own folder for programs, has it make its entries in Windows, and starts it. With --quiet it asks and
// shows nothing. Its exit code is 0 when the app is installed.
#include "update/swap.h"
#include "update/words.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

using namespace vein;

static std::wstring utf16(std::string_view s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
static struct {
    std::wstring name, id, folder;
    unsigned tongue = 0;
    bool quiet = false, stopped = false;
    std::wstring wrong; // why it is not installed
} job;

/// The first of the user's languages that the app shows and this has words in, as `speaks` counts them.
static unsigned tongue() {
    static const struct { const wchar_t *name; unsigned n; } ALL[] = {{L"en", 0}, {L"ja", 1}, {L"ko", 4}, {L"de", 5}, {L"fr", 6}, {L"es", 7}, {L"pt", 8}, {L"ru", 9}, {L"it", 10}};
    const std::wstring shown = L" " + utf16(swap::setting(nullptr, "languages")) + L" ";
    ULONG count = 0, size = 0;
    GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size);
    std::wstring names(size, 0);
    if (!size || !GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &size)) return 0;
    for (const wchar_t *s = names.c_str(); *s; s += wcslen(s) + 1) {
        const std::wstring tag = s, base = tag.substr(0, tag.find(L'-'));
        if (shown.size() > 2 && shown.find(L" " + base + L" ") == shown.npos && shown.find(L" " + base + L"-") == shown.npos) continue;
        if (base == L"zh") return tag.find(L"Hant") != tag.npos || tag.find(L"TW") != tag.npos || tag.find(L"HK") != tag.npos || tag.find(L"MO") != tag.npos ? 3 : 2;
        for (auto &one : ALL) if (base == one.name) return one.n;
    }
    return 0;
}
static std::wstring say(const setup::Said &what, const std::wstring &with) { return setup::filled(what[job.tongue], with); }
static std::wstring reason(DWORD e) {
    wchar_t *s = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0, reinterpret_cast<wchar_t *>(&s), 0, nullptr);
    std::wstring words = n ? std::wstring(s, n) : L"0x" + std::to_wstring(e);
    LocalFree(s);
    return words;
}

/// Where it is installed already, or a folder with its name that no other app has.
static std::wstring place() {
    wchar_t was[1024];
    DWORD size = sizeof was;
    if (!RegGetValueW(HKEY_CURRENT_USER, (L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + job.id).c_str(), L"InstallLocation", RRF_RT_REG_SZ, nullptr, was, &size) && swap::isFolder(was)) return was;
    PWSTR p = nullptr;
    std::wstring all;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_UserProgramFiles, KF_FLAG_CREATE, nullptr, &p))) all = p;
    CoTaskMemFree(p);
    if (all.empty()) return {};
    const std::wstring at = all + L"\\" + job.name;
    const bool taken = swap::there(at) && !swap::namesIn(at).empty() && utf16(swap::Opened(at + L"\\" + job.name + L".exe").setting("id")) != job.id;
    return taken ? at + L" (" + job.id + L")" : at;
}
static DWORD writeApp(const std::wstring &to) {
    HRSRC r = FindResourceW(nullptr, L"APP", RT_RCDATA);
    if (!r) return GetLastError();
    const char *at = static_cast<const char *>(LockResource(LoadResource(nullptr, r)));
    DWORD left = SizeofResource(nullptr, r), n = 0;
    HANDLE f = CreateFileW(swap::deep(to).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD e = 0;
    for (; left && !e; at += n, left -= n) if (!WriteFile(f, at, left < 1 << 20 ? left : 1 << 20, &n, nullptr)) e = GetLastError();
    CloseHandle(f);
    return e;
}
static DWORD start(const std::wstring &args, bool wait) {
    const std::wstring exe = job.folder + L"\\" + job.name + L".exe";
    std::wstring line = L"\"" + exe + L"\"" + args;
    STARTUPINFOW s{sizeof s};
    PROCESS_INFORMATION p{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, job.folder.c_str(), &s, &p)) return GetLastError();
    AllowSetForegroundWindow(p.dwProcessId);
    DWORD code = 0;
    if (wait) { WaitForSingleObject(p.hProcess, INFINITE); GetExitCodeProcess(p.hProcess, &code); }
    CloseHandle(p.hThread);
    CloseHandle(p.hProcess);
    return code ? DWORD(ERROR_INSTALL_FAILURE) : 0;
}
static void install() {
    auto fails = [](DWORD e) { job.wrong = reason(e); };
    if (!swap::make(job.folder)) return fails(GetLastError());
    swap::tidy(job.folder);
    const std::wstring shop = swap::workshop(job.folder), exe = job.folder + L"\\" + job.name + L".exe";
    if (shop.empty()) return fails(GetLastError());
    DWORD e = writeApp(shop + L"\\a");
    if (!e && !swap::unpack(shop)) e = ERROR_INSTALL_PACKAGE_INVALID;
    while (!e && swap::inUse(exe)) {
        int pressed = 0;
        if (!job.quiet) TaskDialog(nullptr, nullptr, job.name.c_str(), say(setup::RUNS, job.name).c_str(), nullptr, TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON, nullptr, &pressed);
        if (pressed == IDRETRY) continue;
        e = ERROR_CANCELLED;
        job.stopped = !job.quiet;
    }
    if (!e) e = swap::replace(job.folder, shop + L"\\new\\" + job.name, shop + L"\\old");
    swap::erase(shop);
    if (e) RemoveDirectoryW(job.folder.c_str()); // when it is empty
    if (!e) e = start(L" --vein-install", true);
    if (e) fails(e);
}

static PCWSTR icon() { return FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(14)) ? MAKEINTRESOURCEW(1) : nullptr; } // 14: a group of icons
/// One dialog: it asks, shows that it works, and closes.
static HRESULT CALLBACK heard(HWND h, UINT what, WPARAM w, LPARAM, LONG_PTR) {
    if (what == TDN_NAVIGATED) {
        SendMessageW(h, TDM_SET_PROGRESS_BAR_MARQUEE, TRUE, 0);
        SendMessageW(h, TDM_ENABLE_BUTTON, IDCANCEL, FALSE);
        CloseHandle(CreateThread(nullptr, 0, [](void *h) -> DWORD {
            install();
            SendMessageW(static_cast<HWND>(h), TDM_ENABLE_BUTTON, IDCANCEL, TRUE);
            PostMessageW(static_cast<HWND>(h), TDM_CLICK_BUTTON, IDCANCEL, 0);
            return 0;
        }, h, 0, nullptr));
    }
    if (what != TDN_BUTTON_CLICKED || w != IDOK) return S_OK;
    static const std::wstring words = say(setup::INSTALLING, job.name);
    static TASKDIALOGCONFIG next{sizeof next};
    next.hInstance = GetModuleHandleW(nullptr);
    next.dwFlags = TDF_SHOW_MARQUEE_PROGRESS_BAR;
    next.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    next.pszWindowTitle = job.name.c_str();
    next.pszMainIcon = icon();
    next.pszMainInstruction = words.c_str();
    next.pfCallback = heard;
    job.stopped = false;
    SendMessageW(h, TDM_NAVIGATE_PAGE, 0, reinterpret_cast<LPARAM>(&next));
    return S_FALSE;
}

int WINAPI wWinMain(HINSTANCE me, HINSTANCE, PWSTR line, int) {
    // Nothing of the folder it lies in, which is that for downloads, is loaded.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    job.name = utf16(swap::setting(nullptr, "name"));
    job.id = utf16(swap::setting(nullptr, "id"));
    job.tongue = tongue();
    job.quiet = std::wstring(line).find(L"--quiet") != std::wstring::npos;
    job.folder = place();
    if (job.quiet) { install(); return job.wrong.empty() ? 0 : 1; }

    const std::wstring title = say(setup::INSTALL_IT, job.name), more = say(setup::FOR_YOU, job.folder);
    const TASKDIALOG_BUTTON button{IDOK, setup::INSTALL[job.tongue]};
    TASKDIALOGCONFIG c{sizeof c};
    c.hInstance = me;
    c.dwFlags = TDF_SIZE_TO_CONTENT;
    c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    c.pszWindowTitle = job.name.c_str();
    c.pszMainIcon = icon();
    c.pszMainInstruction = title.c_str();
    c.pszContent = more.c_str();
    c.pButtons = &button;
    c.cButtons = 1;
    c.nDefaultButton = IDOK;
    c.pfCallback = heard;
    job.stopped = true; // until the button is pressed
    if (FAILED(TaskDialogIndirect(&c, nullptr, nullptr, nullptr))) return 1;
    if (job.stopped) return 1;
    if (!job.wrong.empty()) {
        MessageBoxW(nullptr, (say(setup::NOT_INSTALLED, job.name) + L"\n\n" + job.wrong).c_str(), job.name.c_str(), MB_ICONERROR | MB_SETFOREGROUND);
        return 1;
    }
    start({}, false);
    return 0;
}
