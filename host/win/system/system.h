// What the files of this folder share: outcomes, more fields, words, the queue of file work, states and mail. common.cpp
// has them, but for what Windows says of the program, of errors and of names, the owner of dialogs and the mail itself, which
// are in common.blood and seen here through thin lines; files.blood has files and their places.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include "../host.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <set>

namespace vein {

namespace sys {

// ---- common.blood, for the C++ of this folder and of others. Any thread, but mail on the main one.

extern "C" {
uint64_t VeinProgram(wchar_t *room, uint64_t size);
int32_t VeinFailure(uint32_t error, std::string *words);
void VeinNameNobodyHas(std::string *name);
HWND VeinDialogOwner();
void VeinMail(const char *name, uint64_t length, const char *body, uint64_t size);
void VeinMailListen(const char *name, uint64_t length, uint32_t slot);
void VeinMailLeave(const char *name, uint64_t length, uint32_t slot);
}

/// The app's .exe, and the folder it lies in.
inline const std::wstring &program() {
    static const auto &path = *new std::wstring([] {
        std::wstring s(MAX_PATH, 0);
        for (;;) {
            const uint64_t n = VeinProgram(s.data(), s.size());
            if (n < s.size()) { s.resize(n); return s; }
            s.resize(n);
        }
    }());
    return path;
}
const std::wstring &programFolder();

// ---- Outcomes

/// How a call went; system/reply.blood reads the same order. The body of a failure is its words.
enum Outcome : int32_t { DONE, NOTHING, CANCELLED, DENIED, UNSUPPORTED, OFFLINE, TIMED_OUT, FAILED };
struct Failure { int32_t outcome = FAILED; std::string words; };
/// What Windows says about an error, and how it counts. An `HRESULT` does too.
inline Failure failure(DWORD error) { Failure f; f.outcome = VeinFailure(error, &f.words); return f; }
inline Failure failureNow() { return failure(GetLastError()); }

/// `reply` from any thread.
void answer(uint32_t request, int32_t status, std::string body = {});
inline void answer(uint32_t request, const Failure &f) { answer(request, f.outcome, f.words); }
/// `DONE` when `error` is `ERROR_SUCCESS`.
inline void answerError(uint32_t request, DWORD error) { answer(request, failure(error)); }

// ---- Fields and words

using Pairs = std::vector<std::pair<std::string, std::string>>;
uint64_t take64(Reader &r);
std::vector<std::string> takeList(Reader &r);
Pairs takePairs(Reader &r);
void put64(Bytes &b, uint64_t n);
Bytes list(const std::vector<std::string> &all);

/// ASCII letters without their case.
std::string lower(std::string_view s);
bool same(std::string_view a, std::string_view b);
std::string joined(const std::vector<std::string> &all, std::string_view between);
/// Random, for a name nothing else has.
inline std::wstring uniqueName() { std::string s; VeinNameNobodyHas(&s); return wide(s); }
/// What Windows' functions that fill a buffer give: `fill` gets room and its size, and says how much there is or is needed.
std::wstring filled(const std::function<DWORD(wchar_t *room, DWORD size)> &fill);

// ---- Threads

struct Closes { void operator()(HANDLE h) const { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); } };
using Handle = std::unique_ptr<void, Closes>;
struct CoFrees { void operator()(void *p) const { CoTaskMemFree(p); } };
using CoString = std::unique_ptr<wchar_t, CoFrees>;
/// COM on a thread of our own, for as long as it lives.
struct Apartment {
    HRESULT got;
    explicit Apartment(DWORD how = COINIT_APARTMENTTHREADED) : got(CoInitializeEx(nullptr, how | COINIT_DISABLE_OLE1DDE)) {}
    ~Apartment() { if (SUCCEEDED(got)) CoUninitialize(); }
    Apartment(const Apartment &) = delete;
};

bool onMain();
/// A timer that ends with what holds it.
class Later {
public:
    Later() = default;
    Later(uint32_t ms, std::function<void()> then) : held(std::make_shared<bool>(true)) {
        after(ms, [weak = std::weak_ptr<bool>(held), then = std::move(then)] { if (auto on = weak.lock(); on && std::exchange(*on, false)) then(); });
    }
    void stop() { held.reset(); }
    bool on() const { return held && *held; }
private:
    std::shared_ptr<bool> held;
};

/// Work off the main thread, one after the other. The app does not end before it is done.
class Queue {
public:
    Queue();
    void run(std::function<void()> work);
    void finish();
private:
    struct Inside;
    std::shared_ptr<Inside> inside;
};
/// File work.
Queue &disk();
/// Runs `work` on a thread of Windows' pool, in no order.
void aside(std::function<void()> work);
/// Runs `work` on a thread with a COM apartment of its own, for what waits for the user or has messages.
void apart(std::function<void()> work);

/// A window nobody sees, which hears what Windows tells every window, and what is sent to this app.
HWND ear();
/// Answers `message` when it reaches the ear. Several may hear one; the last answer counts.
using Heard = std::function<std::optional<LRESULT>(WPARAM, LPARAM)>;
void onMessage(UINT message, Heard heard);
/// A message for the ear that no other file has.
UINT ownMessage();

// ---- States and mail

/// Something that is, and changes: a call to `name` answers what `now` gives, and a source of that name reports it at
/// once and whenever it differs. `now` may have nothing until it knows. `follow` calls what it gets after a change.
using Now = std::function<std::optional<Bytes>()>;
using Follow = std::function<Stop(std::function<void()> changed)>;
void onState(const char *name, Now now, Follow follow);
/// Those who want to hear of a change, for `follow`.
class Followers {
public:
    Stop add(std::function<void()> f);
    void tell() const;
    bool any() const { return !all.empty(); }
private:
    std::map<uint64_t, std::function<void()>> all;
    uint64_t next = 0;
};

/// For a source that shows something while a view describes it: each change of the view stops the source and starts it
/// anew, so what shows goes only when no newer `claim` of that name came. A source returns it.
Stop claim(const char *name, std::function<void()> gone);

/// Events that wait for a view to listen, at most 16: the one that launched the app comes before there is a view.
inline void onMail(const char *name) {
    onSource(name, [name = std::string(name)](uint32_t slot, Reader) -> Stop {
        VeinMailListen(name.data(), name.size(), slot);
        return [name, slot] { VeinMailLeave(name.data(), name.size(), slot); };
    });
}
inline void mail(const char *name, std::string body) { VeinMail(name, strlen(name), body.data(), body.size()); }

// ---- Files. files.blood has them; what only looks at the text is here.

}
struct OutText; // a std::string, as ../blood.h has it
struct OutWide; // a std::wstring
extern "C" {
// A text goes in as UTF-8. Those that answer a number answer what went wrong, or 0.
void VeinFilesOf(const char *path, uint64_t length, OutWide *out);
uint32_t VeinFilesMade(const char *path, uint64_t length);
uint32_t VeinFilesRead(const char *path, uint64_t length, OutText *out);
uint32_t VeinFilesSaved(const char *path, uint64_t length, const uint8_t *bytes, uint64_t size);
uint32_t VeinMoveOver(const char *from, uint64_t fromLength, const char *to, uint64_t toLength);
uint32_t VeinFilesPlaced(const char *from, uint64_t fromLength, const char *to, uint64_t toLength, bool copy);
bool VeinFilesIsFolder(const char *path, uint64_t length);
void VeinFilesRealPath(const char *path, uint64_t length, OutWide *out);
void VeinFilesRealPathOf(HANDLE open, OutWide *out);
}
namespace sys {

/// True for 0; else `GetLastError` says what went wrong.
inline bool told(DWORD error) { if (error) SetLastError(error); return !error; }

/// The file a path of files.blood names; empty when it leads out of its place.
inline std::wstring fileOf(std::string_view path) { std::wstring s; VeinFilesOf(path.data(), path.size(), reinterpret_cast<OutWide *>(&s)); return s; }
/// With `\\?\` before it when it is too long without.
inline std::wstring longPath(const std::wstring &p) {
    if (p.size() < MAX_PATH - 12 || p.rfind(L"\\\\?\\", 0) == 0) return p;
    return p.rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC" + p.substr(1) : L"\\\\?\\" + p;
}
/// A path that names its drive or server.
inline bool isWhole(std::wstring_view p) {
    auto slash = [](wchar_t c) { return c == L'\\' || c == L'/'; };
    return p.size() > 2 && ((p[1] == L':' && slash(p[2])) || (slash(p[0]) && slash(p[1])));
}
/// The folder it lies in, empty when it names none; `C:\` keeps its stroke.
inline std::wstring folderOf(const std::wstring &p) {
    size_t cut = p.find_last_of(L"\\/");
    if (cut == p.npos) return {};
    return p.substr(0, cut == 2 && p[1] == L':' ? 3 : cut);
}
inline std::wstring nameOf(const std::wstring &p) { size_t cut = p.find_last_of(L"\\/"); return cut == p.npos ? p : p.substr(cut + 1); }
/// Something in a folder.
inline std::wstring under(const std::wstring &folder, std::wstring_view name) {
    std::wstring s = folder;
    if (!s.empty() && s.back() != L'\\') s += L'\\';
    return s.append(name);
}
/// `path` is `folder` or lies in it, without regard to case as Windows compares names.
inline bool isInside(const std::wstring &path, const std::wstring &folder) {
    if (folder.empty() || path.size() < folder.size()) return false;
    if (CompareStringOrdinal(path.data(), int(folder.size()), folder.data(), int(folder.size()), TRUE) != CSTR_EQUAL) return false;
    return path.size() == folder.size() || folder.back() == L'\\' || path[folder.size()] == L'\\';
}
/// A folder, and those it lies in.
inline bool makeFolder(const std::wstring &path) {
    if (path.empty()) return false;
    const std::string p = narrow(path);
    return told(VeinFilesMade(p.data(), p.size()));
}
inline std::optional<std::string> readFile(const std::wstring &path) {
    const std::string p = narrow(path);
    std::string all;
    if (!told(VeinFilesRead(p.data(), p.size(), reinterpret_cast<OutText *>(&all)))) return std::nullopt;
    return all;
}
/// Beside its place first, so that there is never half a file.
inline bool writeFile(const std::wstring &path, std::string_view bytes) {
    const std::string p = narrow(path);
    return told(VeinFilesSaved(p.data(), p.size(), reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size()));
}
/// Moves over what is there, and tries again while something else has the file open.
inline bool moveOver(const std::wstring &from, const std::wstring &to) {
    const std::string a = narrow(from), b = narrow(to);
    return told(VeinMoveOver(a.data(), a.size(), b.data(), b.size()));
}
inline bool isFolder(const std::wstring &path) { const std::string p = narrow(path); return VeinFilesIsFolder(p.data(), p.size()); }
/// Where a file or folder really is, with links followed; `path` itself when there is nothing.
inline std::wstring realPath(const std::wstring &path) {
    const std::string p = narrow(path);
    std::wstring s;
    VeinFilesRealPath(p.data(), p.size(), reinterpret_cast<OutWide *>(&s));
    return s;
}
inline std::wstring realPath(HANDLE open) { std::wstring s; VeinFilesRealPathOf(open, reinterpret_cast<OutWide *>(&s)); return s; }
/// Moves or copies a file or a folder, in place of what is there. What went wrong, or 0.
inline DWORD placeFile(const std::wstring &from, const std::wstring &to, bool copy) {
    const std::string a = narrow(from), b = narrow(to);
    return VeinFilesPlaced(a.data(), a.size(), b.data(), b.size(), copy);
}

/// What a file of the app's own keeps by name, beside the settings. Any thread. settings.blood
extern "C" void VeinKeptPairs(const wchar_t *file, uint64_t units, std::string *out);
extern "C" void VeinKeepPairs(const wchar_t *file, uint64_t units, const char *bytes, uint64_t size);
inline Pairs keptPairs(const wchar_t *file) {
    std::string b;
    VeinKeptPairs(file, wcslen(file), &b);
    Reader r{reinterpret_cast<const uint8_t *>(b.data()) + std::min<size_t>(b.size(), 4), reinterpret_cast<const uint8_t *>(b.data()) + b.size()};
    return takePairs(r);
}
inline void keepPairs(const wchar_t *file, Pairs all) {
    Bytes b;
    b.u32(uint32_t(all.size()));
    for (auto &[name, value] : all) { b.str(name); b.str(value); }
    VeinKeepPairs(file, wcslen(file), b.b.data(), b.b.size());
}

/// The window dialogs open over, or NULL.
inline HWND owner() { return VeinDialogOwner(); }

}
}
