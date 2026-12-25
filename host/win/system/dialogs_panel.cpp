// The color and the font panel, and taking a color from the screen. Windows has dialogs for the first two that hold up
// the app until they are answered: here they run on a thread of their own and float over the app's window, which goes on,
// and what is chosen in them is told at once.
#include "dialogs.h"
#include <commdlg.h>
#include <colordlg.h>
#include <dlgs.h>
#include <windowsx.h>
#include <atomic>
#include <cmath>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "dwrite.lib")

namespace vein::sys {

// ---- What both share

namespace {
/// A dialog on its thread. The app's thread closes it, or gives it something else to show.
struct Panel {
    std::atomic<HWND> dialog = nullptr;
    std::atomic<bool> gone = false; // the app let go of it: nothing more is told
    HWND over = nullptr;
    void close() { gone = true; if (HWND h = dialog) PostMessageW(h, WM_COMMAND, IDCANCEL, 0); }
};
struct ColorPanel : Panel { COLORREF color = 0; std::shared_ptr<ColorPanel> self; };
struct Face { std::string family; float size = 0; bool operator==(const Face &) const = default; };
struct FontPanel : Panel { Face font; Com<IDWriteFactory> dwrite; std::shared_ptr<FontPanel> self; };
}
static const UINT_PTR SETTLED = 0x5645;
static const UINT GIVEN = WM_APP + 0x56;
/// Has it stay above the app's window, which it does not hold up, and in the middle of it.
static void settle(Panel &p, HWND h) {
    if (p.over && IsWindow(p.over)) {
        SetWindowLongPtrW(h, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(p.over));
        RECT in, me;
        MONITORINFO m{};
        m.cbSize = sizeof m;
        if (GetWindowRect(p.over, &in) && GetWindowRect(h, &me) && GetMonitorInfoW(MonitorFromWindow(p.over, MONITOR_DEFAULTTONEAREST), &m)) {
            const RECT &all = m.rcWork;
            const LONG w = me.right - me.left, t = me.bottom - me.top;
            SetWindowPos(h, nullptr, std::max(all.left, std::min(in.left + (in.right - in.left - w) / 2, all.right - w)), std::max(all.top, std::min(in.top + (in.bottom - in.top - t) / 2, all.bottom - t)), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    p.dialog = h;
    if (p.gone) PostMessageW(h, WM_COMMAND, IDCANCEL, 0);
}

// ---- Colors

/// The one that is open. `told` is the last color the app heard, or gave.
static struct { std::shared_ptr<ColorPanel> panel; std::function<void(std::optional<uint32_t>)> to; uint32_t opacity = 0xFF, told = 0; } colors;
static thread_local ColorPanel *choosing;

static uint32_t rgbOf(COLORREF c) { return uint32_t(GetRValue(c)) << 16 | uint32_t(GetGValue(c)) << 8 | GetBValue(c); }
static void tellColor(const std::shared_ptr<ColorPanel> &p, COLORREF c) {
    post([p, rgb = rgbOf(c)] {
        if (p != colors.panel || p->gone || rgb == colors.told) return;
        colors.told = rgb;
        auto to = colors.to;
        to(colors.opacity << 24 | rgb);
    });
}
static UINT_PTR CALLBACK colorHook(HWND h, UINT msg, WPARAM w, LPARAM) {
    switch (msg) {
        case WM_INITDIALOG: settle(*choosing, h); return TRUE;
        case WM_COMMAND:
            // Its three numbers follow whatever was clicked.
            if (HIWORD(w) == EN_CHANGE && (LOWORD(w) == COLOR_RED || LOWORD(w) == COLOR_GREEN || LOWORD(w) == COLOR_BLUE)) SetTimer(h, SETTLED, 30, nullptr);
            return 0;
        case WM_TIMER: {
            if (w != SETTLED) return 0;
            KillTimer(h, SETTLED);
            BOOL a = FALSE, b = FALSE, c = FALSE;
            const UINT red = GetDlgItemInt(h, COLOR_RED, &a, FALSE), green = GetDlgItemInt(h, COLOR_GREEN, &b, FALSE), blue = GetDlgItemInt(h, COLOR_BLUE, &c, FALSE);
            if (a && b && c && red < 256 && green < 256 && blue < 256) tellColor(choosing->self, RGB(red, green, blue));
            return 1;
        }
    }
    return 0;
}
void openColors(uint32_t now, std::function<void(std::optional<uint32_t>)> to) {
    const uint32_t rgb = now & 0xFFFFFF;
    const COLORREF given = RGB(rgb >> 16, rgb >> 8 & 255, rgb & 255);
    colors.to = std::move(to);
    colors.opacity = now >> 24;
    if (colors.panel) {
        // The app says the color it just heard, while the user may be further on already.
        if (rgb == colors.told) return;
        static const UINT SET = RegisterWindowMessageW(SETRGBSTRINGW);
        if (HWND h = colors.panel->dialog) { colors.told = rgb; PostMessageW(h, SET, 0, LPARAM(given)); }
        return;
    }
    if (scripted()) return;
    auto p = std::make_shared<ColorPanel>();
    p->over = owner();
    p->color = given;
    colors.panel = p;
    colors.told = rgb;
    apart([p] {
        static COLORREF own[16];
        static std::once_flag once;
        std::call_once(once, [] { std::fill(std::begin(own), std::end(own), RGB(255, 255, 255)); });
        p->self = p;
        choosing = p.get();
        CHOOSECOLORW c{};
        c.lStructSize = sizeof c;
        c.rgbResult = p->color;
        c.lpCustColors = own;
        c.Flags = CC_ANYCOLOR | CC_FULLOPEN | CC_RGBINIT | CC_ENABLEHOOK;
        c.lpfnHook = colorHook;
        const bool chosen = ChooseColorW(&c);
        p->dialog = nullptr;
        p->self = nullptr;
        // Thought better of, it is as it was before.
        tellColor(p, chosen ? c.rgbResult : p->color);
        post([p] {
            if (p != colors.panel) return;
            colors.panel = nullptr;
            if (auto to = colors.to; !p->gone) to(std::nullopt);
        });
    });
}
void closeColors() { if (auto p = std::exchange(colors.panel, nullptr)) p->close(); }

// ---- Fonts

static struct { std::shared_ptr<FontPanel> panel; std::function<void(const std::string &, float)> to; Face told; } fonts;
static thread_local FontPanel *setting;

/// The dialog counts 72 to an inch of the screen as the system measures it, whichever the window is on.
static int perInch() { HDC dc = GetDC(nullptr); int n = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(nullptr, dc); return n; }
static LOGFONTW logical(IDWriteFactory *dwrite, const Face &f) {
    LOGFONTW l{};
    l.lfHeight = -MulDiv(int(std::lround(f.size * 4)), perInch(), 72 * 4);
    l.lfWeight = FW_NORMAL;
    l.lfCharSet = DEFAULT_CHARSET;
    // The first of a list, or the system's where there is none or it is not on this computer.
    std::wstring family = wide(std::string_view(f.family).substr(0, f.family.find(',')));
    Com<IDWriteFontCollection> all;
    UINT32 at = 0;
    BOOL there = FALSE;
    if (family.empty() || FAILED(dwrite->GetSystemFontCollection(&all)) || FAILED(all->FindFamilyName(family.c_str(), &at, &there)) || !there) family = L"Segoe UI";
    wcsncpy_s(l.lfFaceName, family.c_str(), _TRUNCATE);
    return l;
}
static Face faceOf(IDWriteFactory *dwrite, const LOGFONTW &l) {
    Face f{narrow(l.lfFaceName), std::round(float(std::abs(l.lfHeight)) * 72 / float(perInch()) * 2) / 2};
    // The dialog calls "Segoe UI Semibold" a family; to what draws text it is a weight of one.
    Com<IDWriteGdiInterop> gdi;
    Com<IDWriteFont> font;
    Com<IDWriteFontFamily> family;
    Com<IDWriteLocalizedStrings> names;
    UINT32 at = 0, length = 0;
    BOOL there = FALSE;
    if (FAILED(dwrite->GetGdiInterop(&gdi)) || FAILED(gdi->CreateFontFromLOGFONT(&l, &font)) || FAILED(font->GetFontFamily(&family)) || FAILED(family->GetFamilyNames(&names))) return f;
    if (FAILED(names->FindLocaleName(L"en-us", &at, &there)) || !there) at = 0;
    if (FAILED(names->GetStringLength(at, &length))) return f;
    std::wstring name(length + 1, 0);
    if (FAILED(names->GetString(at, name.data(), length + 1))) return f;
    name.resize(length);
    f.family = narrow(name);
    return f;
}
static void tellFont(const std::shared_ptr<FontPanel> &p, const Face &f) {
    if (f.size <= 0 || f.family.empty()) return;
    post([p, f] {
        if (p != fonts.panel || p->gone || f == fonts.told) return;
        fonts.told = f;
        auto to = fonts.to;
        to(f.family, f.size);
    });
}
static UINT_PTR CALLBACK fontHook(HWND h, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
        case WM_INITDIALOG: settle(*setting, h); return TRUE;
        case GIVEN: {
            std::unique_ptr<LOGFONTW> font(reinterpret_cast<LOGFONTW *>(l));
            SendMessageW(h, WM_CHOOSEFONT_SETLOGFONT, 0, reinterpret_cast<LPARAM>(font.get()));
            return 1;
        }
        case WM_COMMAND:
            // Its lists of families and sizes, by a click or by typing.
            if ((LOWORD(w) == cmb1 || LOWORD(w) == cmb3) && (HIWORD(w) == CBN_SELCHANGE || HIWORD(w) == CBN_EDITCHANGE)) SetTimer(h, SETTLED, 60, nullptr);
            return 0;
        case WM_TIMER: {
            if (w != SETTLED) return 0;
            KillTimer(h, SETTLED);
            LOGFONTW now{};
            SendMessageW(h, WM_CHOOSEFONT_GETLOGFONT, 0, reinterpret_cast<LPARAM>(&now));
            if (*now.lfFaceName && now.lfHeight) tellFont(setting->self, faceOf(setting->dwrite.Get(), now));
            return 1;
        }
    }
    return 0;
}
void openFonts(const std::string &family, float size, std::function<void(const std::string &, float)> to) {
    const Face now{family, size > 0 ? size : 14};
    fonts.to = std::move(to);
    if (fonts.panel) {
        if (now == fonts.told) return;
        // An app that keeps only the size says the family it began with again.
        if (now.size == fonts.told.size && now.family == fonts.panel->font.family) return;
        if (HWND h = fonts.panel->dialog) {
            fonts.told = now;
            auto *l = new LOGFONTW(logical(gfx().dwrite, now));
            if (!PostMessageW(h, GIVEN, 0, reinterpret_cast<LPARAM>(l))) delete l;
        }
        return;
    }
    if (scripted()) return;
    auto p = std::make_shared<FontPanel>();
    p->over = owner();
    p->font = now;
    p->dwrite = gfx().dwrite;
    fonts.panel = p;
    fonts.told = now;
    apart([p] {
        p->self = p;
        setting = p.get();
        LOGFONTW l = logical(p->dwrite.Get(), p->font);
        CHOOSEFONTW c{};
        c.lStructSize = sizeof c;
        c.lpLogFont = &l;
        c.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOVERTFONTS | CF_NOSCRIPTSEL | CF_ENABLEHOOK;
        c.lpfnHook = fontHook;
        const bool chosen = ChooseFontW(&c);
        p->dialog = nullptr;
        p->self = nullptr;
        tellFont(p, chosen ? faceOf(p->dwrite.Get(), l) : p->font);
        post([p] {
            if (p != fonts.panel) return;
            fonts.panel = nullptr;
            if (auto to = fonts.to; !p->gone) to({}, 0);
        });
    });
}
void closeFonts() { if (auto p = std::exchange(fonts.panel, nullptr)) p->close(); }

// ---- A color from the screen

namespace {
/// A still picture of all screens over them, with a glass beside the pointer. A click takes the color, Escape and the other
/// button do not; the arrow keys go by single pixels.
class Glass {
public:
    explicit Glass(HWND over) : over(over) {}
    std::optional<uint32_t> run() {
        all = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0};
        const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        all.right = all.left + w; all.bottom = all.top + h;
        BITMAPINFO i{};
        i.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        HDC screen = GetDC(nullptr);
        picture = CreateCompatibleDC(screen);
        HBITMAP bits = CreateDIBSection(screen, &i, DIB_RGB_COLORS, reinterpret_cast<void **>(&pixels), nullptr, 0);
        HGDIOBJ was = bits ? SelectObject(picture, bits) : nullptr;
        const bool taken = bits && BitBlt(picture, 0, 0, w, h, screen, all.left, all.top, SRCCOPY | CAPTUREBLT);
        ReleaseDC(nullptr, screen);
        GdiFlush();
        if (taken) {
            static const ATOM kind = [] {
                WNDCLASSEXW c{sizeof c};
                c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"VeinGlass";
                c.hCursor = LoadCursorW(nullptr, IDC_CROSS);
                return RegisterClassExW(&c);
            }();
            (void)kind;
            window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"VeinGlass", L"", WS_POPUP, all.left, all.top, w, h, over, nullptr, GetModuleHandleW(nullptr), this);
            if (window) {
                GetCursorPos(&at);
                ShowWindow(window, SW_SHOW);
                SetForegroundWindow(window);
                SetFocus(window);
                MSG m;
                while (window && GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
            }
        }
        if (was) SelectObject(picture, was);
        if (bits) DeleteObject(bits);
        DeleteDC(picture);
        return color;
    }

private:
    static const int ACROSS = 15; // pixels under the glass
    HWND over, window = nullptr;
    HDC picture = nullptr;
    uint32_t *pixels = nullptr;
    RECT all{};
    POINT at{};
    bool down = false;
    std::optional<uint32_t> color;

    uint32_t under() const {
        const LONG w = all.right - all.left, x = std::clamp(at.x - all.left, 0l, w - 1), y = std::clamp(at.y - all.top, 0l, all.bottom - all.top - 1);
        return pixels[size_t(y) * size_t(w) + size_t(x)] & 0xFFFFFF;
    }
    /// The glass in the window: right below the pointer, or on the other side where the screen ends.
    RECT place(int &each) const {
        HMONITOR on = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
        MONITORINFO m{};
        m.cbSize = sizeof m;
        GetMonitorInfoW(on, &m);
        UINT dpi = GetDpiForWindow(window);
        each = std::max(MulDiv(9, int(dpi), 96), 1);
        const int w = ACROSS * each + 2, h = w + MulDiv(24, int(dpi), 96), away = MulDiv(20, int(dpi), 96);
        const LONG x = at.x + away + w > m.rcMonitor.right ? at.x - away - w : at.x + away, y = at.y + away + h > m.rcMonitor.bottom ? at.y - away - h : at.y + away;
        return {x - all.left, y - all.top, x - all.left + w, y - all.top + h};
    }
    void moved() {
        int each;
        RECT before = place(each);
        GetCursorPos(&at);
        RECT now = place(each);
        InvalidateRect(window, &before, FALSE);
        InvalidateRect(window, &now, FALSE);
    }
    void paint() {
        PAINTSTRUCT p;
        HDC dc = BeginPaint(window, &p);
        const RECT &r = p.rcPaint;
        const int w = r.right - r.left, h = r.bottom - r.top;
        // Put together out of sight, so that nothing flickers.
        HDC room = CreateCompatibleDC(dc);
        HBITMAP bits = CreateCompatibleBitmap(dc, std::max(w, 1), std::max(h, 1));
        HGDIOBJ was = SelectObject(room, bits);
        SetViewportOrgEx(room, -r.left, -r.top, nullptr);
        BitBlt(room, r.left, r.top, w, h, picture, r.left, r.top, SRCCOPY);
        int each;
        const RECT g = place(each);
        FillRect(room, &g, GetSysColorBrush(COLOR_WINDOW));
        SetStretchBltMode(room, COLORONCOLOR);
        const int half = ACROSS / 2, wide_ = ACROSS * each;
        StretchBlt(room, g.left + 1, g.top + 1, wide_, wide_, picture, at.x - all.left - half, at.y - all.top - half, ACROSS, ACROSS, SRCCOPY);
        FrameRect(room, &g, GetSysColorBrush(COLOR_WINDOWFRAME));
        RECT one{g.left + 1 + half * each, g.top + 1 + half * each, g.left + 1 + (half + 1) * each, g.top + 1 + (half + 1) * each};
        FrameRect(room, &one, HBRUSH(GetStockObject(WHITE_BRUSH)));
        InflateRect(&one, 1, 1);
        FrameRect(room, &one, HBRUSH(GetStockObject(BLACK_BRUSH)));
        wchar_t words[8];
        swprintf_s(words, L"#%06X", under());
        RECT low{g.left, g.top + 1 + wide_, g.right, g.bottom};
        HFONT font = CreateFontW(-MulDiv(12, int(GetDpiForWindow(window)), 96), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
        HGDIOBJ before = SelectObject(room, font);
        SetBkMode(room, TRANSPARENT);
        SetTextColor(room, GetSysColor(COLOR_WINDOWTEXT));
        DrawTextW(room, words, -1, &low, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(room, before);
        DeleteObject(font);
        SetViewportOrgEx(room, 0, 0, nullptr);
        BitBlt(dc, r.left, r.top, w, h, room, 0, 0, SRCCOPY);
        SelectObject(room, was);
        DeleteObject(bits);
        DeleteDC(room);
        EndPaint(window, &p);
    }
    void end(bool take) {
        if (!window) return;
        if (take) color = 0xFF000000u | under();
        HWND h = std::exchange(window, nullptr);
        DestroyWindow(h);
        PostMessageW(nullptr, WM_NULL, 0, 0); // the loop looks again
    }
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams));
        auto *me = reinterpret_cast<Glass *>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (me && me->window == h) switch (msg) {
            case WM_MOUSEMOVE: me->moved(); return 0;
            case WM_LBUTTONDOWN: me->down = true; SetCapture(h); return 0;
            case WM_LBUTTONUP: if (me->down) { me->moved(); me->end(true); } return 0;
            case WM_RBUTTONUP: me->end(false); return 0;
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: me->paint(); return 0;
            case WM_DISPLAYCHANGE: me->end(false); return 0;
            case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) { me->end(false); return 0; } break;
            case WM_CLOSE: me->end(false); return 0;
            case WM_DPICHANGED: return 0; // it lies over screens of every scale, pixel for pixel
            case WM_KEYDOWN: {
                POINT p;
                GetCursorPos(&p);
                switch (w) {
                    case VK_ESCAPE: me->end(false); return 0;
                    case VK_RETURN: case VK_SPACE: me->end(true); return 0;
                    case VK_LEFT: p.x--; break;
                    case VK_RIGHT: p.x++; break;
                    case VK_UP: p.y--; break;
                    case VK_DOWN: p.y++; break;
                    default: return 0;
                }
                SetCursorPos(p.x, p.y);
                return 0;
            }
        }
        return DefWindowProcW(h, msg, w, l);
    }
};
}

VEIN_LOAD {
    // Closed by the user, a panel stays closed until the view that describes it went and came again.
    onSource("color panel", [](uint32_t slot, Reader r) -> Stop {
        static bool described;
        const uint32_t now = argb(r.color());
        if (r.flag()) notYet("the opacity in the color panel");
        if (!described || colors.panel) openColors(now, [slot](std::optional<uint32_t> c) {
            Bytes b;
            if (c) b.u32(*c);
            emit(slot, 3307, c ? 0 : 1, b);
        });
        described = true;
        return claim("color panel", [] { described = false; closeColors(); });
    });
    onSource("font panel", [](uint32_t slot, Reader r) -> Stop {
        static bool described;
        const std::string family(r.str());
        const float size = r.f32();
        if (!described || fonts.panel) openFonts(family, size, [slot](const std::string &family, float size) { emit(slot, 3308, size, family); });
        described = true;
        return claim("font panel", [] { described = false; closeFonts(); });
    });
    onCall("color sample", [](uint32_t request, Reader) {
        if (scripted()) { reply(request, 1); return; }
        ask([request](HWND over) {
            auto c = Glass(over).run();
            Bytes b;
            if (c) b.u32(*c);
            answer(request, c ? 0 : 1, std::move(b.b));
        });
    });
}
}
