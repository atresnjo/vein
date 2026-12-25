// Colors as they show now: light or dark, the system's by name, and mixes of two.
#include "core.h"
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace vein {

/// The user's choice in Windows' settings.
static bool userDark() {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}
static bool paper;
bool onPaper() { return paper; }
static bool userContrast() {
    if (paper) return false;
    HIGHCONTRASTW h{sizeof h};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof h, &h, 0) && h.dwFlags & HCF_HIGHCONTRASTON;
}
uint32_t contrastColor(int which) {
    const COLORREF c = GetSysColor(which);
    return 0xFF000000u | uint32_t(GetRValue(c)) << 16 | uint32_t(GetGValue(c)) << 8 | GetBValue(c);
}
bool dark() {
    if (paper) return false;
    if (userContrast()) {
        // A contrast theme is dark or light by its background, whatever the app chose.
        const COLORREF c = GetSysColor(COLOR_WINDOW);
        return GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114 < 128000;
    }
    auto own = chosenDark();
    return own ? *own : userDark();
}

/// The user's accent, in the shade Windows' own controls take: a lighter one on dark, a darker one on light.
static uint32_t accent(bool dark) {
    // Eight shades, light to dark: 3, 2 and 1 lighter, the accent, 1, 2 and 3 darker; each red, green, blue, unused.
    uint8_t shades[32];
    DWORD size = sizeof shades;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette", RRF_RT_REG_BINARY, nullptr, shades, &size) == ERROR_SUCCESS && size == sizeof shades) {
        const uint8_t *c = shades + (dark ? 1 : 4) * 4;
        return 0xFF000000u | uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
    }
    return dark ? 0xFF4CC2FF : 0xFF005FB8;
}
static uint32_t system(uint32_t n, bool dark, bool plain) {
    if (plain) switch (n) { // a contrast theme's, which has these few
        case 1: case 2: case 3: case 7: return contrastColor(COLOR_WINDOWTEXT);
        case 4: case 9: return contrastColor(COLOR_HIGHLIGHT);
        case 5: case 6: return contrastColor(COLOR_WINDOW);
        case 8: return contrastColor(COLOR_BTNFACE);
        case 10: return contrastColor(COLOR_HIGHLIGHTTEXT);
    }
    switch (n) {
        case 1: return dark ? 0xFFFFFFFF : 0xE4000000;           // label
        case 2: return dark ? 0xC5FFFFFF : 0x9E000000;           // secondary
        case 3: return dark ? 0x87FFFFFF : 0x72000000;           // tertiary
        case 4: return accent(dark);
        case 5: return dark ? 0xFF202020 : 0xFFF3F3F3;           // window
        case 6: return dark ? 0xFF2B2B2B : 0xFFFFFFFF;           // surface
        case 7: return dark ? 0x15FFFFFF : 0x0F000000;           // separator
        case 8: return dark ? 0x0FFFFFFF : 0x09000000;           // fill
        case 9: return accent(dark);                             // selected
        case 10: return dark ? 0xFF000000 : 0xFFFFFFFF;          // text on it
        case 11: return dark ? 0xFFFF99A4 : 0xFFC42B1C;          // red
        case 12: return dark ? 0xFF6CCB5F : 0xFF0F7B0F;          // green
        case 13: return dark ? 0xFFFCAA4E : 0xFFCA5010;          // orange
        case 14: return dark ? 0xFF60CDFF : 0xFF0067C0;          // blue
    }
    return 0;
}

// ---- Mixes, as vein/color.blood packs them and host/shared/plot.blood mixes them: in OKLab

struct Lab { double l, a, b; };
static double linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
static double gamma(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055; }
static Lab lab(uint32_t c) {
    double r = linear((c >> 16 & 255) / 255.0), g = linear((c >> 8 & 255) / 255.0), b = linear((c & 255) / 255.0);
    double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
static uint32_t rgb(Lab c) {
    double l = c.l + 0.3963377774 * c.a + 0.2158037573 * c.b, m = c.l - 0.1055613458 * c.a - 0.0638541728 * c.b, s = c.l - 0.0894841775 * c.a - 1.2914855480 * c.b;
    l = l * l * l; m = m * m * m; s = s * s * s;
    auto byte = [](double v) { return uint32_t(std::lround(std::clamp(gamma(std::clamp(v, 0.0, 1.0)), 0.0, 1.0) * 255)); };
    return byte(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s) << 16 | byte(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s) << 8
        | byte(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s);
}
static uint32_t between(uint32_t a, uint32_t b, double t) {
    double x = a >> 24, y = b >> 24;
    // A clear end has no color of its own.
    if (x == 0) a = b & 0xFFFFFF;
    if (y == 0) b = a & 0xFFFFFF;
    Lab p = lab(a), q = lab(b);
    return uint32_t(std::lround(x + (y - x) * t)) << 24 | rgb({p.l + (q.l - p.l) * t, p.a + (q.a - p.a) * t, p.b + (q.b - p.b) * t});
}
static uint32_t fives(uint32_t n) {
    auto one = [](uint32_t v) { return (v & 31) * 255 / 31; };
    return 0xFF000000u | one(n >> 10) << 16 | one(n >> 5) << 8 | one(n);
}
static uint32_t kept(uint32_t n, bool dark);
static uint32_t mixed(VeinColor c, bool dark) {
    uint64_t w = uint64_t(c.light & 0xFFFFFF) << 24 | (c.dark & 0xFFFFFF);
    uint32_t check = 0;
    for (int i = 0; i < 12; i++) check ^= uint32_t(w >> (4 * i)) & 15;
    uint32_t kind = uint32_t(w >> 4) & 3;
    if (check != 10 || !kind) return 0;
    uint64_t other = w >> 18;
    uint32_t second;
    if (kind == 1) second = kept(uint32_t(other) & 15, dark);
    else if (kind == 2) second = (uint32_t(other >> 6) & 0xFFFFFF) | uint32_t((other & 63) * 255 / 63) << 24;
    else second = fives(uint32_t(dark ? other : other >> 15) & 0x7FFF);
    uint32_t all = between(kept(uint32_t(w >> 7) & 15, dark), second, double(w >> 11 & 127) / 127);
    if (!(w >> 6 & 1)) return all;
    // The ink that reads on it.
    return lab(all).l < 0.65 ? 0xFFFFFFFF : 0xE6000000;
}

/// The system's colors are asked for on every frame, and the registry is slow: kept until something changes.
static struct { bool known, dark, plain; uint32_t all[2][15]; } known;
void forgetColors() { known.known = false; }
void paperColors(bool on) { paper = on; forgetColors(); }
static void learn() {
    if (known.known) return;
    known.dark = dark();
    known.plain = userContrast();
    for (uint32_t i = 1; i < 15; i++) for (bool in : {false, true}) known.all[in][i] = system(i, in, known.plain);
    known.known = true;
}
bool contrast() { learn(); return known.plain; }
bool translucent() {
    DWORD on = 1, size = sizeof on;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &on, &size);
    SYSTEM_POWER_STATUS power{};
    return on && !contrast() && !(GetSystemPowerStatus(&power) && power.SystemStatusFlag);
}
static uint32_t kept(uint32_t n, bool dark) { learn(); return n < 15 ? known.all[dark][n] : 0; }
uint32_t argb(VeinColor c, bool dark) {
    if ((c.light | c.dark) >> 24) return dark ? c.dark : c.light;
    if (c.light >= 15) return mixed(c, dark);
    return kept(c.light, dark);
}
uint32_t argb(VeinColor c) { learn(); return argb(c, known.dark); }
D2D1_COLOR_F color(VeinColor c) {
    uint32_t n = argb(c);
    return {(n >> 16 & 255) / 255.f, (n >> 8 & 255) / 255.f, (n & 255) / 255.f, (n >> 24) / 255.f};
}
}
