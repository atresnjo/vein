// Adapted from other work and changed; see THIRD_PARTY.md.
//
// Windows: the app's first one, whose content reaches under a title bar of its own, and those a view opens. Each draws
// into a swap chain that DirectComposition shows, with a layer above for what other devices draw.
#include "core.h"
#include <d2d1_1helper.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <shobjidl_core.h>
#include <windowsx.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "advapi32.lib")

namespace vein {

static const wchar_t CLASS[] = L"VeinWindow";
static const float BUTTON = 46;
static std::vector<Window *> all;   // the app's first one first
static std::vector<Win *> ours;
static Win *mainOne;
static std::unordered_map<uint64_t, uint32_t> mainLimits; // facet 470, by node

const std::vector<Window *> &windows() { return all; }
Win *mainWindow() { return mainOne; }
Win *winOf(HWND h) { for (Win *w : ours) if (w->window == h) return w; return nullptr; }
Window *Window::of(HWND h) { return winOf(h); }
Win *hostWin(Win *w) { while (w && w->floats) w = w->below; return w; }
Window *hostOf(Window *w) { return hostWin(static_cast<Win *>(w)); }
Window *front() {
    if (Win *w = hostWin(winOf(GetForegroundWindow()))) return w;
    for (Win *w : ours) if (w->key) if (Win *h = hostWin(w)) return h;
    for (Win *w : ours) if (!w->floats) return w;
    return nullptr;
}
/// The keyboard is with it or with one of its panels, so it looks like the one in front.
static bool inFront(Win &w) { return std::any_of(ours.begin(), ours.end(), [&](Win *one) { return one->key && hostWin(one) == &w; }); }
void redrawAll() { for (Win *w : ours) { w->dirty = false; w->redraw(); } }

// ---- Drawing

bool Win::render() {
    if (visible && hooks().drawing) hooks().drawing(*this);
    dirty = false;
    if (!visible || IsIconic(window) || pixels.cx <= 0 || pixels.cy <= 0) { painter.rest(); return false; }
    if (!painter.draw()) return false;
    windowDrew(*this);
    return true;
}
bool drawWindows() {
    bool any = false;
    auto now = ours;
    for (Win *w : now) if (w->dirty && std::find(ours.begin(), ours.end(), w) != ours.end()) any = w->render() || any;
    return any;
}

Rect Win::strip() const { return {size().w - 3 * BUTTON, 0, 3 * BUTTON, titleBar()}; }
/// The three buttons, as Windows draws them.
void Win::drawButtons(Draw &d) {
    static Com<IDWriteTextFormat> font;
    if (!font) {
        gfx().dwrite->CreateTextFormat(L"Segoe Fluent Icons", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10, L"", &font);
        if (!font) return;
        font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    const bool night = dark();
    const int which[3] = {HTMINBUTTON, HTMAXBUTTON, HTCLOSE};
    const wchar_t *glyph[3] = {L"\uE921", IsZoomed(window) ? L"\uE923" : L"\uE922", L"\uE8BB"};
    const uint32_t off[3] = {8, 16, 32};
    float x = size().w - 3 * BUTTON;
    for (int i = 0; i < 3; i++, x += BUTTON) {
        D2D1_RECT_F r{x, 0, x + BUTTON, titleBar()};
        const bool can = !(cannot & off[i]) && !(i == 1 && cannot & 1);
        const bool hot = can && over == which[i] && (!held || held == which[i]), down = hot && held == which[i];
        D2D1_COLOR_F ink = night ? D2D1::ColorF(0xFFFFFF) : D2D1::ColorF(0x000000, 0.9f);
        if (!can) ink.a = 0.36f; else if (!hot && !inFront(*this)) ink.a = 0.5f;
        if (hot && i == 2) { d.dc->FillRectangle(r, brush(D2D1::ColorF(0xC42B1C, down ? 0.9f : 1))); ink = D2D1::ColorF(0xFFFFFF, down ? 0.7f : 1); }
        else if (hot) d.dc->FillRectangle(r, brush(night ? D2D1::ColorF(0xFFFFFF, down ? 0.04f : 0.06f) : D2D1::ColorF(0, down ? 0.024f : 0.037f)));
        d.dc->DrawTextW(glyph[i], 1, font.Get(), r, brush(ink));
    }
}

// ---- The frame around the content

static UINT dpiOf(const Win &w) { return UINT(std::lround(w.dots * 96)); }
static int edge(const Win &w) { return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpiOf(w)) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpiOf(w)); }
static int line(const Win &w) {
    // One of a fixed size without a title bar has no frame at all.
    if (w.bare && w.cannot & 1) return 0;
    UINT n = 0;
    return SUCCEEDED(DwmGetWindowAttribute(w.window, DWMWA_VISIBLE_FRAME_BORDER_THICKNESS, &n, sizeof n)) ? int(n) : 1;
}
/// The whole window's size for a content of `s` points.
static SIZE outer(const Win &w, Size s) {
    RECT r{0, 0, LONG(std::lround(s.w * w.dots)), LONG(std::lround((s.h + w.above()) * w.dots))};
    if (w.full) return {r.right, r.bottom};
    const LONG style = GetWindowLongW(w.window, GWL_STYLE), ex = GetWindowLongW(w.window, GWL_EXSTYLE);
    AdjustWindowRectExForDpi(&r, style, FALSE, ex, dpiOf(w));
    if (w.bare || w.ownBar) r.top = -line(w);
    return {r.right - r.left, r.bottom - r.top};
}
static void sizeTo(Win &w, Size s) {
    SIZE o = outer(w, s);
    SetWindowPos(w.window, nullptr, 0, 0, o.cx, o.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
/// Without a shadow, or clear, a window without the system's title bar is only what the app draws: no border, no round corners.
static void outlined(Win &w) {
    const bool plain = (w.flat || (w.seeing > 0 && !w.glass)) && (w.bare || w.ownBar);
    const DWORD frame = plain ? DWMNCRP_DISABLED : DWMNCRP_USEWINDOWSTYLE, corners = plain ? DWMWCP_DONOTROUND : DWMWCP_DEFAULT;
    DwmSetWindowAttribute(w.window, DWMWA_NCRENDERING_POLICY, &frame, sizeof frame);
    DwmSetWindowAttribute(w.window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof corners);
    if (w.flat && !plain) notYet("a window with the system's title bar and without its shadow");
}
/// Maximized and with the frame under all of it, a window would show the system's buttons below ours. Otherwise it keeps the
/// style: screen readers find the buttons by it.
static bool mayShowOther(const Win &w) { return w.ownBar && IsZoomed(w.window) && (w.seeing > 0 || w.glass); }
static void style(Win &w) {
    if (w.full) return;
    LONG_PTR s = WS_CLIPCHILDREN | (w.bare ? WS_POPUP : WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU);
    if (mayShowOther(w)) s &= ~LONG_PTR(WS_SYSMENU);
    if (!(w.cannot & 1)) s |= WS_THICKFRAME;
    if (!(w.cannot & 8)) s |= WS_MINIMIZEBOX;
    if (!(w.cannot & 17)) s |= WS_MAXIMIZEBOX;
    LONG_PTR ex = WS_EX_NOREDIRECTIONBITMAP;
    if (w.level == 1 || w.level == 2 || w.cannot & 4) ex |= WS_EX_TOPMOST;
    if (w.cannot & 4) ex |= WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (w.sheer < 1) ex |= WS_EX_LAYERED;
    const LONG_PTR keep = GetWindowLongPtrW(w.window, GWL_STYLE) & (WS_VISIBLE | WS_MAXIMIZE | WS_MINIMIZE);
    s |= keep;
    if (s != GetWindowLongPtrW(w.window, GWL_STYLE)) SetWindowLongPtrW(w.window, GWL_STYLE, s);
    if (ex != (GetWindowLongPtrW(w.window, GWL_EXSTYLE) & ~WS_EX_WINDOWEDGE)) SetWindowLongPtrW(w.window, GWL_EXSTYLE, ex);
    if (w.sheer < 1) SetLayeredWindowAttributes(w.window, 0, BYTE(std::lround(w.sheer * 255)), LWA_ALPHA);
    outlined(w);
    EnableMenuItem(GetSystemMenu(w.window, FALSE), SC_CLOSE, MF_BYCOMMAND | (w.cannot & 32 ? MF_GRAYED : MF_ENABLED));
    HWND after = ex & WS_EX_TOPMOST ? HWND_TOPMOST : w.level == 3 ? HWND_BOTTOM : HWND_NOTOPMOST;
    SetWindowPos(w.window, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    w.redraw();
}
/// Mica for a window and its sidebar, acrylic for what comes and goes. The system draws it wherever the picture of the window
/// is clear and the frame reaches under it.
static void backdrop(Win &w) {
    const DWORD kind = w.behind != DWMSBT_NONE ? w.behind : w.viewed ? DWMSBT_MAINWINDOW : DWMSBT_NONE;
    const bool there = SUCCEEDED(DwmSetWindowAttribute(w.window, DWMWA_SYSTEMBACKDROP_TYPE, &kind, sizeof kind)) && kind != DWMSBT_NONE;
    const MARGINS m = there ? MARGINS{-1, -1, -1, -1} : MARGINS{0, 0, 0, 0};
    DwmExtendFrameIntoClientArea(w.window, &m);
    if (there != w.glass) { w.glass = there; w.redraw(); }
}
void Win::showBackdrop() {
    // Clear on purpose, it would fill up with it.
    if (viewed || seeing > 0) return;
    viewed = true;
    backdrop(*this);
    style(*this);
}
static void follow(Win &w) {
    BOOL on = dark();
    DwmSetWindowAttribute(w.window, DWMWA_USE_IMMERSIVE_DARK_MODE, &on, sizeof on);
}
void titleBarsFollow() { for (Win *w : ours) follow(*w); }
/// The menu of the window, at a point of the screen. Without the style for it the system opens none, and neither for a title
/// bar that is the app's own.
static void systemMenu(Win &w, POINT at) {
    HMENU all = GetSystemMenu(w.window, FALSE);
    if (!all) return;
    const bool zoomed = IsZoomed(w.window), fixed = w.cannot & 1;
    const auto may = [&](UINT id, bool on) { EnableMenuItem(all, id, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED)); };
    may(SC_RESTORE, zoomed);
    may(SC_MOVE, !zoomed && !(w.cannot & 64));
    may(SC_SIZE, !zoomed && !fixed);
    may(SC_MINIMIZE, !(w.cannot & 8));
    may(SC_MAXIMIZE, !zoomed && !(w.cannot & 17));
    may(SC_CLOSE, !(w.cannot & 32));
    SetMenuDefaultItem(all, SC_CLOSE, FALSE);
    const UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    if (const UINT id = TrackPopupMenuEx(all, side | TPM_RIGHTBUTTON | TPM_RETURNCMD, at.x, at.y, w.window, nullptr)) PostMessageW(w.window, WM_SYSCOMMAND, id, 0);
}
static int buttonAt(const Win &w, Point p) {
    if (!w.buttons() || p.y < 0 || p.y >= w.titleBar()) return 0;
    float x = p.x - (w.size().w - 3 * BUTTON);
    if (x < 0 || x >= 3 * BUTTON) return 0;
    return x < BUTTON ? HTMINBUTTON : x < 2 * BUTTON ? HTMAXBUTTON : HTCLOSE;
}
static Point pointIn(const Win &w, LPARAM screen) {
    POINT p{GET_X_LPARAM(screen), GET_Y_LPARAM(screen)};
    ScreenToClient(w.window, &p);
    return {p.x / w.dots, p.y / w.dots};
}
/// Where the bar and its buttons are, for a screen reader: Windows would say where its own would have been.
static LRESULT titleBarInfo(Win &w, WPARAM wp, LPARAM lp) {
    LRESULT said = DefWindowProcW(w.window, WM_GETTITLEBARINFOEX, wp, lp);
    if (!w.buttons()) return said;
    auto &info = *reinterpret_cast<TITLEBARINFOEX *>(lp);
    auto place = [&](float l, float r) {
        RECT at{LONG(std::lround(l * w.dots)), 0, LONG(std::lround(r * w.dots)), LONG(std::lround(w.titleBar() * w.dots))};
        MapWindowPoints(w.window, nullptr, reinterpret_cast<POINT *>(&at), 2);
        return at;
    };
    const float x = w.size().w - 3 * BUTTON;
    info.rcTitleBar = info.rgrect[0] = place(0, w.size().w);
    const struct { int which; uint32_t off; } all[3] = {{2, 8}, {3, 17}, {5, 32}};
    for (int i = 0; i < 3; i++) {
        info.rgrect[all[i].which] = place(x + float(i) * BUTTON, x + float(i + 1) * BUTTON);
        info.rgstate[all[i].which] = w.cannot & all[i].off ? STATE_SYSTEM_UNAVAILABLE : 0;
    }
    return said;
}
static LRESULT hitTest(Win &w, WPARAM wp, LPARAM lp) {
    LRESULT h = DefWindowProcW(w.window, WM_NCHITTEST, wp, lp);
    if (h != HTCLIENT || w.full) return h;
    Point p = pointIn(w, lp);
    if ((w.bare || w.ownBar) && !(w.cannot & 1) && !IsZoomed(w.window)) {
        // The top edge is content here, so its part of the frame is said by hand.
        const float e = edge(w) / w.dots;
        if (p.y < e) return p.x < 2 * e ? HTTOPLEFT : p.x >= w.size().w - 2 * e ? HTTOPRIGHT : HTTOP;
    }
    if (int b = buttonAt(w, p)) return b;
    return !(w.cannot & 64) && dragsWindow(w, p) ? HTCAPTION : HTCLIENT;
}
static LRESULT frameSize(Win &w, WPARAM wp, LPARAM lp) {
    if (!wp || (!w.bare && !w.ownBar) || w.full) return w.full && wp ? 0 : DefWindowProcW(w.window, WM_NCCALCSIZE, wp, lp);
    auto &r = reinterpret_cast<NCCALCSIZE_PARAMS *>(lp)->rgrc[0];
    const LONG top = r.top;
    LRESULT said = DefWindowProcW(w.window, WM_NCCALCSIZE, wp, lp);
    if (said) return said;
    const bool zoomed = IsZoomed(w.window);
    r.top = top + (zoomed ? edge(w) : line(w));
    if (!zoomed) return 0;
    // A window over the whole screen would keep a taskbar that hides itself from coming back.
    MONITORINFO m{sizeof m};
    APPBARDATA bar{sizeof bar};
    if (SHAppBarMessage(ABM_GETSTATE, &bar) & ABS_AUTOHIDE && GetMonitorInfoW(MonitorFromWindow(w.window, MONITOR_DEFAULTTONEAREST), &m)) {
        for (UINT side : {ABE_LEFT, ABE_TOP, ABE_RIGHT, ABE_BOTTOM}) {
            APPBARDATA one{sizeof one};
            one.uEdge = side; one.rc = m.rcMonitor;
            if (!SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &one)) continue;
            if (side == ABE_LEFT) r.left++; else if (side == ABE_TOP) r.top++; else if (side == ABE_RIGHT) r.right--; else r.bottom--;
            break;
        }
    }
    return 0;
}
static void fullScreen(Win &w, bool on) {
    if (w.full == on) return;
    if (on) {
        MONITORINFO m{sizeof m};
        GetWindowPlacement(w.window, &w.before);
        if (!GetMonitorInfoW(MonitorFromWindow(w.window, MONITOR_DEFAULTTONEAREST), &m)) return;
        w.beforeStyle = GetWindowLongPtrW(w.window, GWL_STYLE);
        w.full = true;
        SetWindowLongPtrW(w.window, GWL_STYLE, (w.beforeStyle & ~(WS_CAPTION | WS_THICKFRAME | WS_MAXIMIZE | WS_SYSMENU)) | WS_POPUP);
        SetWindowPos(w.window, HWND_TOP, m.rcMonitor.left, m.rcMonitor.top, m.rcMonitor.right - m.rcMonitor.left, m.rcMonitor.bottom - m.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        w.full = false;
        // One that filled the screen's free part does so again by its placement, which does nothing where it seems to already.
        SetWindowLongPtrW(w.window, GWL_STYLE, w.beforeStyle & ~LONG_PTR(WS_MAXIMIZE));
        SetWindowPlacement(w.window, &w.before);
        SetWindowPos(w.window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        style(w);
    }
    w.over = w.held = 0;
    w.lay();
    if (w.main) environmentChanged();
    w.redraw();
}

// ---- Places, kept in a file beside the app's own

static std::wstring placesFile() { return dataFolder() + L"\\vein-windows.ini"; }
static void keepPlace(Win &w) {
    if (scripted() || w.name.empty()) return;
    WINDOWPLACEMENT p{sizeof p};
    if (w.full) p = w.before; else if (!GetWindowPlacement(w.window, &p)) return;
    RECT r = p.rcNormalPosition;
    // The toolbar comes again after the window did, and brings its height.
    r.bottom -= std::lround(w.above() * w.dots);
    wchar_t line[96];
    swprintf_s(line, L"%ld %ld %ld %ld %d %u", r.left, r.top, r.right, r.bottom, p.showCmd == SW_SHOWMAXIMIZED || p.flags & WPF_RESTORETOMAXIMIZED, dpiOf(w));
    CreateDirectoryW(dataFolder().c_str(), nullptr);
    WritePrivateProfileStringW(L"windows", wide(w.name).c_str(), line, placesFile().c_str());
}
static bool takePlace(Win &w, bool &zoomed) {
    wchar_t line[96];
    if (scripted() || w.name.empty() || !GetPrivateProfileStringW(L"windows", wide(w.name).c_str(), L"", line, 96, placesFile().c_str())) return false;
    WINDOWPLACEMENT p{sizeof p};
    RECT &r = p.rcNormalPosition;
    int big = 0;
    UINT dpi = 0;
    if (swscanf_s(line, L"%ld %ld %ld %ld %d %u", &r.left, &r.top, &r.right, &r.bottom, &big, &dpi) < 5 || r.right <= r.left || r.bottom <= r.top) return false;
    // Only where a screen still is. `SetWindowPlacement` brings it back into one.
    p.showCmd = SW_HIDE;
    zoomed = big && !(w.cannot & 17);
    if (w.cannot & 1) { RECT now; GetWindowRect(w.window, &now); r.right = r.left + now.right - now.left; r.bottom = r.top + now.bottom - now.top; }
    const UINT was = GetDpiForWindow(w.window);
    if (!SetWindowPlacement(w.window, &p)) return false;
    // On a screen of another scale Windows changed its size on the way there, and the size was kept in that screen's pixels. Where
    // the user chose another scale since, it keeps its size in points.
    const UINT now = GetDpiForWindow(w.window);
    if (now == was && (!dpi || dpi == now)) return true;
    if (!(w.cannot & 1) && dpi) { r.right = r.left + MulDiv(r.right - r.left, now, dpi); r.bottom = r.top + MulDiv(r.bottom - r.top, now, dpi); }
    else if (w.cannot & 1) { RECT is; GetWindowRect(w.window, &is); r.right = r.left + is.right - is.left; r.bottom = r.top + is.bottom - is.top; }
    return SetWindowPlacement(w.window, &p);
}
static void center(Win &w) {
    MONITORINFO m{sizeof m};
    RECT r;
    if (!GetWindowRect(w.window, &r) || !GetMonitorInfoW(MonitorFromWindow(w.window, MONITOR_DEFAULTTONEAREST), &m)) return;
    const RECT &a = m.rcWork;
    LONG x = std::max(a.left, a.left + (a.right - a.left - (r.right - r.left)) / 2), y = std::max(a.top, a.top + (a.bottom - a.top - (r.bottom - r.top)) / 2);
    SetWindowPos(w.window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// ---- Sizes

void Win::resized() {
    RECT r;
    GetClientRect(window, &r);
    pixels = {r.right, r.bottom};
    lay();
}
void Win::lay() {
    const Size s = size();
    content->setFrame({0, 0, s.w, s.h}, false);
    if (tools) tools->setFrame({0, 0, s.w, ownBar ? titleBar() : toolsHeight}, false);
    if (page) page->setFrame({0, above(), s.w, std::max(s.h - above(), 0.f)}, false);
}
static void tellSize(Win &w);
void Win::setToolbar(Node *to, float height) {
    if (!to) height = 0;
    if (to == tools && height == toolsHeight) return;
    if (tools && to != tools) putIn(tools, nullptr);
    if (to && to != tools) {
        putIn(to, content);
        // Above what Blood put there, and below what floats over all of it.
        auto &all = content->children;
        all.erase(std::remove(all.begin(), all.end(), to), all.end());
        all.insert(std::find_if(all.begin(), all.end(), [&](Node *c) { return !c->slot && c != page; }), to);
    }
    const bool grows = page && visible && !full && !IsZoomed(window) && !IsIconic(window);
    const Size s{size().w, size().h - above()};
    tools = to;
    toolsHeight = height;
    if (grows) sizeTo(*this, s);
    lay();
    redraw();
    if (main) environmentChanged(); else if (page) tellSize(*this);
}
static float userTextScale; // 0 before it was read
static float readTextScale() {
    DWORD percent = 100, size = sizeof percent;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Accessibility", L"TextScaleFactor", RRF_RT_REG_DWORD, nullptr, &percent, &size);
    return userTextScale = std::clamp(percent, 50ul, 400ul) / 100.f;
}
float textScale() { return userTextScale > 0 ? userTextScale : readTextScale(); }
std::string environment() {
    Bytes b;
    Win *w = mainOne;
    Size s = w ? w->size() : Size{};
    const uint64_t ms = nowMs();
    b.f32(s.w); b.f32(s.h);
    b.f32(0); b.f32(w ? w->titleBar() : 0); b.f32(w ? w->titleButtons() : 0); b.f32(0);
    b.u32(dark()); b.u32(3);
    b.u32(uint32_t(ms)); b.u32(uint32_t(ms >> 32));
    b.u32(uint32_t(zoneMinutes()));
    b.f32(readTextScale());
    b.u32(runsRightToLeft());
    static const uint32_t emoji = [] {
        // The newest version the system's font draws, by one that came with each.
        Com<IDWriteFontCollection> fonts;
        Com<IDWriteFontFamily> family;
        Com<IDWriteFont> font;
        UINT32 at = 0;
        BOOL there = FALSE;
        if (FAILED(gfx().dwrite->GetSystemFontCollection(&fonts)) || FAILED(fonts->FindFamilyName(L"Segoe UI Emoji", &at, &there)) || !there || FAILED(fonts->GetFontFamily(at, &family))
            || FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font))) return 1400u;
        for (auto [c, version] : {std::pair{0x1FAEAu, 1700u}, {0x1FAE9u, 1600u}, {0x1FAE8u, 1501u}, {0x1FAE0u, 1400u}}) {
            BOOL has = FALSE;
            if (SUCCEEDED(font->HasCharacter(c, &has)) && has) return version;
        }
        return 1300u;
    }();
    b.u32(emoji);
    b.u32(speaks());
    return b.b;
}

// ---- Windows of views

/// What Blood puts in the tree for a window; the content is a tree of its own.
class WindowNode final : public Node {
public:
    Win *win;
    bool opened = false;
    /// It is in its window for whoever asks: the focus, menus and looks go by that.
    explicit WindowNode(Win *w) : win(w) { host = w; }
    Node *inside() override { return win ? win->page : this; }
    /// The page draws it; the window keeps its own shape and shadow.
    void setPaint(const VeinPaint &p) override {
        paint = p;
        VeinPaint on = p;
        on.flags = 0;
        if (win) win->page->setPaint(on);
    }
    void setFrame(Rect r, bool) override;
    void gone() override;
    /// It closes once its content has left.
    bool leaves() override {
        if (!win || !win->visible || !hooks().leaves || !hooks().leaves(*this)) return false;
        win->slot = 0;
        win->cannot |= 32;
        return true;
    }
};
static std::vector<WindowNode *> fresh;

static Win *make(bool first) {
    auto *w = new Win;
    w->main = first;
    w->ownBar = first;
    w->content = new Node;
    w->content->host = w;
    ours.push_back(w);
    all.push_back(w);
    HINSTANCE app = GetModuleHandleW(nullptr);
    // Windows asks things of it before the call returns, so it is found by its handle from the first one on.
    HWND h = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, CLASS, L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, app, w);
    if (!h) die("no window: %s", std::to_string(GetLastError()).c_str());
    follow(*w);
    return w;
}
static void destroy(Win *w) {
    if (hooks().closing) hooks().closing(*w);
    // Windows takes away what a window owns: its panels are without one from here on, until their parts close them.
    for (Win *one : std::vector<Win *>(ours)) if (one->below == w) {
        one->below = nullptr;
        one->visible = false;
        cancelPointer(one);
        one->painter.rest();
        one->painter.drop();
        if (one->window) DestroyWindow(one->window);
    }
    if (!w->floats) keepPlace(*w);
    cancelPointer(w);
    w->visible = false;
    // The page of a WindowNode goes with its node; the window's visuals are taken out by the nodes themselves.
    w->painter.rest();
    w->painter.drop();
    ours.erase(std::remove(ours.begin(), ours.end(), w), ours.end());
    all.erase(std::remove(all.begin(), all.end(), static_cast<Window *>(w)), all.end());
    if (HWND h = std::exchange(w->window, nullptr)) DestroyWindow(h);
    if (mainOne == w) mainOne = nullptr;
    lifeLooks();
}
void WindowNode::gone() {
    fresh.erase(std::remove(fresh.begin(), fresh.end(), this), fresh.end());
    Win *w = std::exchange(win, nullptr);
    host = nullptr;
    w->content->host = nullptr;
    destroy(w);
    // What Blood put in it left before.
    putIn(w->page, nullptr);
    putAway(w->content);
    // Not while operations are applied or a message of it is handled, and only after what hears of the end.
    whenIdle([w] {
        delete w;
        for (Win *one : ours) if (one->visible && !one->floats) return;
        if (!hooks().keepsRunning || !hooks().keepsRunning()) maybeQuit();
    });
}
void WindowNode::setFrame(Rect r, bool) {
    frame = r;
    if (!win || !opened) return;
    if (std::abs(r.w - win->said.w) < 0.5f && std::abs(r.h - win->said.h) < 0.5f) return;
    if (IsZoomed(win->window) || win->full) return; // it keeps the screen's
    win->said = {r.w, r.h};
    sizeTo(*win, win->said);
}
static void tellSize(Win &w) {
    if (!w.slot) return;
    Size s{w.size().w, w.size().h - w.above()};
    if (std::abs(s.w - w.said.w) < 0.5f && std::abs(s.h - w.said.h) < 0.5f) return;
    w.said = s;
    Bytes b;
    b.f32(s.w); b.f32(s.h);
    emit(w.slot, 12, 0, b);
}
static void show(Win &w, bool activate) {
    if (w.visible) return;
    w.visible = true;
    w.resized();
    w.render();
    int how = w.wasPlaced ? SW_SHOWMAXIMIZED : activate ? SW_SHOWNORMAL : SW_SHOWNOACTIVATE;
    w.wasPlaced = false;
    if (scripted()) { SetWindowPos(w.window, nullptr, -32000, -32000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); how = SW_SHOWNOACTIVATE; }
    ShowWindow(w.window, how);
    if (activate && !scripted()) SetForegroundWindow(w.window);
}
void windowsCommitted() {
    auto now = std::move(fresh);
    fresh.clear();
    for (WindowNode *n : now) {
        Win &w = *n->win;
        n->opened = true;
        style(w);
        const RECT *last = nullptr;
        static RECT before;
        for (Win *one : ours) if (one != &w && one->visible && !one->floats && !IsIconic(one->window) && GetWindowRect(one->window, &before)) last = &before;
        w.dots = GetDpiForWindow(w.window) / 96.f;
        sizeTo(w, w.said);
        if (!takePlace(w, w.wasPlaced) && last) {
            const int step = int(std::lround(28 * w.dots));
            SetWindowPos(w.window, nullptr, last->left + step, last->top + step, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        show(w, !(w.cannot & 4));
        tellSize(w);
    }
}

// ---- Panels

/// By Windows' own driver without a card, which does not always say that it is software.
static bool drawnBySoftware() {
    static uint32_t of;
    static bool is;
    if (std::exchange(of, gfx().generation) == gfx().generation) return is;
    Com<IDXGIAdapter> a;
    Com<IDXGIAdapter1> one;
    DXGI_ADAPTER_DESC1 d{};
    return is = SUCCEEDED(gfx().dxgi->GetAdapter(&a)) && SUCCEEDED(a.As(&one)) && SUCCEEDED(one->GetDesc1(&d)) && (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE || (d.VendorId == 0x1414 && d.DeviceId == 0x8C));
}
Window *openPanel(Window *over, bool aside, bool frosted) {
    auto *w = new Win;
    w->floats = true;
    w->aside = aside;
    w->below = static_cast<Win *>(over);
    w->content = new Node;
    w->content->host = w;
    ours.push_back(w);
    all.push_back(w);
    // Only a layered window hands the pointer on to the windows of other programs.
    const DWORD ex = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (aside ? WS_EX_LAYERED | WS_EX_TRANSPARENT : 0) | (over ? 0 : WS_EX_TOPMOST);
    HWND h = CreateWindowExW(ex, CLASS, L"", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1, 1, over ? over->hwnd() : nullptr, nullptr, GetModuleHandleW(nullptr), w);
    if (!h) die("no window: %s", std::to_string(GetLastError()).c_str());
    if (aside) SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA);
    w->dots = over ? over->scale() : GetDpiForWindow(h) / 96.f;
    w->seeThrough(true);
    BOOL still = TRUE;
    DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof still);
    follow(*w);
    if (frosted) {
        const DWORD round = DWMWCP_ROUND;
        // Without a graphics card, and where nothing shines through, Windows would draw a flat gray instead.
        if (translucent() && !drawnBySoftware()) w->behind = DWMSBT_TRANSIENTWINDOW;
        backdrop(*w);
        DwmSetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof round);
        // The backdrop goes flat in a window that is not the active one, which a panel seldom is.
        DefWindowProcW(h, WM_NCACTIVATE, TRUE, -1);
    }
    return w;
}
void placePanel(Window *panel, const RECT &to, float scale) {
    auto &w = *static_cast<Win *>(panel);
    if (!w.window) return;
    if (w.dots != scale) { w.dots = scale; w.redraw(); }
    RECT now;
    if (!GetWindowRect(w.window, &now) || memcmp(&now, &to, sizeof now)) SetWindowPos(w.window, nullptr, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_NOZORDER | SWP_NOACTIVATE);
    w.resized();
    if (w.visible) return;
    // Nothing of an owner that is not on the screen is.
    if (w.below && !w.below->visible) return;
    w.visible = true;
    w.render();
    SetWindowPos(w.window, w.below ? HWND_TOP : HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
void thawPanel(Window *panel) {
    auto &w = *static_cast<Win *>(panel);
    if (!w.window) return;
    const DWORD square = DWMWCP_DONOTROUND;
    w.behind = DWMSBT_NONE;
    backdrop(w);
    DwmSetWindowAttribute(w.window, DWMWA_WINDOW_CORNER_PREFERENCE, &square, sizeof square);
}
void hidePanel(Window *panel) {
    auto &w = *static_cast<Win *>(panel);
    if (!w.visible) return;
    w.visible = false;
    cancelPointer(&w);
    w.painter.rest();
    if (w.window) ShowWindow(w.window, SW_HIDE);
}
void closePanel(Window *panel) {
    auto *w = static_cast<Win *>(panel);
    // What was over it goes on over what it was over.
    for (Win *one : ours) if (one->below == w) {
        one->below = w->below;
        if (one->window) SetWindowLongPtrW(one->window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(w->below ? w->below->window : nullptr));
    }
    destroy(w);
    w->content->host = nullptr;
    putAway(w->content);
    whenIdle([w] { delete w; });
}
/// What is different in a panel. Nothing for what it does as any window.
static std::optional<LRESULT> panelMessage(Win &w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCALCSIZE: case WM_DPICHANGED: return 0; // `placePanel` says how many pixels a point has
        case WM_NCHITTEST: return !w.aside && hit(*w.content, pointIn(w, lp)) ? HTCLIENT : HTTRANSPARENT;
        case WM_NCACTIVATE: return DefWindowProcW(w.window, msg, TRUE, -1);
        case WM_MOUSEACTIVATE:
            // From another app the window it belongs to comes to the front, as it would for a press on that.
            if (Win *h = hostWin(&w); h && h->window && !scripted() && !winOf(GetForegroundWindow())) SetForegroundWindow(h->window);
            return MA_NOACTIVATE;
        case WM_POINTERACTIVATE: panelMessage(w, WM_MOUSEACTIVATE, wp, lp); return PA_NOACTIVATE;
        case WM_ACTIVATE: {
            // The window it belongs to looks as if it were in front still.
            Win *h = hostWin(&w), *other = winOf(reinterpret_cast<HWND>(lp));
            if (h && h->window && (LOWORD(wp) != WA_INACTIVE || !other || hostWin(other) != h)) SendMessageW(h->window, WM_NCACTIVATE, LOWORD(wp) != WA_INACTIVE, -1);
            break;
        }
        case WM_CLOSE: if (Win *h = hostWin(&w)) PostMessageW(h->window, WM_CLOSE, 0, 0); return 0;
        case WM_SYSCOMMAND: if ((wp & 0xFFF0) == SC_MOVE || (wp & 0xFFF0) == SC_SIZE) return 0; break;
    }
    return std::nullopt;
}

// ---- The first window

static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
/// The app hid it before it was ever shown.
static bool heldBack, begun;

void startWindows() {
    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = windowProc;
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = CLASS;
    c.hCursor = nullptr; // each view has its own
    c.hIcon = LoadIconW(c.hInstance, MAKEINTRESOURCEW(1));
    if (!c.hIcon) c.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&c);
}
void openMain() {
    const App &a = app();
    Win *w = mainOne = make(true);
    w->name = "main";
    w->minimum = {a.minWidth, a.minHeight};
    Size s{a.width, a.height};
    if (std::string own = variable("VEIN_SIZE"); !own.empty()) {
        float x = 0, y = 0;
        if (sscanf_s(own.c_str(), "%fx%f", &x, &y) == 2 && x > 0 && y > 0) { s = {x, y}; w->minimum = {}; w->name.clear(); }
    }
    style(*w);
    w->dots = GetDpiForWindow(w->window) / 96.f;
    sizeTo(*w, s);
    if (!takePlace(*w, w->wasPlaced)) center(*w);
    w->resized();
    setTitle(a.name);
}
void showMain() { begun = true; if (mainOne && !quitting() && !heldBack) show(*mainOne, true); }
void setTitle(std::string_view t) { if (mainOne) SetWindowTextW(mainOne->window, wide(t).c_str()); }
void closeAll() {
    for (size_t i = ours.size(); i-- > 0;) { keepPlace(*ours[i]); ShowWindow(ours[i]->window, SW_HIDE); }
}
static void closed(Win &w) {
    if (w.cannot & 32) return;
    if (w.slot) { emit(w.slot, 12, 1); return; } // the app decides
    bool others = hooks().keepsRunning && hooks().keepsRunning();
    for (Win *one : ours) if (one != &w && one->visible && !one->floats) others = true;
    if (!others) { maybeQuit(); return; }
    keepPlace(w);
    w.visible = false;
    ShowWindow(w.window, SW_HIDE);
}

// ---- Messages

static void screensChanged();
static LRESULT message(Win &w, UINT msg, WPARAM wp, LPARAM lp) {
    LRESULT result = 0;
    if (hooks().message && hooks().message(w, msg, wp, lp, result)) return result;
    if (w.floats) if (auto r = panelMessage(w, msg, wp, lp)) return *r;
    if (pointerMessage(w, msg, wp, lp, result) || keyMessage(w, msg, wp, lp, result)) return result;
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: ValidateRect(w.window, nullptr); w.redraw(); return 0;
        case WM_NCCALCSIZE: return frameSize(w, wp, lp);
        case WM_NCHITTEST: return hitTest(w, wp, lp);
        case WM_GETTITLEBARINFOEX: return titleBarInfo(w, wp, lp);
        case WM_NCACTIVATE: return w.bare || w.ownBar ? DefWindowProcW(w.window, msg, wp, -1) : DefWindowProcW(w.window, msg, wp, lp);
        case WM_NCMOUSEMOVE: {
            int b = wp == HTMINBUTTON || wp == HTMAXBUTTON || wp == HTCLOSE ? int(wp) : 0;
            if (!w.buttons()) break;
            if (!(GetKeyState(VK_LBUTTON) & 0x8000)) w.held = 0;
            if (b != w.over) {
                w.over = b;
                w.drawStrip();
                TRACKMOUSEEVENT t{sizeof t, TME_LEAVE | TME_NONCLIENT, w.window, 0};
                TrackMouseEvent(&t);
            }
            break;
        }
        case WM_NCMOUSELEAVE: if (w.over) { w.over = 0; w.drawStrip(); } break;
        case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDBLCLK:
            clicked();
            if (w.buttons() && (wp == HTMINBUTTON || wp == HTMAXBUTTON || wp == HTCLOSE)) { w.held = int(wp); w.drawStrip(); return 0; }
            break;
        case WM_NCRBUTTONUP:
            if (wp != HTCAPTION || !w.ownBar) break;
            systemMenu(w, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            return 0;
        case WM_NCLBUTTONUP: {
            int was = std::exchange(w.held, 0);
            if (!was) break;
            w.drawStrip();
            if (was != int(wp)) return 0;
            if (wp == HTCLOSE) PostMessageW(w.window, WM_CLOSE, 0, 0);
            else if (wp == HTMINBUTTON && !(w.cannot & 8)) ShowWindow(w.window, SW_MINIMIZE);
            else if (wp == HTMAXBUTTON && !(w.cannot & 17)) ShowWindow(w.window, IsZoomed(w.window) ? SW_RESTORE : SW_MAXIMIZE);
            return 0;
        }
        case WM_SYSCOMMAND:
            // Alt alone would open a menu that is not there, and stop all until it is pressed again.
            if ((wp & 0xFFF0) == SC_KEYMENU && lp != ' ') return 0;
            if ((wp & 0xFFF0) == SC_KEYMENU && w.ownBar && !w.full) {
                POINT at{0, LONG(std::lround(w.titleBar() * w.dots))};
                ClientToScreen(w.window, &at);
                systemMenu(w, at);
                return 0;
            }
            if ((wp & 0xFFF0) == SC_MOVE && w.cannot & 64) return 0;
            break;
        case WM_GETMINMAXINFO: {
            auto *m = reinterpret_cast<MINMAXINFO *>(lp);
            if (w.minimum.w > 0 || w.minimum.h > 0) { SIZE s = outer(w, w.minimum); m->ptMinTrackSize = {s.cx, s.cy}; }
            return 0;
        }
        case WM_SIZE:
            if (wp == SIZE_MINIMIZED) { w.redraw(); return 0; }
            if (mayShowOther(w) == bool(GetWindowLongPtrW(w.window, GWL_STYLE) & WS_SYSMENU) && w.ownBar) style(w);
            w.resized();
            if (!w.visible) return 0;
            if (w.main) environmentChanged(); else tellSize(w);
            // The frame follows the hand only when each size is drawn as it comes; half a batch is not shown.
            if (busy()) w.redraw(); else w.render();
            return 0;
        case WM_MOVE: w.painter.moved(); break;
        case WM_WINDOWPOSCHANGED: if (!w.floats) lifeLooks(); break;
        case WM_DPICHANGED: {
            w.dots = LOWORD(wp) / 96.f;
            RECT r = *reinterpret_cast<const RECT *>(lp);
            // In full screen it covers the screen, whatever its scale.
            if (MONITORINFO on{sizeof on}; w.full && GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &on)) r = on.rcMonitor;
            SetWindowPos(w.window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
            w.resized();
            if (w.main) environmentChanged(); else tellSize(w);
            w.redraw();
            return 0;
        }
        case WM_SETFOCUS: windowFocus(w, true); w.redraw(); if (Win *h = hostWin(&w)) h->redraw(); return 0;
        case WM_KILLFOCUS:
            // A web page has a window of its own in this one.
            if (wp && IsChild(w.window, reinterpret_cast<HWND>(wp))) return 0;
            windowFocus(w, false); w.redraw(); if (Win *h = hostWin(&w)) h->redraw(); return 0;
        case WM_MOUSEACTIVATE: if (w.cannot & 4) return MA_NOACTIVATE; break;
        case WM_POINTERACTIVATE: if (w.cannot & 4) return PA_NOACTIVATE; break;
        case WM_CLOSE: closed(w); return 0;
        case WM_QUERYENDSESSION: return !w.main || !hooks().mayQuit || hooks().mayQuit();
        case WM_ENDSESSION: if (wp) quitNow(); return 0;
        case WM_ACTIVATE:
            // The window of a web page in this one hears that the keyboard goes; this one has to tell what had it, so that it
            // gets it back.
            if (LOWORD(wp) == WA_INACTIVE) windowFocus(w, false);
            break;
        case WM_ACTIVATEAPP: {
            static int active = -1;
            if (active != int(wp != 0)) { active = wp != 0; lifeChanged(active); }
            return 0;
        }
        case WM_SETTINGCHANGE: case WM_SYSCOLORCHANGE: case WM_DWMCOLORIZATIONCOLORCHANGED: case WM_TIMECHANGE: case WM_DISPLAYCHANGE: {
            forgetColors();
            follow(w);
            if (w.main) environmentChanged();
            if (msg == WM_DISPLAYCHANGE || msg == WM_SETTINGCHANGE) screensChanged();
            w.redraw();
            break;
        }
        case WM_GETOBJECT: if (hooks().object) return hooks().object(w, wp, lp); break;
        case WM_CONTEXTMENU: return 0; // a press of the right button came before it
    }
    return DefWindowProcW(w.window, msg, wp, lp);
}
static LRESULT CALLBACK windowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) static_cast<Win *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams)->window = h;
    Working at;
    Handling one;
    Win *w = winOf(h);
    if (!w) return DefWindowProcW(h, msg, wp, lp);
    if (msg == WM_NCDESTROY) { LRESULT r = DefWindowProcW(h, msg, wp, lp); w->visible = false; w->window = nullptr; return r; }
    return message(*w, msg, wp, lp);
}

// ---- What views say of their windows

/// Windows with a button in the taskbar are on one desktop. One that is to be on all of them moves to where the user goes,
/// which shows when a window there gets the keyboard: no message tells of the change itself.
static void CALLBACK followDesktop(HWINEVENTHOOK, DWORD, HWND to, LONG, LONG, DWORD, DWORD) {
    // The class behind the interface, which this SDK's headers leave out.
    static const CLSID MANAGER = {0xaa509086, 0x5ca9, 0x4c25, {0x8f, 0x95, 0x58, 0x9d, 0x3c, 0x07, 0xb4, 0x8a}};
    static Com<IVirtualDesktopManager> desktops;
    GUID there{};
    if (!desktops && FAILED(CoCreateInstance(MANAGER, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&desktops)))) return;
    if (!to || FAILED(desktops->GetWindowDesktopId(to, &there)) || !memcmp(&there, &GUID_NULL, sizeof there)) return;
    for (Win *w : ours) {
        BOOL here = TRUE;
        if (w->everywhere && w->window && w->window != to && SUCCEEDED(desktops->IsWindowOnCurrentVirtualDesktop(w->window, &here)) && !here) desktops->MoveWindowToDesktop(w->window, there);
    }
}
static void goEverywhere(Win &w, bool on) {
    static HWINEVENTHOOK hook;
    w.everywhere = on;
    if (on && !hook) hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, followDesktop, 0, 0, WINEVENT_OUTOFCONTEXT);
    else if (!on && hook && std::none_of(ours.begin(), ours.end(), [](Win *one) { return one->everywhere; })) UnhookWinEvent(std::exchange(hook, nullptr));
}
/// A window's look, for as long as the view that gives it is there.
struct Dress : Extra {
    HWND window = nullptr;
    bool clear = false;
    void gone(Node &) override;
};
static void dress(Win &w, Dress &d, Reader r) {
    const bool on = r.has();
    uint32_t level = r.u32(), material = r.u32(), flags = r.u32();
    r.f32(); r.f32(); // where the buttons go: here they stay in the corner
    float bar = r.f32(), opacity = on ? r.f32() : 1;
    w.level = level;
    w.hidesButtons = flags & 2;
    w.dragsAnywhere = flags & 16;
    w.bar = bar > 0 ? bar : 32;
    w.flat = flags & 8;
    w.sheer = std::clamp(opacity, 0.f, 1.f);
    goEverywhere(w, flags & 1);
    SetWindowDisplayAffinity(w.window, flags & 32 ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
    const bool see = on && material != 0;
    if (see != d.clear) { d.clear = see; w.seeThrough(see); }
    w.behind = material == 2 || material == 3 ? DWMSBT_MAINWINDOW : material > 3 ? DWMSBT_TRANSIENTWINDOW : DWMSBT_NONE;
    backdrop(w);
    style(w);
    w.lay();
    if (w.main) environmentChanged();
}
void Dress::gone(Node &) { if (Win *w = winOf(window)) dress(*w, *this, {}); }

// ---- Screens

struct Screen { RECT all, work; float dots; std::wstring device; };
static std::vector<Screen> screensNow() {
    std::vector<Screen> found;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM to) -> BOOL {
        MONITORINFOEXW i{};
        i.cbSize = sizeof i;
        if (!GetMonitorInfoW(m, &i)) return TRUE;
        UINT x = 96, y = 96;
        GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &x, &y);
        Screen s{i.rcMonitor, i.rcWork, x / 96.f, i.szDevice};
        auto &list = *reinterpret_cast<std::vector<Screen> *>(to);
        if (i.dwFlags & MONITORINFOF_PRIMARY) list.insert(list.begin(), s); else list.push_back(s);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}
static std::string screens() {
    Bytes b;
    auto now = screensNow();
    b.u32(uint32_t(now.size()));
    for (auto &s : now) {
        for (const RECT *r : {&s.all, &s.work}) { b.f32(r->left / s.dots); b.f32(r->top / s.dots); b.f32((r->right - r->left) / s.dots); b.f32((r->bottom - r->top) / s.dots); }
        for (int i = 0; i < 4; i++) b.f32(0); // no notch
        DEVMODEW mode{};
        mode.dmSize = sizeof mode;
        EnumDisplaySettingsW(s.device.c_str(), ENUM_CURRENT_SETTINGS, &mode);
        DISPLAY_DEVICEW device{sizeof device};
        EnumDisplayDevicesW(s.device.c_str(), 0, &device, EDD_GET_DEVICE_INTERFACE_NAME);
        b.f32(s.dots); b.f32(mode.dmDisplayFrequency > 1 ? float(mode.dmDisplayFrequency) : 60);
        b.str(narrow(device.DeviceID)); b.str(narrow(device.DeviceString));
    }
    return b.b;
}
static std::vector<uint32_t> watching;
static void screensChanged() {
    static std::string last;
    if (watching.empty()) return;
    std::string now = screens();
    if (now == last) return;
    last = now;
    auto all = watching;
    for (uint32_t slot : all) emit(slot, 3306, 0, now);
}

void actOnFront(uint32_t what) {
    Window *f = front();
    Win *w = f ? winOf(f->hwnd()) : nullptr;
    if (!w || scripted()) return;
    switch (what) {
        case 0: ShowWindow(w->window, SW_MINIMIZE); break;
        case 1: if (IsIconic(w->window)) ShowWindow(w->window, SW_RESTORE); break;
        case 2: ShowWindow(w->window, IsZoomed(w->window) ? SW_RESTORE : SW_MAXIMIZE); break;
        case 3: fullScreen(*w, !w->full); break;
        case 4: center(*w); break;
        case 5: case 7:
            if (!w->visible) show(*w, true);
            else if (IsIconic(w->window)) ShowWindow(w->window, SW_RESTORE);
            SetForegroundWindow(w->window);
            break;
        case 6: w->visible = false; ShowWindow(w->window, SW_HIDE); break;
        case 8: closed(*w); break;
    }
}
static void placeFront(uint32_t what, Rect r) {
    Window *f = front();
    Win *w = f ? winOf(f->hwnd()) : nullptr;
    if (!w || scripted() || w->full) return;
    if (IsZoomed(w->window)) ShowWindow(w->window, SW_RESTORE);
    if (what == 2) { sizeTo(*w, {r.w, r.h}); return; }
    // The screen that point is on says how large a point is there.
    auto all = screensNow();
    const Screen *on = all.empty() ? nullptr : &all.front();
    for (auto &s : all) if (Rect{s.all.left / s.dots, s.all.top / s.dots, (s.all.right - s.all.left) / s.dots, (s.all.bottom - s.all.top) / s.dots}.contains({r.x, r.y})) { on = &s; break; }
    const float k = on ? on->dots : w->dots;
    const float was = w->dots;
    const auto put = [&] { SetWindowPos(w->window, nullptr, int(std::lround(r.x * k)), int(std::lround(r.y * k)), int(std::lround(r.w * k)), int(std::lround(r.h * k)), SWP_NOZORDER | SWP_NOACTIVATE | (what == 1 ? SWP_NOSIZE : 0)); };
    put();
    // On the way to a screen of another scale Windows changed the size once more.
    if (what != 1 && w->dots != was) put();
}

VEIN_LOAD {
    onKind(K_WINDOW, [](uint32_t slot, uint32_t) -> Node * {
        Win *w = make(false);
        auto *n = new WindowNode(w);
        w->slot = slot;
        putIn(w->page = new Node, w->content);
        fresh.push_back(n);
        // Known only once the node is in its slot.
        afterCommit([r = slot, id = n->id, w] { if (Node *n = at(r); n && n->id == id) w->content->from = w->page->from = Ref(n); });
        return n;
    });
    onFacet(17, [](uint32_t, Node *node, Reader r) {
        auto *n = dynamic_cast<WindowNode *>(node);
        if (!n || !n->win || !r.has()) return;
        Win &w = *n->win;
        Size s{r.f32(), r.f32()};
        w.minimum = {r.f32(), r.f32()};
        uint32_t flags = r.u32();
        w.cannot = flags & ~2u;
        w.bare = flags & 2;
        SetWindowTextW(w.window, wide(r.str()).c_str());
        uint32_t low = r.u32(), high = r.u32();
        if (!n->opened) {
            w.said = s;
            char name[32];
            sprintf_s(name, "window %llx", static_cast<unsigned long long>(uint64_t(high) << 32 | low));
            w.name = name;
        } else style(w);
    });
    onFacet(470, [](uint32_t slot, Node *n, Reader r) {
        const uint64_t key = n ? n->id : slot;
        if (r.has()) {
            mainLimits[key] = r.u32();
            struct Limit : Extra { uint64_t key = 0; void gone(Node &) override { mainLimits.erase(key); } };
            if (n) n->ensure<Limit>().key = key;
        } else mainLimits.erase(key);
        afterCommit([] {
            uint32_t flags = 0;
            for (auto &[id, f] : mainLimits) flags |= f;
            if (mainOne && mainOne->cannot != flags) { mainOne->cannot = flags; style(*mainOne); }
        });
    });
    onFacet(231, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        std::string held = r.has() ? std::string(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at)) : std::string();
        afterCommit([ref = Ref(n), held, on = r.has()] {
            Node *n = ref.get();
            if (!n) return;
            auto &d = n->ensure<Dress>();
            if (!d.window) if (Window *w = n->window()) d.window = w->hwnd();
            Win *w = winOf(d.window);
            if (!w) return;
            auto *at = reinterpret_cast<const uint8_t *>(held.data());
            dress(*w, d, on ? Reader{at, at + held.size()} : Reader{});
            if (!on) n->drop<Dress>();
        });
    });
    onCall("window act", [](uint32_t, Reader r) {
        uint32_t what = r.u32();
        // Before it was ever shown, it only says how it begins.
        if (what == 6 && !begun) { heldBack = true; return; }
        post([=] { actOnFront(what); });
    });
    onCall("window place", [](uint32_t, Reader r) {
        uint32_t what = r.u32();
        Rect to{r.f32(), r.f32(), r.f32(), r.f32()};
        post([=] { placeFront(what, to); });
    });
    onCall("window rect", [](uint32_t request, Reader) {
        Window *w = front();
        RECT r{};
        if (w) GetWindowRect(w->hwnd(), &r);
        const float k = w ? w->scale() : 1;
        Bytes b;
        b.f32(r.left / k); b.f32(r.top / k); b.f32((r.right - r.left) / k); b.f32((r.bottom - r.top) / k);
        reply(request, 0, b);
    });
    onSource("screens", [](uint32_t slot, Reader) -> Stop {
        watching.push_back(slot);
        emit(slot, 3306, 0, screens());
        return [slot] { watching.erase(std::remove(watching.begin(), watching.end(), slot), watching.end()); };
    });
}
}
