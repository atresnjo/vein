#include "spell.h"
#include <spellcheck.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")

namespace vein::text {

struct Look { std::wstring text, language; std::function<void(std::vector<std::pair<uint32_t, uint32_t>>)> done; };
static struct Lookers {
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Look> all;
    bool runs = false;
} &lookers = *new Lookers; // its thread may outlive all that is static

static std::wstring keyboardLanguage() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    const LANGID id = LOWORD(reinterpret_cast<uintptr_t>(GetKeyboardLayout(0)));
    if (!LCIDToLocaleName(MAKELCID(id, SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0)) GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
    return name;
}
/// The user's switch in the settings for typing.
static bool wanted() {
    DWORD on = 1, size = sizeof on;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\TabletTip\\1.7", L"EnableSpellchecking", RRF_RT_REG_DWORD, nullptr, &on, &size);
    return on != 0;
}
/// A checker for a language, one a thread; null when Windows has none for it.
static Com<ISpellChecker> checker(const std::wstring &language) {
    static thread_local struct { std::wstring language; Com<ISpellChecker> one; } last;
    if (last.language == language) return last.one;
    last = {language, nullptr};
    Com<ISpellCheckerFactory> maker;
    BOOL has = FALSE;
    if (SUCCEEDED(CoCreateInstance(__uuidof(SpellCheckerFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&maker))) && SUCCEEDED(maker->IsSupported(language.c_str(), &has)) && has)
        maker->CreateSpellChecker(language.c_str(), &last.one);
    return last.one;
}
static std::vector<std::pair<uint32_t, uint32_t>> look(const Look &l) {
    std::vector<std::pair<uint32_t, uint32_t>> found;
    auto c = checker(l.language);
    Com<IEnumSpellingError> errors;
    if (!c || FAILED(c->ComprehensiveCheck(l.text.c_str(), &errors)) || !errors) return found;
    for (Com<ISpellingError> one; errors->Next(&one) == S_OK; one.Reset()) {
        ULONG at = 0, n = 0;
        if (SUCCEEDED(one->get_StartIndex(&at)) && SUCCEEDED(one->get_Length(&n)) && at + n <= l.text.size()) found.emplace_back(uint32_t(at), uint32_t(n));
    }
    return found;
}
static void work() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    for (;;) {
        std::unique_lock hold(lookers.lock);
        lookers.wake.wait(hold, [] { return !lookers.all.empty(); });
        Look l = std::move(lookers.all.front());
        lookers.all.pop_front();
        hold.unlock();
        post([done = std::move(l.done), found = look(l)] { done(found); });
    }
}
void spell(std::wstring text, std::function<void(std::vector<std::pair<uint32_t, uint32_t>>)> done) {
    static const bool on = wanted();
    if (!on || text.empty()) { post([done = std::move(done)] { done({}); }); return; }
    std::lock_guard hold(lookers.lock);
    lookers.all.push_back({std::move(text), keyboardLanguage(), std::move(done)});
    if (!std::exchange(lookers.runs, true)) std::thread(work).detach();
    lookers.wake.notify_one();
}
std::vector<std::wstring> corrections(const std::wstring &word) {
    std::vector<std::wstring> all;
    Com<IEnumString> found;
    auto c = checker(keyboardLanguage());
    if (!c || c->Suggest(word.c_str(), &found) != S_OK || !found) return all;
    for (LPOLESTR s = nullptr; all.size() < 5 && found->Next(1, &s, nullptr) == S_OK; CoTaskMemFree(s)) all.emplace_back(s);
    return all;
}
void learn(const std::wstring &word) { if (auto c = checker(keyboardLanguage())) c->Add(word.c_str()); }
}
