// The C++ side of media.h, for as long as speech and location are C++.
#include "media.h"
#include <bit>

#pragma comment(lib, "advapi32.lib")

namespace vein::media {

void putDouble(Bytes &b, double n) { sys::put64(b, std::bit_cast<uint64_t>(n)); }

void allowed(uint32_t request, uint32_t a) {
    Bytes b;
    b.u32(a);
    sys::answer(request, sys::DONE, b.b);
}

std::string said(HRESULT hr) {
    static const HMODULE own = LoadLibraryExW(L"mferror.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_SEARCH_SYSTEM32);
    wchar_t *text = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD n = FormatMessageW(flags | FORMAT_MESSAGE_FROM_SYSTEM, nullptr, DWORD(hr), 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    if (!n && own) n = FormatMessageW(flags | FORMAT_MESSAGE_FROM_HMODULE, own, DWORD(hr), 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    while (n && (text[n - 1] <= L' ' || text[n - 1] == L'.')) n--;
    std::string s = n ? narrow({text, n}) : "";
    LocalFree(text);
    if (s.empty()) {
        char code[32];
        snprintf(code, sizeof code, "Windows error 0x%08lX", static_cast<unsigned long>(hr));
        s = code;
    }
    return s;
}

// ---- What the user allows

/// "Allow", "Deny" or "Prompt" at one place of Windows' own record; "" when it has none.
static std::wstring consent(HKEY root, const std::wstring &key) {
    wchar_t v[16] = {};
    DWORD n = sizeof v;
    return RegGetValueW(root, key.c_str(), L"Value", RRF_RT_REG_SZ, nullptr, v, &n) == ERROR_SUCCESS ? v : L"";
}
uint32_t privacy(const wchar_t *what) {
    const std::wstring at = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\") + what;
    const std::wstring policy = L"Software\\Policies\\Microsoft\\Windows\\AppPrivacy";
    const wchar_t *rule = !wcscmp(what, L"microphone") ? L"LetAppsAccessMicrophone" : L"LetAppsAccessLocation";
    DWORD ruled = 0, n = sizeof ruled;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, policy.c_str(), rule, RRF_RT_REG_DWORD, nullptr, &ruled, &n) == ERROR_SUCCESS && ruled == 2) return ALLOW_RESTRICTED;
    // The switch of the computer, the user's, the one for programs that come from no store, and what was said to this one,
    // whose path is written with "#" for "\".
    if (consent(HKEY_LOCAL_MACHINE, at) == L"Deny") return ALLOW_RESTRICTED;
    if (consent(HKEY_CURRENT_USER, at) == L"Deny" || consent(HKEY_CURRENT_USER, at + L"\\NonPackaged") == L"Deny") return ALLOW_DENIED;
    std::wstring self = sys::program();
    for (wchar_t &c : self) if (c == L'\\') c = L'#';
    const std::wstring own = consent(HKEY_CURRENT_USER, at + L"\\NonPackaged\\" + self);
    return own == L"Deny" ? ALLOW_DENIED : own == L"Prompt" ? ALLOW_NOT_ASKED : ALLOW_GRANTED;
}
void askPrivacy(uint32_t request, bool asking, const wchar_t *page, std::function<uint32_t()> now) {
    const uint32_t is = now();
    if (!asking || is != ALLOW_NOT_ASKED || scripted() || openOutside(std::wstring(L"ms-settings:") + page)) { allowed(request, is); return; }
    struct Looks { Timer timer; bool away = false; };
    auto l = std::make_shared<Looks>();
    l->timer = every(500, [=] {
        const HWND in = GetForegroundWindow();
        DWORD whose = 0;
        GetWindowThreadProcessId(in, &whose);
        const bool here = in && whose == GetCurrentProcessId();
        if (!here) l->away = true;
        const uint32_t is = now();
        if (is == ALLOW_NOT_ASKED && !(here && l->away)) return;
        cancel(l->timer);
        allowed(request, is);
    });
}

}
