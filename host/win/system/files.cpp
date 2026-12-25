// Files and their places, for every part of the host, and what system/files.blood does with them.
#include "system.h"
#include <shlwapi.h>
#include <filesystem>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace vein::sys {

bool isWhole(std::wstring_view p) {
    auto slash = [](wchar_t c) { return c == L'\\' || c == L'/'; };
    return p.size() > 2 && ((p[1] == L':' && slash(p[2])) || (slash(p[0]) && slash(p[1])));
}
std::wstring longPath(const std::wstring &p) {
    if (p.size() < MAX_PATH - 12 || p.rfind(L"\\\\?\\", 0) == 0) return p;
    return p.rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC" + p.substr(1) : L"\\\\?\\" + p;
}
std::wstring folderOf(const std::wstring &p) {
    size_t cut = p.find_last_of(L"\\/");
    if (cut == p.npos) return {};
    return p.substr(0, cut == 2 && p[1] == L':' ? 3 : cut); // C:\ keeps its stroke
}
std::wstring nameOf(const std::wstring &p) { size_t cut = p.find_last_of(L"\\/"); return cut == p.npos ? p : p.substr(cut + 1); }

static bool alike(std::wstring_view a, std::wstring_view b) { return CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE) == CSTR_EQUAL; }
bool isInside(const std::wstring &path, const std::wstring &folder) {
    if (folder.empty() || path.size() < folder.size() || !alike({path.data(), folder.size()}, folder)) return false;
    return path.size() == folder.size() || folder.back() == L'\\' || path[folder.size()] == L'\\';
}
std::wstring under(const std::wstring &folder, std::wstring_view name) {
    std::wstring s = folder;
    if (!s.empty() && s.back() != L'\\') s += L'\\';
    return s.append(name);
}
bool isFolder(const std::wstring &path) {
    DWORD a = GetFileAttributesW(longPath(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_DIRECTORY;
}
std::wstring realPath(HANDLE open) {
    std::wstring s = filled([&](wchar_t *room, DWORD size) { return GetFinalPathNameByHandleW(open, room, size, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS); });
    if (s.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + s.substr(8);
    return s.rfind(L"\\\\?\\", 0) == 0 ? s.substr(4) : s;
}
std::wstring realPath(const std::wstring &path) {
    Handle h(CreateFileW(longPath(path).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    std::wstring real = h.get() == INVALID_HANDLE_VALUE ? std::wstring() : realPath(h.get());
    return real.empty() ? path : real;
}

/// The whole path without `.` and `..`; empty when it is none.
static std::wstring plain(const std::wstring &p) {
    std::wstring s = filled([&](wchar_t *room, DWORD size) { return GetFullPathNameW(p.c_str(), size, room, nullptr); });
    while (s.size() > 3 && s.back() == L'\\') s.pop_back();
    return s;
}
static std::wstring documents() {
    PWSTR p = nullptr;
    std::wstring s;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_CREATE, nullptr, &p))) s = p;
    CoTaskMemFree(p);
    return s;
}
std::wstring fileOf(std::string_view path) {
    std::wstring p = wide(path);
    if (isWhole(p)) return plain(p);
    std::wstring place = dataFolder();
    if (size_t colon = p.find(L':'); colon != p.npos) {
        std::wstring name = p.substr(0, colon);
        if (name == L"cache") place = cacheFolder();
        else if (name == L"temp") place = filled([](wchar_t *room, DWORD size) { return GetTempPathW(size, room); });
        else if (name == L"documents") place = documents();
        else if (name == L"app") place = resourceFolder();
        else return {};
        p.erase(0, colon + 1);
    }
    place = plain(place);
    std::wstring whole = plain(place + L"\\" + p);
    if (whole == place) return whole;
    return isInside(whole, place) ? whole : std::wstring();
}

bool makeFolder(const std::wstring &path) {
    if (path.empty()) return false;
    // First, since making the root of a drive is denied rather than answered with that it is there.
    if (isFolder(path) || CreateDirectoryW(longPath(path).c_str(), nullptr)) return true;
    if (DWORD e = GetLastError(); e == ERROR_ALREADY_EXISTS) { if (isFolder(path)) return true; SetLastError(e); return false; }
    else if (e != ERROR_PATH_NOT_FOUND) return false;
    std::wstring up = folderOf(path);
    return up.size() < path.size() && makeFolder(up) && CreateDirectoryW(longPath(path).c_str(), nullptr);
}
std::optional<std::string> readFile(const std::wstring &path) {
    Handle f(CreateFileW(longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    LARGE_INTEGER size;
    if (f.get() == INVALID_HANDLE_VALUE || !GetFileSizeEx(f.get(), &size)) return std::nullopt;
    std::string all;
    all.reserve(size_t(size.QuadPart));
    for (;;) {
        // A pipe or a growing file says less, or more, than its size.
        const size_t had = all.size();
        const DWORD room = DWORD(std::clamp<int64_t>(size.QuadPart - int64_t(had), 1 << 16, 1 << 26));
        all.resize(had + room);
        DWORD n = 0;
        if (!ReadFile(f.get(), all.data() + had, room, &n, nullptr)) return std::nullopt;
        all.resize(had + n);
        if (!n) return all;
    }
}
bool moveOver(const std::wstring &from, const std::wstring &to) {
    for (int wait = 10;; wait *= 2) {
        if (MoveFileExW(longPath(from).c_str(), longPath(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        // A virus scanner or the search index has it open for a moment.
        DWORD e = GetLastError();
        if ((e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED && e != ERROR_LOCK_VIOLATION) || wait > 320) return false;
        Sleep(DWORD(wait));
    }
}
static bool writeAll(HANDLE f, std::string_view bytes) {
    while (!bytes.empty()) {
        DWORD n = 0;
        if (!WriteFile(f, bytes.data(), DWORD(std::min<size_t>(bytes.size(), 1 << 26)), &n, nullptr)) return false;
        bytes.remove_prefix(n);
    }
    return true;
}
bool writeFile(const std::wstring &named, std::string_view bytes) {
    // What a link names is replaced, not the link.
    const DWORD what = GetFileAttributesW(longPath(named).c_str());
    const std::wstring path = what != INVALID_FILE_ATTRIBUTES && what & FILE_ATTRIBUTE_REPARSE_POINT ? realPath(named) : named;
    std::wstring beside = path + L"." + uniqueName().substr(0, 8) + L".new";
    DWORD error = 0;
    {
        Handle f(CreateFileW(longPath(beside).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (f.get() == INVALID_HANDLE_VALUE) return false;
        if (!writeAll(f.get(), bytes) || !FlushFileBuffers(f.get())) error = GetLastError();
    }
    if (!error && moveOver(beside, path)) return true;
    if (!error) error = GetLastError();
    DeleteFileW(longPath(beside).c_str());
    SetLastError(error);
    return false;
}

// ---- What is there, and copying, moving and deleting it. Each answers what went wrong, or 0.

namespace { struct Found { DWORD attributes = 0; bool folder = false, link = false; uint64_t size = 0, changed = 0; }; }
static bool isLink(DWORD attributes, DWORD tag) { return attributes & FILE_ATTRIBUTE_REPARSE_POINT && (tag == IO_REPARSE_TAG_SYMLINK || tag == IO_REPARSE_TAG_MOUNT_POINT); }
static uint64_t sinceUnix(FILETIME f) {
    const uint64_t n = uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime;
    return n > 116444736000000000ull ? (n - 116444736000000000ull) / 10000 : 0;
}
template <class Data> static Found foundIn(const Data &d, DWORD tag) {
    const bool folder = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
    return {d.dwFileAttributes, folder, isLink(d.dwFileAttributes, tag), folder ? 0 : uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow, sinceUnix(d.ftLastWriteTime)};
}
static DWORD lookAt(const std::wstring &path, Found &f) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(longPath(path).c_str(), GetFileExInfoStandard, &d)) return GetLastError();
    DWORD tag = 0;
    if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        WIN32_FIND_DATAW one;
        if (HANDLE h = FindFirstFileW(longPath(path).c_str(), &one); h != INVALID_HANDLE_VALUE) { tag = one.dwReserved0; FindClose(h); }
    }
    f = foundIn(d, tag);
    return 0;
}
static DWORD eachIn(const std::wstring &folder, const std::function<DWORD(const WIN32_FIND_DATAW &)> &one) {
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW(longPath(under(folder, L"*")).c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    // An empty drive has not even the two dots.
    if (h == INVALID_HANDLE_VALUE) { DWORD e = GetLastError(); return e == ERROR_FILE_NOT_FOUND ? 0 : e; }
    DWORD e = 0;
    do {
        const wchar_t *n = d.cFileName;
        if (n[0] == L'.' && (!n[1] || (n[1] == L'.' && !n[2]))) continue;
        if ((e = one(d))) break;
    } while (FindNextFileW(h, &d));
    if (!e && GetLastError() != ERROR_NO_MORE_FILES) e = GetLastError();
    FindClose(h);
    return e;
}

/// Lets a file that may not be written go or be replaced.
static void loosen(const std::wstring &path, DWORD attributes) {
    if (!(attributes & FILE_ATTRIBUTE_READONLY)) return;
    attributes &= ~DWORD(FILE_ATTRIBUTE_READONLY);
    SetFileAttributesW(longPath(path).c_str(), attributes ? attributes : FILE_ATTRIBUTE_NORMAL);
}
/// Of a link only the link.
static DWORD removeAll(const std::wstring &path, const Found &what) {
    if (what.folder && !what.link)
        if (DWORD e = eachIn(path, [&](const WIN32_FIND_DATAW &d) { return removeAll(under(path, d.cFileName), foundIn(d, d.dwReserved0)); })) return e;
    loosen(path, what.attributes);
    const std::wstring p = longPath(path);
    for (int wait = 10;; wait *= 2) {
        if (what.folder ? RemoveDirectoryW(p.c_str()) : DeleteFileW(p.c_str())) return 0;
        // What was in it goes when the last that has it open lets go.
        DWORD e = GetLastError();
        if ((e != ERROR_SHARING_VIOLATION && e != ERROR_DIR_NOT_EMPTY) || wait > 320) return e;
        Sleep(DWORD(wait));
    }
}
static DWORD removeAt(const std::wstring &path) {
    Found what;
    DWORD e = lookAt(path, what);
    return e ? e : removeAll(path, what);
}
static DWORD copyAll(const std::wstring &from, const std::wstring &to, const Found &what) {
    const std::wstring a = longPath(from), b = longPath(to);
    if (what.link && what.folder) {
        std::error_code e;
        auto target = std::filesystem::read_symlink(a, e);
        if (!e) std::filesystem::create_directory_symlink(target, b, e);
        return DWORD(e.value());
    }
    if (!what.folder) return CopyFileExW(a.c_str(), b.c_str(), nullptr, nullptr, nullptr, COPY_FILE_FAIL_IF_EXISTS | COPY_FILE_COPY_SYMLINK) ? 0 : GetLastError();
    if (!CreateDirectoryExW(a.c_str(), b.c_str(), nullptr) && !CreateDirectoryW(b.c_str(), nullptr)) return GetLastError();
    return eachIn(from, [&](const WIN32_FIND_DATAW &d) { return copyAll(under(from, d.cFileName), under(to, d.cFileName), foundIn(d, d.dwReserved0)); });
}
DWORD placeFile(const std::wstring &from, const std::wstring &to, bool copy) {
    Found a, b;
    if (DWORD e = lookAt(from, a)) return e;
    if (alike(from, to)) return copy || from == to || MoveFileExW(longPath(from).c_str(), longPath(to).c_str(), 0) ? 0 : GetLastError(); // the case of its letters
    if (a.folder && !a.link && isInside(to, from)) return ERROR_INVALID_PARAMETER;
    if (!makeFolder(folderOf(to))) return GetLastError();
    const bool there = !lookAt(to, b), folders = there && (a.folder || b.folder);
    if (there && !folders) loosen(to, b.attributes);
    if (!copy && !folders) {
        if (moveOver(from, to)) return 0;
        if (DWORD e = GetLastError(); e != ERROR_NOT_SAME_DEVICE) return e;
    }
    // Beside its place first, so that a copy that fails leaves what was there.
    const std::wstring beside = under(folderOf(to), uniqueName());
    const bool moved = !copy && MoveFileExW(longPath(from).c_str(), longPath(beside).c_str(), 0);
    DWORD e = moved ? 0 : copyAll(from, beside, a);
    if (!e && folders) e = removeAll(to, b);
    if (!e && !moveOver(beside, to)) e = GetLastError();
    if (e) {
        if (moved) MoveFileExW(longPath(beside).c_str(), longPath(from).c_str(), 0); else removeAt(beside);
        return e;
    }
    return copy || moved ? 0 : removeAll(from, a);
}

// ---- The services

/// What a service does on the disk's queue: what went wrong, or 0, and the answer's bytes.
using Work = std::function<DWORD(const std::wstring &at, std::string &body)>;
static void begin(uint32_t request, std::string_view path, Work work) {
    std::wstring at = fileOf(path);
    if (at.empty()) { reply(request, DENIED, "outside the app's folders: " + std::string(path)); return; }
    disk().run([request, at = std::move(at), named = std::string(path), work = std::move(work)] {
        std::string body;
        DWORD e;
        try { e = work(at, body); } catch (const std::exception &) { e = ERROR_NOT_ENOUGH_MEMORY; }
        if (!e) answer(request, DONE, std::move(body));
        else if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) answer(request, NOTHING, "no such file: " + named);
        else answer(request, failure(e));
    });
}
static void put(Bytes &b, const Found &f, const std::wstring &name) {
    b.u32(f.link ? 2 : f.folder ? 1 : 0);
    put64(b, f.size);
    put64(b, f.changed);
    b.str(narrow(name));
}
static DWORD append(const std::wstring &path, std::string_view bytes) {
    for (int wait = 10;; wait *= 2) {
        Handle f(CreateFileW(longPath(path).c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (f.get() != INVALID_HANDLE_VALUE) return writeAll(f.get(), bytes) ? 0 : GetLastError();
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) return writeFile(path, bytes) ? 0 : GetLastError();
        if (e != ERROR_SHARING_VIOLATION || wait > 320) return e;
        Sleep(DWORD(wait));
    }
}

VEIN_LOAD {
    onCall("file.read", [](uint32_t request, Reader r) {
        begin(request, r.str(), [](const std::wstring &at, std::string &body) -> DWORD {
            auto all = readFile(at);
            if (!all) return GetLastError();
            body = std::move(*all);
            return 0;
        });
    });
    onCall("file.write", [](uint32_t request, Reader r) {
        auto path = r.str();
        const bool more = r.flag();
        begin(request, path, [more, bytes = std::string(r.data())](const std::wstring &at, std::string &body) -> DWORD {
            if (!makeFolder(folderOf(at))) return GetLastError();
            if (DWORD e = more ? append(at, bytes) : writeFile(at, bytes) ? 0 : GetLastError()) return e;
            body = narrow(at);
            return 0;
        });
    });
    onCall("file.delete", [](uint32_t request, Reader r) { begin(request, r.str(), [](const std::wstring &at, std::string &) { return removeAt(at); }); });
    onCall("file.folder", [](uint32_t request, Reader r) { begin(request, r.str(), [](const std::wstring &at, std::string &) -> DWORD { return makeFolder(at) ? 0 : GetLastError(); }); });
    onCall("file.move", [](uint32_t request, Reader r) {
        auto path = r.str(), name = r.str();
        const bool copy = r.flag();
        std::wstring to = fileOf(name);
        if (to.empty()) { reply(request, DENIED, "outside the app's folders: " + std::string(name)); return; }
        begin(request, path, [to, copy](const std::wstring &at, std::string &) { return placeFile(at, to, copy); });
    });
    onCall("file.list", [](uint32_t request, Reader r) {
        auto path = r.str();
        const bool within = r.flag();
        begin(request, path, [within](const std::wstring &at, std::string &body) -> DWORD {
            Bytes b;
            std::vector<std::pair<std::wstring, Found>> all;
            if (within) {
                if (DWORD e = eachIn(at, [&](const WIN32_FIND_DATAW &d) -> DWORD { all.emplace_back(d.cFileName, foundIn(d, d.dwReserved0)); return 0; })) return e;
                // As Explorer sorts: 2 before 10.
                std::sort(all.begin(), all.end(), [](auto &a, auto &b) { return StrCmpLogicalW(a.first.c_str(), b.first.c_str()) < 0; });
            } else {
                Found one;
                if (DWORD e = lookAt(at, one)) return e;
                std::wstring name = nameOf(at);
                all.emplace_back(name.empty() ? at : name, one);
            }
            for (auto &[name, f] : all) put(b, f, name);
            body = std::move(b.b);
            return 0;
        });
    });
}
}
