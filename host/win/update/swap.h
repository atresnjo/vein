// Adapted from other work and changed; see THIRD_PARTY.md.
// Putting a new version of an app in the place of the old one. swap_win.blood is the same in Blood, for the installer; this goes
// when update.cpp and setup.cpp are Blood too.
//
// Windows moves no folder with a program in it that runs, but it moves the program. So the entries of the app's folder are
// exchanged one by one, and all of it is undone when one cannot be.
#pragma once
#include <windows.h>
#include <string>
#include <utility>
#include <vector>

namespace vein::swap {

/// What this leaves in the app's folder for a while begins so; the number of the process that made it follows.
inline const wchar_t *const MARK = L".vein-update-";

inline std::wstring deep(const std::wstring &p) { return p.size() < MAX_PATH - 12 || p.rfind(L"\\\\", 0) == 0 ? p : L"\\\\?\\" + p; }
inline DWORD kindOf(const std::wstring &path) { return GetFileAttributesW(deep(path).c_str()); }
inline bool there(const std::wstring &path) { return kindOf(path) != INVALID_FILE_ATTRIBUTES; }
/// A folder, and not a link to one.
inline bool isFolder(const std::wstring &path) { const DWORD k = kindOf(path); return k != INVALID_FILE_ATTRIBUTES && (k & FILE_ATTRIBUTE_DIRECTORY) && !(k & FILE_ATTRIBUTE_REPARSE_POINT); }
inline std::vector<std::wstring> namesIn(const std::wstring &folder) {
    std::vector<std::wstring> all;
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(deep(folder + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return all;
    do if (wcscmp(f.cFileName, L".") && wcscmp(f.cFileName, L"..")) all.push_back(f.cFileName); while (FindNextFileW(h, &f));
    FindClose(h);
    return all;
}
/// Deletes a file, or a folder with all in it. Links go, what they lead to stays. False when something is in use, which stays.
inline bool erase(const std::wstring &path) {
    const DWORD kind = kindOf(path);
    if (kind == INVALID_FILE_ATTRIBUTES) return true;
    if (kind & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(deep(path).c_str(), kind & ~DWORD(FILE_ATTRIBUTE_READONLY));
    if (!(kind & FILE_ATTRIBUTE_DIRECTORY)) return DeleteFileW(deep(path).c_str());
    bool all = true;
    if (!(kind & FILE_ATTRIBUTE_REPARSE_POINT)) for (auto &name : namesIn(path)) all = erase(path + L"\\" + name) && all;
    return RemoveDirectoryW(deep(path).c_str()) && all;
}
/// Makes a folder and those around it.
inline bool make(const std::wstring &folder) {
    if (isFolder(folder) || CreateDirectoryW(deep(folder).c_str(), nullptr)) return true;
    const size_t cut = folder.rfind(L'\\');
    if (GetLastError() != ERROR_PATH_NOT_FOUND || cut == folder.npos || cut < 3 || !make(folder.substr(0, cut))) return false;
    return CreateDirectoryW(deep(folder).c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}
/// A new hidden folder in the app's own, on whose disk things can be moved. Empty when it cannot be made.
inline std::wstring workshop(const std::wstring &app) {
    for (int n = 0; n < 100; n++) {
        const std::wstring at = app + L"\\" + MARK + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(n);
        if (CreateDirectoryW(deep(at).c_str(), nullptr)) { SetFileAttributesW(deep(at).c_str(), FILE_ATTRIBUTE_HIDDEN); return at; }
        if (GetLastError() != ERROR_ALREADY_EXISTS) return {};
    }
    return {};
}
/// Takes away the workshops of processes that are gone.
inline void tidy(const std::wstring &app) {
    for (auto &name : namesIn(app)) if (name.rfind(MARK, 0) == 0) {
        const DWORD pid = wcstoul(name.c_str() + wcslen(MARK), nullptr, 10);
        if (pid == GetCurrentProcessId()) continue;
        if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid)) {
            const bool runs = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
            CloseHandle(h);
            if (runs) continue;
        }
        erase(app + L"\\" + name);
    }
}

/// Unpacks `shop`\a, a .zip or .tar.gz, into the new folder `shop`\new with Windows' own tar, which lets nothing out of there.
/// It gets names relative to where it runs: it does not understand every letter a path may have.
inline bool unpack(const std::wstring &shop) {
    const std::wstring into = shop + L"\\new";
    if (!make(into)) return false;
    wchar_t system[MAX_PATH];
    if (!GetSystemDirectoryW(system, MAX_PATH)) return false;
    const std::wstring tar = std::wstring(system) + L"\\tar.exe";
    std::wstring line = L"\"" + tar + L"\" -xf ..\\a";
    STARTUPINFOW s{sizeof s};
    PROCESS_INFORMATION p{};
    if (!CreateProcessW(tar.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, into.c_str(), &s, &p)) return false;
    CloseHandle(p.hThread);
    WaitForSingleObject(p.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(p.hProcess, &code);
    CloseHandle(p.hProcess);
    return code == 0;
}

using Moves = std::vector<std::pair<std::wstring, std::wstring>>;
inline DWORD move(const std::wstring &from, const std::wstring &to, Moves &done) {
    if (!MoveFileExW(deep(from).c_str(), deep(to).c_str(), 0)) return GetLastError();
    done.emplace_back(from, to);
    return 0;
}
inline DWORD exchange(const std::wstring &app, const std::wstring &fresh, const std::wstring &old, bool top, Moves &done) {
    if (!make(old)) return GetLastError();
    const auto coming = namesIn(fresh);
    for (auto &name : coming) {
        const std::wstring at = app + L"\\" + name, from = fresh + L"\\" + name, to = old + L"\\" + name;
        DWORD e = 0;
        if (isFolder(at) && isFolder(from)) e = exchange(at, from, to, false, done);
        else {
            if (there(at)) e = move(at, to, done);
            if (!e) e = move(from, at, done);
        }
        if (e) return e;
    }
    // Beside the app there may lie what is not its own. In its folders all is.
    if (!top) for (auto &name : namesIn(app)) {
        bool stays = false;
        for (auto &one : coming) stays = stays || CompareStringOrdinal(one.c_str(), -1, name.c_str(), -1, TRUE) == CSTR_EQUAL;
        if (stays) continue;
        if (DWORD e = move(app + L"\\" + name, old + L"\\" + name, done)) return e;
    }
    return 0;
}
/// Puts what is in `fresh` into the folder `app`, and what was there into `old`, all on one disk. What went wrong, or 0; then
/// all is as it was.
inline DWORD replace(const std::wstring &app, const std::wstring &fresh, const std::wstring &old) {
    Moves done;
    const DWORD e = exchange(app, fresh, old, true, done);
    if (e) for (size_t i = done.size(); i-- > 0;) MoveFileExW(deep(done[i].second).c_str(), deep(done[i].first).c_str(), 0);
    return e;
}
/// Whether the program at `exe` runs, or something else holds it.
inline bool inUse(const std::wstring &exe) {
    HANDLE h = CreateFileW(deep(exe).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { const DWORD e = GetLastError(); return e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND; }
    CloseHandle(h);
    return false;
}

/// A line of the resource `VEIN` in a program, which has its name, id and version (tools/windows/vein.sh). Null is this one.
inline std::string setting(HMODULE of, std::string_view key) {
    HRSRC r = FindResourceW(of, L"VEIN", RT_RCDATA);
    if (!r) return {};
    std::string_view all(static_cast<const char *>(LockResource(LoadResource(of, r))), SizeofResource(of, r));
    while (!all.empty()) {
        std::string_view line = all.substr(0, all.find('\n'));
        all.remove_prefix(line.size() < all.size() ? line.size() + 1 : all.size());
        while (!line.empty() && (line.back() == '\r' || line.back() == 0)) line.remove_suffix(1);
        if (line.size() > key.size() && line[key.size()] == '=' && line.substr(0, key.size()) == key) return std::string(line.substr(key.size() + 1));
    }
    return {};
}
/// A program on the disk, opened to look at its resources; nothing of it runs.
struct Opened {
    HMODULE lib;
    explicit Opened(const std::wstring &path) : lib(LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) {}
    ~Opened() { if (lib) FreeLibrary(lib); }
    Opened(const Opened &) = delete;
    std::string setting(std::string_view key) const { return lib ? swap::setting(lib, key) : std::string(); }
};

}
