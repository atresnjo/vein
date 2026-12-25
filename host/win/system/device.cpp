// The device: what it is, how the user reads dates and numbers, power, and opening addresses in other apps.
#include "../desktop/desktop.h"
#include <appmodel.h>
#include <icu.h>
#include <shlwapi.h>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "icu.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")

namespace vein::sys {

namespace {
// ---- Language and region

/// What Windows knows of a locale, or of the user's own one with what they changed in it.
std::wstring told(const wchar_t *locale, LCTYPE what) {
    return filled([&](wchar_t *room, DWORD size) -> DWORD {
        if (const int n = GetLocaleInfoEx(locale, what, room, int(size))) return DWORD(n - 1);
        return GetLastError() == ERROR_INSUFFICIENT_BUFFER ? DWORD(GetLocaleInfoEx(locale, what, nullptr, 0)) : (room[0] = 0, 0);
    });
}
DWORD number(const wchar_t *locale, LCTYPE what) {
    DWORD n = 0;
    GetLocaleInfoEx(locale, what | LOCALE_RETURN_NUMBER, reinterpret_cast<wchar_t *>(&n), sizeof n / sizeof(wchar_t));
    return n;
}
std::string userTag() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    return GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) ? narrow(name) : "en-US";
}
/// "US": where the user says they are.
std::string region() {
    wchar_t name[16];
    return GetUserDefaultGeoName(name, 16) ? narrow(name) : "";
}
uint32_t firstOf(const std::wstring &s) {
    if (s.empty()) return 0;
    if (s.size() > 1 && IS_SURROGATE_PAIR(s[0], s[1])) return 0x10000 + ((uint32_t(s[0]) - 0xD800) << 10) + (uint32_t(s[1]) - 0xDC00);
    return s[0];
}
/// Windows names time zones its own way.
std::string zone() {
    DYNAMIC_TIME_ZONE_INFORMATION z;
    if (GetDynamicTimeZoneInformation(&z) == TIME_ZONE_ID_INVALID) return "UTC";
    UChar name[128];
    UErrorCode e = U_ZERO_ERROR;
    const int32_t n = ucal_getTimeZoneIDForWindowsID(reinterpret_cast<const UChar *>(z.TimeZoneKeyName), -1, region().c_str(), name, 128, &e);
    return U_SUCCESS(e) && n > 0 ? narrow({reinterpret_cast<const wchar_t *>(name), size_t(n)}) : "UTC";
}
Bytes place() {
    // The clock, the week and the units stay the user's when the app sets a language.
    const std::string tag = localeTag(), where = region();
    const std::wstring w = wide(tag);
    const wchar_t *written = tag == userTag() ? LOCALE_NAME_USER_DEFAULT : w.c_str();
    static const char *const WARM[] = {"US", "PR", "GU", "VI", "AS", "MP", "BS", "BZ", "KY", "PW", "FM", "MH", "LR"};
    const auto all = languages();
    Bytes b;
    b.u32(told(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTTIME).find(L'h') != std::wstring::npos);
    b.u32(number(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK) % 7 + 1);
    b.u32(number(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE) == 1 ? 1 : where == "GB" ? 2 : 0);
    b.u32(std::any_of(std::begin(WARM), std::end(WARM), [&](const char *one) { return where == one; }));
    b.u32(number(wide(all.front()).c_str(), LOCALE_IREADINGLAYOUT) == 1);
    b.u32(firstOf(told(written, LOCALE_SDECIMAL)));
    b.u32(firstOf(told(written, LOCALE_STHOUSAND)));
    b.str(tag);
    b.str(zone());
    for (auto &one : all) b.str(one);
    return b;
}
Followers &movers() { static auto &all = *new Followers; return all; }

// ---- The words and patterns of dates

/// Windows' letters in a pattern to those of Unicode, which `DateWords` reads: "dddd, d. MMMM yyyy", "h:mm tt".
std::string unicode(const std::wstring &pattern) {
    std::wstring out;
    for (size_t i = 0; i < pattern.size();) {
        const wchar_t c = pattern[i];
        size_t n = 1;
        if (c == '\'') {
            // As it is, to its end.
            while (i + n < pattern.size() && pattern[i + n] != '\'') n++;
            out += pattern.substr(i, n + 1);
            i += n + 1;
            continue;
        }
        while (i + n < pattern.size() && pattern[i + n] == c) n++;
        if (c == 'd' && n > 2) out.append(n, 'E');
        else if (c == 'y') out.append(n == 2 ? 2 : 1, 'y');
        else if (c == 't') out += 'a';
        else if (c == 'g') out += 'G';
        else out.append(n, c);
        i += n;
    }
    return narrow(out);
}
std::string words(const UChar *s, int32_t n) { return n > 0 ? narrow({reinterpret_cast<const wchar_t *>(s), size_t(n)}) : std::string(); }
std::string patternOf(const char *locale, UDateFormatStyle date, UDateFormatStyle time) {
    UErrorCode e = U_ZERO_ERROR;
    UDateFormat *f = udat_open(time, date, locale, nullptr, 0, nullptr, 0, &e);
    UChar s[256];
    const int32_t n = U_SUCCESS(e) ? udat_toPattern(f, false, s, 256, &e) : 0;
    if (f) udat_close(f);
    return U_SUCCESS(e) && n <= 256 ? words(s, n) : std::string();
}
std::string dates(std::string tag) {
    if (tag.empty()) tag = localeTag();
    const bool own = tag == userTag();
    // For the Gregorian calendar, as base's `Date` is, also where the user has another one.
    char locale[ULOC_FULLNAME_CAPACITY + 32] = "en";
    UErrorCode e = U_ZERO_ERROR;
    uloc_forLanguageTag(tag.c_str(), locale, ULOC_FULLNAME_CAPACITY, nullptr, &e);
    e = U_ZERO_ERROR;
    uloc_setKeywordValue("calendar", "gregorian", locale, sizeof locale, &e);

    std::vector<std::string> lines{patternOf(locale, UDAT_SHORT, UDAT_NONE), patternOf(locale, UDAT_MEDIUM, UDAT_NONE), patternOf(locale, UDAT_LONG, UDAT_NONE), patternOf(locale, UDAT_NONE, UDAT_SHORT)};
    // What the user chose in the settings of Windows goes before what is usual. Their calendar may be another one.
    if (own && number(LOCALE_NAME_USER_DEFAULT, LOCALE_ICALENDARTYPE) == CAL_GREGORIAN) if (const auto s = told(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTDATE); !s.empty()) lines[0] = unicode(s);
    if (own) if (const auto s = told(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTTIME); !s.empty()) lines[3] = unicode(s);

    e = U_ZERO_ERROR;
    UDateFormat *f = udat_open(UDAT_LONG, UDAT_LONG, locale, nullptr, 0, nullptr, 0, &e);
    auto names = [&](UDateFormatSymbolType type, int32_t from, int32_t count) {
        for (int32_t i = from; i < from + count; i++) {
            UChar s[128];
            UErrorCode bad = U_ZERO_ERROR;
            const int32_t n = f ? udat_getSymbols(f, type, i, s, 128, &bad) : 0;
            lines.push_back(U_SUCCESS(bad) && n <= 128 ? words(s, n) : std::string());
        }
    };
    names(UDAT_MONTHS, 0, 12);
    names(UDAT_STANDALONE_MONTHS, 0, 12);
    names(UDAT_SHORT_MONTHS, 0, 12);
    // From 1 for Sunday.
    names(UDAT_WEEKDAYS, 1, 7);
    names(UDAT_SHORT_WEEKDAYS, 1, 7);
    names(UDAT_NARROW_WEEKDAYS, 1, 7);
    names(UDAT_AM_PMS, 0, 2);
    if (lines[lines.size() - 2].empty()) lines[lines.size() - 2] = "AM";
    if (lines.back().empty()) lines.back() = "PM";
    if (f) udat_close(f);

    int first = 0, least = 1;
    e = U_ZERO_ERROR;
    if (UCalendar *c = ucal_open(nullptr, 0, locale, UCAL_GREGORIAN, &e)) {
        if (U_SUCCESS(e)) { first = ucal_getAttribute(c, UCAL_FIRST_DAY_OF_WEEK) - 1; least = ucal_getAttribute(c, UCAL_MINIMAL_DAYS_IN_FIRST_WEEK); }
        ucal_close(c);
    }
    if (own) {
        first = int(number(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK) + 1) % 7;
        const DWORD rule = number(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTWEEKOFYEAR); // the week with January 1, the first whole one, the first of four days
        least = rule == 1 ? 7 : rule == 2 ? 4 : 1;
    }
    lines.push_back(std::to_string(first));
    lines.push_back(std::to_string(least));
    for (auto &one : lines) std::replace(one.begin(), one.end(), '\n', ' ');
    return joined(lines, "\n");
}

// ---- What it is

void about(uint32_t request) {
    // The version Windows really has: the plain question is answered as the program's manifest wants it.
    OSVERSIONINFOW v{sizeof v};
    using Ask = LONG(WINAPI *)(OSVERSIONINFOW *);
    if (auto ask = reinterpret_cast<Ask>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))) ask(&v);
    ULONGLONG kilobytes = 0;
    if (!GetPhysicallyInstalledSystemMemory(&kilobytes)) {
        MEMORYSTATUSEX m{sizeof m};
        if (GlobalMemoryStatusEx(&m)) kilobytes = m.ullTotalPhys / 1024;
    }
    wchar_t model[256] = L"";
    DWORD size = sizeof model;
    RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName", RRF_RT_REG_SZ, nullptr, model, &size);
    Bytes b;
    b.u32(3);
    b.u32(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    put64(b, kilobytes * 1024);
    b.str(app().name);
    b.str(app().id);
    b.str(app().version);
    b.str(app().build);
    b.str(narrow(model));
    b.str(std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." + std::to_string(v.dwBuildNumber));
    b.str(narrow(fileOf("")));
    b.str(narrow(fileOf("cache:")));
    reply(request, DONE, b);
}

// ---- Addresses

/// Opens an address in the app it belongs to.
void openLink(uint32_t request, std::string_view url) {
    const size_t colon = url.find(':');
    const std::string scheme = lower(url.substr(0, colon == url.npos ? 0 : colon));
    bool fine = scheme.size() > 1 && scheme[0] >= 'a' && scheme[0] <= 'z'; // one letter is a drive
    for (char c : scheme) fine = fine && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.');
    // Those that run code or point into files, some of them only on Windows.
    for (auto *one : {"javascript", "vbscript", "data", "blob", "file", "about", "shell", "search", "search-ms", "ms-msdt", "ms-cxh", "ms-cxh-full", "ms-officecmd"}) fine = fine && scheme != one;
    if (!fine) { reply(request, DENIED, "not an address other apps may open"); return; }
    // Nothing in it may end the quotes it gets on the command line of the app that opens it.
    std::string safe;
    for (unsigned char c : url) if (c <= ' ' || c == '"' || c == 0x7F) { char hex[4]; snprintf(hex, sizeof hex, "%%%02X", c); safe += hex; } else safe += char(c);
    if (scripted()) { log("open: %s", safe.c_str()); reply(request, DONE); return; }
    apart([request, url = wide(safe), scheme = wide(scheme)] {
        // Windows would offer its store to the user, and say that all is well.
        DWORD size = 0;
        const bool taken = SUCCEEDED(AssocQueryStringW(ASSOCF_IS_PROTOCOL, ASSOCSTR_PROGID, scheme.c_str(), nullptr, nullptr, &size)) && size > 1;
        if (!taken && RegGetValueW(HKEY_CLASSES_ROOT, scheme.c_str(), L"URL Protocol", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) != ERROR_SUCCESS) { answer(request, NOTHING, "no app opens it"); return; }
        answerError(request, openOutside(url));
    });
}

// ---- Power

Bytes power() {
    SYSTEM_POWER_STATUS s{};
    Bytes b;
    const bool known = GetSystemPowerStatus(&s) && !(s.BatteryFlag & 128) && s.BatteryFlag != 255 && s.BatteryLifePercent <= 100;
    b.f32(known ? s.BatteryLifePercent / 100.f : -1.f);
    b.u32(!known ? 0 : s.ACLineStatus == 0 ? 1 : s.BatteryFlag & 8 ? 2 : 3);
    b.u32(s.SystemStatusFlag == 1);
    b.u32(0); // Windows tells apps nothing of heat
    return b;
}
Followers &powered() { static auto &all = *new Followers; return all; }
Stop followPower(std::function<void()> changed) {
    // `WM_POWERBROADCAST` says by itself when the plug comes or goes, but not each percent.
    static bool asked;
    if (!std::exchange(asked, true)) for (const GUID *what : {&GUID_BATTERY_PERCENTAGE_REMAINING, &GUID_ACDC_POWER_SOURCE, &GUID_POWER_SAVING_STATUS})
        RegisterPowerSettingNotification(ear(), what, DEVICE_NOTIFY_WINDOW_HANDLE);
    return powered().add(std::move(changed));
}
}

VEIN_LOAD {
    onState("locale", [] { return std::optional<Bytes>(place()); }, [](std::function<void()> changed) { ear(); return movers().add(std::move(changed)); });
    onMessage(WM_SETTINGCHANGE, [](WPARAM, LPARAM l) -> std::optional<LRESULT> {
        if (movers().any() && l && !_wcsicmp(reinterpret_cast<const wchar_t *>(l), L"intl")) movers().tell();
        return std::nullopt;
    });
    onMessage(WM_TIMECHANGE, [](WPARAM, LPARAM) -> std::optional<LRESULT> { movers().tell(); return std::nullopt; });
    // The app sets its language with an operation of the core's.
    hooks().settled = [] {
        static auto &was = *new std::string(language());
        if (was != language()) { was = language(); movers().tell(); }
    };
    onCall("locale.dates", [](uint32_t request, Reader r) { reply(request, DONE, dates(std::string(r.str()))); });

    onState("power", [] { return std::optional<Bytes>(power()); }, followPower);
    onMessage(WM_POWERBROADCAST, [](WPARAM what, LPARAM) -> std::optional<LRESULT> {
        if (what == PBT_APMPOWERSTATUSCHANGE || what == PBT_POWERSETTINGCHANGE) powered().tell();
        return std::nullopt;
    });

    onCall("about", [](uint32_t request, Reader) { about(request); });
    onCall("open", [](uint32_t request, Reader r) { openLink(request, r.str()); });

    // Of the phone's services those a computer has, too; the rest is media/'s.
    onCall("mobile.browse", [](uint32_t request, Reader r) { openLink(request, r.str()); });
    onCall("mobile.awake", [](uint32_t, Reader r) { SetThreadExecutionState(ES_CONTINUOUS | (r.flag() ? ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : 0)); });
    onCall("mobile.settings", [](uint32_t, Reader) { openOutside(L"ms-settings:privacy"); });
    onCall("mobile.review", [](uint32_t, Reader) {
        // Only the store has reviews.
        wchar_t family[PACKAGE_FAMILY_NAME_MAX_LENGTH + 1];
        UINT32 n = PACKAGE_FAMILY_NAME_MAX_LENGTH + 1;
        if (GetCurrentPackageFamilyName(&n, family) == ERROR_SUCCESS) openOutside(L"ms-windows-store://review/?PFN=" + std::wstring(family));
    });
}
}
