// Adapted from other work and changed; see THIRD_PARTY.md.
// What Windows keeps in the registry of an app: which links and files it opens, and whether it starts at login.
#include "desktop.h"
#include "../system/dialogs.h"
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")

namespace vein::desk {

// ---- Values

std::string regBytes(const std::wstring &key, const wchar_t *name) {
    std::string bytes;
    for (DWORD size = 0, tries = 0; tries < 4; tries++) {
        const LSTATUS e = RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_BINARY, nullptr, bytes.empty() ? nullptr : bytes.data(), &size);
        if (e != ERROR_SUCCESS && e != ERROR_MORE_DATA) return {};
        if (e == ERROR_SUCCESS && !bytes.empty()) { bytes.resize(size); return bytes; }
        if (!size) return {};
        bytes.resize(size);
    }
    return {};
}
std::optional<std::wstring> regText(const std::wstring &key, const wchar_t *name) {
    std::wstring text;
    // It may grow between asking for its size and reading it.
    for (DWORD size = 0, tries = 0; tries < 4; tries++) {
        const LSTATUS e = RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, text.empty() ? nullptr : text.data(), &size);
        if (e != ERROR_SUCCESS && e != ERROR_MORE_DATA) return std::nullopt;
        if (e == ERROR_SUCCESS && !text.empty()) { text.resize(wcsnlen(text.data(), size / sizeof(wchar_t))); return text; }
        text.assign(size / sizeof(wchar_t) + 1, 0);
        size = DWORD(text.size() * sizeof(wchar_t));
    }
    return std::nullopt;
}
DWORD regPut(const std::wstring &key, const wchar_t *name, const std::wstring &value) {
    return DWORD(RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(), DWORD((value.size() + 1) * sizeof(wchar_t))));
}
DWORD regDrop(const std::wstring &key, const wchar_t *name) {
    const DWORD e = DWORD(RegDeleteKeyValueW(HKEY_CURRENT_USER, key.c_str(), name));
    return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? 0 : e;
}

// ---- Links and files

namespace {
const std::wstring CLASSES = L"Software\\Classes\\";

bool isScheme(std::string_view s) {
    for (char c : s) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.')) return false;
    // Those of the browser are the user's to give away, and one letter is a drive.
    for (auto *not_ours : {"http", "https", "file", "mailto", "ftp"}) if (sys::same(s, not_ours)) return false;
    return s.size() > 1 && (s[0] | 32) >= 'a' && (s[0] | 32) <= 'z';
}
std::wstring opensWith() { return L"\"" + sys::program() + L"\" \"%1\""; }
/// How `key` is opened: by this program, with its icon.
DWORD opened(const std::wstring &key) {
    if (DWORD e = regPut(key + L"\\DefaultIcon", nullptr, L"\"" + sys::program() + L"\",0")) return e;
    return regPut(key + L"\\shell\\open\\command", nullptr, opensWith());
}
}

void regOpens() {
    if (packaged()) return;
    const std::wstring name = wide(app().name), id = wide(app().id), type = id + L".file";
    DWORD error = 0;
    auto note = [&](DWORD e) { if (e) error = e; return !e; };
    for (auto &scheme : app().schemes) {
        const std::wstring key = CLASSES + wide(scheme);
        if (!isScheme(scheme) || regText(key + L"\\shell\\open\\command", nullptr) == opensWith()) continue;
        note(regPut(key, nullptr, L"URL:" + name)) && note(regPut(key, L"URL Protocol", L"")) && note(opened(key));
    }

    // The app is offered for its types of files, and its jump list may have such files. What opens them stays the user's choice.
    const auto files = sys::extensionsOf(app().files);
    const std::wstring key = CLASSES + type, now = wide(sys::joined(files, " ")), before = regText(key, L"VeinTypes").value_or(L"");
    if (now != before || (!files.empty() && regText(key + L"\\shell\\open\\command", nullptr) != opensWith())) {
        auto offers = [&](const std::wstring &one) { return CLASSES + L"." + one + L"\\OpenWithProgids"; };
        for (size_t at = 0; at < before.size();) {
            const size_t end = std::min(before.find(L' ', at), before.size());
            const std::wstring was = before.substr(at, end - at);
            if (std::find(files.begin(), files.end(), narrow(was)) == files.end()) note(regDrop(offers(was), type.c_str()));
            at = end + 1;
        }
        if (files.empty()) note(DWORD(RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str())));
        else if (note(regPut(key, nullptr, name)) && note(regPut(key, L"AppUserModelID", id)) && note(opened(key))) {
            for (auto &one : files) note(regPut(offers(wide(one)), type.c_str(), L""));
            note(regPut(key, L"VeinTypes", now));
        }
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    }
    if (error) log("Windows does not learn which links and files are the app's: %s", sys::failure(error).words.c_str());
}

// ---- Starting at login

namespace {
const wchar_t *const RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
/// Where the settings of Windows mark those the user turned off. Only the user turns them on again.
const wchar_t *const APPROVED = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

/// Whether a command starts this program, and not another copy of it.
bool startsUs(std::wstring_view command) {
    while (!command.empty() && command[0] == L' ') command.remove_prefix(1);
    if (!command.empty() && command[0] == L'"') { command.remove_prefix(1); command = command.substr(0, command.find(L'"')); }
    else command = command.substr(0, command.find(L' '));
    return CompareStringOrdinal(command.data(), int(command.size()), sys::program().data(), int(sys::program().size()), TRUE) == CSTR_EQUAL;
}
/// As `login_of` of desktop/app.blood reads it: 0 off, 1 on, 2 turned off by the user.
void login(uint32_t request) {
    if (packaged()) { reply(request, sys::UNSUPPORTED, "a packaged app says in its package that it starts at login"); return; }
    const std::wstring name = wide(app().id);
    const auto command = regText(RUN, name.c_str());
    const std::string mark = regBytes(APPROVED, name.c_str());
    Bytes b;
    b.u32(!command || !startsUs(*command) ? 0 : !mark.empty() && mark[0] & 1 ? 2 : 1);
    reply(request, sys::DONE, b);
}
void setLogin(uint32_t request, bool on) {
    const std::wstring name = wide(app().id), command = L"\"" + sys::program() + L"\"";
    if (packaged() || scripted()) { login(request); return; }
    const auto now = regText(RUN, name.c_str());
    DWORD e = 0;
    if (on) {
        // Windows reads no more of one than that.
        if (command.size() > 260) { reply(request, sys::FAILED, "the path of the app is too long to start it at login"); return; }
        if (now != command) e = regPut(RUN, name.c_str(), command);
    } else if (now && startsUs(*now)) e = regDrop(RUN, name.c_str());
    if (e) sys::answerError(request, e); else login(request);
}
}

VEIN_LOAD {
    onCall("login get", [](uint32_t request, Reader) { login(request); });
    onCall("login set", [](uint32_t request, Reader r) { setLogin(request, r.flag()); });
    onCall("login settings", [](uint32_t, Reader) { openOutside(L"ms-settings:startupapps"); });
}
}
