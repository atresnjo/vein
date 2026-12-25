// The app's life, its light or dark look, its languages, and small services about all of it.
#include "core.h"
#include "../system/system.h"
#include <winnls.h>
#pragma comment(lib, "user32.lib")

namespace vein {

// ---- Light and dark

static std::wstring keptIn() { return dataFolder() + L"\\vein-windows.ini"; }
static int worn = -1; // 0 as the system, 1 light, 2 dark; -1 before it was read
std::optional<bool> chosenDark() {
    if (worn < 0) {
        std::string own = variable("VEIN_APPEARANCE");
        worn = own == "dark" ? 2 : own == "light" ? 1 : scripted() ? 0 : int(GetPrivateProfileIntW(L"app", L"appearance", 0, keptIn().c_str()));
    }
    return worn == 1 ? std::optional(false) : worn == 2 ? std::optional(true) : std::nullopt;
}
static void wear(uint32_t how, bool keep) {
    worn = int(std::min(how, 2u));
    if ((keep || !how) && !scripted()) {
        sys::makeFolder(dataFolder());
        WritePrivateProfileStringW(L"app", L"appearance", how ? std::to_wstring(how).c_str() : nullptr, keptIn().c_str());
    }
    forgetColors();
    titleBarsFollow();
    environmentChanged();
    redrawAll();
}
bool reduceMotion() {
    BOOL moves = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
    return !moves;
}

// ---- Languages

static std::string chosenLanguage;
const std::string &language() { return chosenLanguage; }
static std::string userLocale() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    return GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) ? narrow(name) : "en-US";
}
std::string localeTag() { return chosenLanguage.empty() ? userLocale() : chosenLanguage; }
std::vector<std::string> languages() {
    std::vector<std::string> all;
    if (!chosenLanguage.empty()) all.push_back(chosenLanguage);
    ULONG count = 0, size = 0;
    GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size);
    std::wstring names(size, 0);
    if (size && GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names.data(), &size))
        for (const wchar_t *s = names.c_str(); *s; s += wcslen(s) + 1) if (std::string one = narrow(s); one != chosenLanguage) all.push_back(one);
    if (all.empty()) all.push_back(userLocale());
    return all;
}
bool runsRightToLeft() {
    // Asked for by every scroll view on every frame.
    static std::string of;
    static bool rtl;
    static bool known;
    if (std::string now = chosenLanguage; !known || now != of) {
        DWORD layout = 0;
        GetLocaleInfoEx(wide(languages().front()).c_str(), LOCALE_IREADINGLAYOUT | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&layout), sizeof layout / sizeof(wchar_t));
        rtl = layout == 1;
        of = now;
        known = true;
    }
    return rtl;
}
/// The language the app shows, as vein/own.blood counts those it has words in.
uint32_t speaks() {
    auto base = [](const std::string &tag) { return tag.substr(0, tag.find('-')); };
    std::string shown;
    const auto &has = app().languages;
    for (auto &one : languages()) {
        if (has.empty()) { shown = one; break; }
        for (auto &h : has) if (base(h) == base(one)) { shown = one; break; }
        if (!shown.empty()) break;
    }
    const std::string b = base(shown);
    if (b == "zh") {
        const bool old = shown.find("Hant") != shown.npos || shown.find("TW") != shown.npos || shown.find("HK") != shown.npos || shown.find("MO") != shown.npos;
        return old ? 3 : 2;
    }
    static const std::pair<const char *, uint32_t> ALL[] = {{"ja", 1}, {"ko", 4}, {"de", 5}, {"fr", 6}, {"es", 7}, {"pt", 8}, {"ru", 9}, {"it", 10}};
    for (auto &[name, n] : ALL) if (b == name) return n;
    return 0;
}
static std::vector<uint32_t> readers;
static void tellLanguages(uint32_t slot) {
    Bytes b;
    b.str(localeTag());
    for (auto &one : languages()) b.str(one);
    emit(slot, 6801, 0, b);
}
void tellTexts() {
    auto texts = sys::readFile(resourceFolder() + L"\\locales.bin");
    if (texts) for (uint32_t slot : std::vector(readers)) emit(slot, 6800, 0, *texts);
}
void languagesChanged() { auto all = readers; for (uint32_t slot : all) tellLanguages(slot); }

// ---- Its life

enum : uint32_t { ACTIVE = 3240, INACTIVE, BACKGROUND };
static std::vector<uint32_t> living;
static void tellLife(uint32_t code) { auto all = living; for (uint32_t slot : all) emit(slot, code); }
static bool inFront, showed;
static uint32_t toldLife;
/// One on another desktop shows there, as on the Mac.
static uint32_t lifeNow() {
    const bool shows = std::any_of(windows().begin(), windows().end(), [](Window *w) { return !w->panel() && w->open(); });
    showed = showed || shows;
    // Before its first window shows, an app is starting and not in the background.
    return showed && !shows ? BACKGROUND : inFront ? ACTIVE : INACTIVE;
}
static void lifeTurned() {
    if (quitting()) return;
    const uint32_t now = lifeNow();
    if (std::exchange(toldLife, now) != now) tellLife(now);
}
void lifeLooks() {
    if (lifeNow() == toldLife) return;
    // A window that is minimized gives the front away in the same breath, and one that opens takes it.
    static bool asked;
    if (!std::exchange(asked, true)) post([] { asked = false; lifeTurned(); });
}
void lifeChanged(bool active) {
    inFront = active;
    lifeLooks();
    if (active) event(EV_CHANGE, 0, 0);
}
void lifeWoke() { tellLife(3243); }
void lifeQuitting() { tellLife(3244); }

// ---- Sizes a view asks to hear of

struct Extent : Extra { bool wide = false; float told = -1; };
static std::vector<Ref> extents;
void extentsCommitted() {
    for (size_t i = 0; i < extents.size();) {
        Node *n = extents[i].get();
        Extent *e = n ? n->get<Extent>() : nullptr;
        if (!e) { extents.erase(extents.begin() + i); continue; }
        const float now = e->wide ? n->frame.w : n->frame.h;
        if (std::abs(now - e->told) > 0.5f) { e->told = now; emit(n->slot, 5100, now); }
        i++;
    }
}

static void forget(std::vector<uint32_t> &all, uint32_t slot) { all.erase(std::remove(all.begin(), all.end(), slot), all.end()); }
/// What the system tells only windows of the first rank, and the app's own first one may be hidden.
void startApp() {
    sys::onMessage(WM_POWERBROADCAST, [](WPARAM w, LPARAM) -> std::optional<LRESULT> { if (w == PBT_APMRESUMEAUTOMATIC) lifeWoke(); return TRUE; });
    sys::onMessage(WM_SETTINGCHANGE, [](WPARAM, LPARAM l) -> std::optional<LRESULT> {
        if (l && !lstrcmpiW(reinterpret_cast<LPCWSTR>(l), L"intl")) { languagesChanged(); environmentChanged(); }
        return std::nullopt;
    });
    sys::ear();
}

VEIN_LOAD {
    onCall("appear", [](uint32_t, Reader r) { const uint32_t how = r.u32(); wear(how, r.flag()); });
    onCall("haptic", [](uint32_t, Reader) {}); // nothing here can be felt
    onCall("vein.warn", [](uint32_t, Reader r) { log("%.*s", int(r.end - r.at), reinterpret_cast<const char *>(r.at)); });
    onCall("i18n.language", [](uint32_t, Reader r) {
        std::string tag(r.str());
        if (tag == chosenLanguage) return;
        chosenLanguage = tag;
        languagesChanged();
        environmentChanged();
    });
    onSource("i18n", [](uint32_t slot, Reader) -> Stop {
        readers.push_back(slot);
        tellLanguages(slot);
        if (auto texts = sys::readFile(resourceFolder() + L"\\locales.bin")) emit(slot, 6800, 0, *texts);
        return [slot] { forget(readers, slot); };
    });
    onSource("life", [](uint32_t slot, Reader) -> Stop {
        living.push_back(slot);
        emit(slot, toldLife = lifeNow());
        return [slot] { forget(living, slot); };
    });
    onSource("every", [](uint32_t slot, Reader r) -> Stop {
        Timer t = every(r.u32(), [slot] { emit(slot, 0); });
        return [t] { cancel(t); };
    });
    onFacet(410, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) { n->drop<Extent>(); return; }
        if (!n->get<Extent>()) extents.push_back(Ref(n));
        auto &e = n->ensure<Extent>();
        e.wide = r.flag();
        e.told = -1;
    });
}
}
