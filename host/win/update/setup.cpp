// What makes the app an installed one: its entry in the Start menu and among the apps of Windows' settings, and its removal.
// The installer (tools/windows/installer.blood) puts the files in place and starts the program with --vein-install; the settings
// start it with --vein-uninstall. All of it is the user's own, so nobody has to be an administrator.
#include "update.h"
#include "swap.h"
#include "words.h"
#include "../desktop/desktop.h"
#include <commctrl.h>
#include <propkey.h>
#include <propvarutil.h>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "shell32.lib")

namespace vein::update {

static const std::wstring CLASSES = L"Software\\Classes\\", CURRENT = L"Software\\Microsoft\\Windows\\CurrentVersion\\";
static std::wstring entry() { return CURRENT + L"Uninstall\\" + wide(app().id); }
static std::wstring appName() { return wide(app().name); }
static std::wstring version() { return wide(app().version + (app().build.empty() || app().build == app().version ? "" : " (" + app().build + ")")); }
static bool samePath(const std::wstring &a, const std::wstring &b) { return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL; }

// ---- The Start menu

static std::wstring shortcut() {
    PWSTR p = nullptr;
    std::wstring s;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Programs, KF_FLAG_CREATE, nullptr, &p))) s = std::wstring(p) + L"\\" + appName() + L".lnk";
    CoTaskMemFree(p);
    return s;
}
/// With the app's id in it, by which Windows puts its windows, its pinned button and its notices together.
static HRESULT makeShortcut() {
    Com<IShellLinkW> link;
    Com<IPropertyStore> about;
    Com<IPersistFile> file;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (SUCCEEDED(hr)) hr = link->SetPath(sys::program().c_str());
    if (SUCCEEDED(hr)) hr = link->SetWorkingDirectory(sys::programFolder().c_str());
    if (SUCCEEDED(hr)) hr = link.As(&about);
    if (SUCCEEDED(hr)) {
        PROPVARIANT id;
        hr = InitPropVariantFromString(wide(app().id).c_str(), &id);
        if (SUCCEEDED(hr)) hr = about->SetValue(PKEY_AppUserModel_ID, id);
        PropVariantClear(&id);
    }
    if (SUCCEEDED(hr)) hr = about->Commit();
    if (SUCCEEDED(hr)) hr = link.As(&file);
    const std::wstring at = shortcut();
    return FAILED(hr) ? hr : at.empty() ? E_FAIL : file->Save(at.c_str(), TRUE);
}

// ---- Windows' list of apps

static uint64_t sizeOf(const std::wstring &path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!swap::isFolder(path)) return GetFileAttributesExW(sys::longPath(path).c_str(), GetFileExInfoStandard, &a) ? uint64_t(a.nFileSizeHigh) << 32 | a.nFileSizeLow : 0;
    uint64_t all = 0;
    for (auto &name : swap::namesIn(path)) all += sizeOf(path + L"\\" + name);
    return all;
}
static DWORD putNumber(const wchar_t *name, DWORD n) { return DWORD(RegSetKeyValueW(HKEY_CURRENT_USER, entry().c_str(), name, REG_DWORD, &n, sizeof n)); }
static DWORD writeEntry() {
    const std::wstring key = entry(), exe = L"\"" + sys::program() + L"\"";
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t day[16];
    swprintf_s(day, L"%04d%02d%02d", t.wYear, t.wMonth, t.wDay);
    const Signer who = signerOf(sys::program());
    DWORD error = 0;
    auto note = [&](DWORD e) { if (e) error = e; };
    note(desk::regPut(key, L"DisplayName", appName()));
    note(desk::regPut(key, L"DisplayVersion", version()));
    note(desk::regPut(key, L"DisplayIcon", exe + L",0"));
    if (who.trust == TRUSTED) note(desk::regPut(key, L"Publisher", who.firm.empty() ? who.name : who.firm));
    note(desk::regPut(key, L"InstallLocation", sys::programFolder()));
    note(desk::regPut(key, L"InstallDate", day));
    note(desk::regPut(key, L"UninstallString", exe + L" --vein-uninstall"));
    note(desk::regPut(key, L"QuietUninstallString", exe + L" --vein-uninstall --quiet"));
    note(putNumber(L"EstimatedSize", DWORD(sizeOf(sys::programFolder()) / 1024)));
    note(putNumber(L"NoModify", 1));
    note(putNumber(L"NoRepair", 1));
    return error;
}
void refreshSetup() {
    const auto where = desk::regText(entry(), L"InstallLocation");
    if (!where || !samePath(*where, sys::programFolder()) || desk::regText(entry(), L"DisplayVersion") == version()) return;
    if (DWORD e = writeEntry()) log("Windows still shows the version before: %s", sys::failure(e).words.c_str());
}

static int install() {
    const sys::Apartment com;
    desk::regOpens();
    DWORD e = writeEntry();
    const HRESULT hr = makeShortcut();
    if (!e && FAILED(hr)) e = DWORD(hr);
    if (e) log("%s is not installed as it should be: %s", app().name.c_str(), sys::failure(e).words.c_str());
    return e ? 1 : 0;
}

// ---- Removal
//
// A program cannot delete itself while it runs. So a copy in the folder for temporary files does it, and has the command
// prompt take that folder away once it ended.

static std::wstring temporary() { return sys::filled([](wchar_t *room, DWORD size) { return GetTempPathW(size, room); }); }
static bool begin(const std::wstring &exe, const std::wstring &args, const std::wstring &in) {
    std::wstring line = L"\"" + exe + L"\" " + args;
    STARTUPINFOW s{sizeof s};
    PROCESS_INFORMATION p{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, in.c_str(), &s, &p)) return false;
    AllowSetForegroundWindow(p.dwProcessId);
    CloseHandle(p.hThread);
    CloseHandle(p.hProcess);
    return true;
}
static int uninstall(bool quiet) {
    const std::wstring folder = temporary() + L"vein-" + sys::uniqueName().substr(0, 8), copy = folder + L"\\" + sys::nameOf(sys::program());
    if (!sys::makeFolder(folder) || !CopyFileW(sys::program().c_str(), copy.c_str(), TRUE)
        || !begin(copy, L"--vein-remove " + std::to_wstring(GetCurrentProcessId()) + L" \"" + sys::programFolder() + L"\"" + (quiet ? L" --quiet" : L""), temporary())) {
        const std::string why = sys::failureNow().words;
        log("cannot begin to remove the app: %s", why.c_str());
        if (!quiet) MessageBoxW(nullptr, (setup::filled(setup::NOT_REMOVED[speaks()], appName()) + L"\n\n" + wide(why)).c_str(), appName().c_str(), MB_ICONERROR | MB_SETFOREGROUND);
        return 1;
    }
    return 0;
}
/// Asks; `data` is whether what the app saved goes too.
static bool agrees(bool &data) {
    const std::wstring name = appName(), title = setup::filled(setup::REMOVE_IT[speaks()], name);
    const TASKDIALOG_BUTTON remove{IDOK, setup::REMOVE[speaks()]};
    TASKDIALOGCONFIG c{sizeof c};
    c.hInstance = GetModuleHandleW(nullptr);
    c.dwFlags = TDF_USE_HICON_MAIN | TDF_SIZE_TO_CONTENT;
    c.hMainIcon = desk::iconOfApp(GetSystemMetrics(SM_CXICON));
    if (!c.hMainIcon) c.dwFlags &= ~TDF_USE_HICON_MAIN;
    c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    c.pszWindowTitle = name.c_str();
    c.pszMainInstruction = title.c_str();
    c.pButtons = &remove;
    c.cButtons = 1;
    c.nDefaultButton = IDCANCEL;
    c.pszVerificationText = setup::DATA_TOO[speaks()];
    int pressed = 0;
    BOOL checked = FALSE;
    const HRESULT hr = TaskDialogIndirect(&c, &pressed, nullptr, &checked);
    if (c.hMainIcon) DestroyIcon(c.hMainIcon);
    data = checked;
    return SUCCEEDED(hr) && pressed == IDOK;
}
static void dropTree(const std::wstring &key) { RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str()); }
/// What the app and `install` wrote into the registry, where it names the program at `exe`.
static void forgetApp(const std::wstring &exe) {
    auto ours = [&](const std::wstring &key, const wchar_t *name) {
        const auto command = desk::regText(key, name);
        return command && (command->rfind(L"\"" + exe + L"\"", 0) == 0 || *command == exe);
    };
    for (auto &scheme : app().schemes) if (const std::wstring key = CLASSES + wide(scheme); !scheme.empty() && ours(key + L"\\shell\\open\\command", nullptr)) dropTree(key);
    const std::wstring type = wide(app().id) + L".file", run = CURRENT + L"Run", id = wide(app().id);
    if (ours(CLASSES + type + L"\\shell\\open\\command", nullptr)) {
        std::wstring all = desk::regText(CLASSES + type, L"VeinTypes").value_or(L"") + L" ";
        for (size_t at = 0, end; (end = all.find(L' ', at)) != all.npos; at = end + 1) if (end > at) desk::regDrop(CLASSES + L"." + all.substr(at, end - at) + L"\\OpenWithProgids", type.c_str());
        dropTree(CLASSES + type);
    }
    const std::wstring notices = CLASSES + L"AppUserModelId\\" + id;
    if (const auto activator = desk::regText(notices, L"CustomActivator"); activator && activator->size() == 38 && activator->front() == L'{') dropTree(CLASSES + L"CLSID\\" + *activator);
    dropTree(notices);
    if (ours(run, id.c_str())) {
        desk::regDrop(run, id.c_str());
        desk::regDrop(CURRENT + L"Explorer\\StartupApproved\\Run", id.c_str());
    }
    Com<ICustomDestinationList> jumps;
    if (SUCCEEDED(CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&jumps)))) jumps->DeleteList(id.c_str());
    DeleteFileW(shortcut().c_str());
    dropTree(entry());
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}
static int remove(DWORD before, const std::wstring &folder, bool quiet) {
    if (sys::Handle h{OpenProcess(SYNCHRONIZE, FALSE, before)}) WaitForSingleObject(h.get(), 15000);
    const sys::Apartment com;
    const std::wstring exe = folder + L"\\" + sys::nameOf(sys::program());
    int code = 1;
    bool data = false;
    // Only a folder with this app in it.
    const bool right = wide(swap::Opened(exe).setting("id")) == wide(app().id);
    if (right && (quiet || agrees(data))) {
        bool go;
        while (!(go = !swap::inUse(exe)) && !quiet) {
            int pressed = 0;
            TaskDialog(nullptr, nullptr, appName().c_str(), setup::filled(setup::RUNS[speaks()], appName()).c_str(), nullptr, TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON, nullptr, &pressed);
            if (pressed != IDRETRY) break;
        }
        if (go) {
            forgetApp(exe);
            bool all = swap::erase(exe);
            all = swap::erase(folder + L"\\resources") && all;
            swap::tidy(folder);
            // With something in it that is not the app's it stays.
            RemoveDirectoryW(folder.c_str());
            if (data) all = swap::erase(dataFolder()) && all;
            if (!all && !quiet) MessageBoxW(nullptr, setup::filled(setup::NOT_REMOVED[speaks()], appName()).c_str(), appName().c_str(), MB_ICONWARNING | MB_SETFOREGROUND);
            code = all ? 0 : 1;
        }
    }
    const std::wstring mine = sys::nameOf(sys::programFolder());
    if (mine.rfind(L"vein-", 0) == 0) {
        const std::wstring prompt = sys::filled([](wchar_t *room, DWORD size) { return GetSystemDirectoryW(room, size); }) + L"\\cmd.exe";
        begin(prompt, L"/d /c ping -n 4 127.0.0.1 >nul & rd /s /q " + mine, temporary());
    }
    return code;
}

VEIN_LOAD {
    hooks().instead = [] {
        int n = 0;
        wchar_t **all = CommandLineToArgvW(GetCommandLineW(), &n);
        std::vector<std::wstring> args(all ? all + 1 : nullptr, all ? all + n : nullptr);
        LocalFree(all);
        if (args.empty()) return false;
        const bool quiet = args.back() == L"--quiet";
        int code;
        if (args[0] == L"--vein-install") code = install();
        else if (args[0] == L"--vein-uninstall") code = uninstall(quiet);
        else if (args[0] == L"--vein-remove" && args.size() > 2) code = remove(wcstoul(args[1].c_str(), nullptr, 10), args[2], quiet);
        else return false;
        ExitProcess(UINT(code));
    };
}
}
