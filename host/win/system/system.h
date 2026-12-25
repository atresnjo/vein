// What the C++ that is left takes of system: the program, what an error is, a name nobody has, and files. The Blood of
// common.blood and files.blood has them; these are thin lines over its exports.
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

struct OutText; // a std::string, as ../blood.h has it

extern "C" {
// common.blood. Any thread.
uint64_t VeinProgram(wchar_t *room, uint64_t size);
int32_t VeinFailure(uint32_t error, std::string *words);
void VeinNameNobodyHas(std::string *name);
// files.blood. A text goes in as UTF-8; each answers what went wrong, or 0.
uint32_t VeinFilesMade(const char *path, uint64_t length);
uint32_t VeinFilesRead(const char *path, uint64_t length, OutText *out);
uint32_t VeinFilesSaved(const char *path, uint64_t length, const uint8_t *bytes, uint64_t size);
}

namespace sys {

// ---- The program

/// The app's .exe.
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

// ---- Outcomes

/// How a call went; system/reply.blood reads the same order. The body of a failure is its words.
enum Outcome : int32_t { DONE, NOTHING, CANCELLED, DENIED, UNSUPPORTED, OFFLINE, TIMED_OUT, FAILED };
struct Failure { int32_t outcome = FAILED; std::string words; };
/// What Windows says about an error, and how it counts. An `HRESULT` does too.
inline Failure failure(DWORD error) { Failure f; f.outcome = VeinFailure(error, &f.words); return f; }
inline Failure failureNow() { return failure(GetLastError()); }

/// Random, for a name nothing else has.
inline std::wstring uniqueName() { std::string s; VeinNameNobodyHas(&s); return wide(s); }

struct Closes { void operator()(HANDLE h) const { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); } };
using Handle = std::unique_ptr<void, Closes>;

// ---- Files. What only looks at the text is here: it keeps a name that UTF-8 cannot carry, and is called in loops.

/// True for 0; else `GetLastError` says what went wrong.
inline bool told(DWORD error) { if (error) SetLastError(error); return !error; }

/// With `\\?\` before it when it is too long without.
inline std::wstring longPath(const std::wstring &p) {
    if (p.size() < MAX_PATH - 12 || p.rfind(L"\\\\?\\", 0) == 0) return p;
    return p.rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC" + p.substr(1) : L"\\\\?\\" + p;
}
/// The folder it lies in, empty when it names none; `C:\` keeps its stroke.
inline std::wstring folderOf(const std::wstring &p) {
    size_t cut = p.find_last_of(L"\\/");
    if (cut == p.npos) return {};
    return p.substr(0, cut == 2 && p[1] == L':' ? 3 : cut);
}
/// The folder the program lies in.
inline const std::wstring &programFolder() { static const auto &path = *new std::wstring(folderOf(program())); return path; }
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

}
}
