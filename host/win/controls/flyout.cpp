// The panel of a control, and what closes it.
#include "flyout.h"
#include "../overlay/menu.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace vein::controls::flyout {

struct Sheet final : Node {
    void draw(Draw &d) override {
        if (d.window && d.window->frosted()) return;
        const Palette &p = palette();
        const Rect all{0, 0, drawn.w, drawn.h};
        fill(d, all, p.plain ? 0 : 8, p.flyout);
        stroke(d, all, p.plain ? 0 : 8, p.flyoutEdge);
    }
};
static struct { Ref of; Control *content = nullptr; Window *panel = nullptr; Size size; bool keys = false; } now_;

static Control *owner() { return static_cast<Control *>(now_.of.get()); }
Control *on(const Control &of) { return now_.panel && now_.of.id == of.id ? now_.content : nullptr; }

bool isOpen() { return now_.panel; }
Control *of(const Window &w) { return &w == now_.panel ? owner() : nullptr; }
bool closedBy(Window &w, POINT at) {
    if (!now_.panel || &w == now_.panel || menu::isOpen()) return false;
    ClientToScreen(w.hwnd(), &at);
    Control *c = owner();
    const RECT own = c ? screenOf(*c, c->all()) : RECT{};
    return now_.keys || !PtInRect(&own, at);
}

static void place() {
    Control *c = owner();
    Window *w = c ? c->window() : nullptr;
    if (!w) return;
    const float s = w->scale();
    const RECT a = screenOf(*c, c->all());
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(MonitorFromRect(&a, MONITOR_DEFAULTTONEAREST), &m);
    RECT room = m.rcWork;
    if (scripted()) if (Window *h = hostOf(w)) GetWindowRect(h->hwnd(), &room);
    const LONG across = std::min(lround(now_.size.w * s), room.right - room.left), gap = lround(4 * s);
    const LONG under = room.bottom - a.bottom - gap, above = a.top - gap - room.top;
    LONG high = lround(now_.size.h * s);
    const bool up = under < high && above > under;
    high = std::max(std::min(high, up ? above : under), 1l);
    const LONG x = std::clamp(c->rtl() ? a.right - across : a.left, room.left, std::max(room.left, room.right - across));
    const LONG y = up ? a.top - gap - high : a.bottom + gap;
    const Rect r{0, 0, float(across) / s, float(high) / s};
    now_.content->parent->setFrame(r, false);
    now_.content->setFrame(r, false);
    placePanel(now_.panel, {x, y, x + across, y + high}, s);
}
void open(Control &of, Control *content, Size size, bool keys) {
    close();
    Window *w = of.window();
    if (!w || !w->open()) { delete content; return; }
    hideTip();
    now_ = {Ref(&of), content, openPanel(w, false, true), size, keys};
    auto *sheet = new Sheet;
    putIn(sheet, now_.panel->root());
    putIn(content, sheet);
    seat(content);
    of.opened(true);
    place();
    if (keys) access::highlighted(content, content->axFocus());
}
void resize(Size size) { if (now_.panel) { now_.size = size; place(); } }
void close() {
    if (!now_.panel) return;
    auto was = now_;
    now_ = {};
    if (was.keys) access::highlighted(nullptr);
    putAway(was.content->parent);
    closePanel(was.panel);
    if (Node *n = was.of.get()) static_cast<Control *>(n)->opened(false);
}
void gone(const Control &of) { if (now_.of.id == of.id) close(); }

static bool heard(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    if (!now_.panel) return false;
    const bool inside = &w == now_.panel;
    Control *c = owner();
    result = 0;
    switch (msg) {
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK: {
            // The press that closes it does nothing else.
            if (!closedBy(w, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) return false;
            close();
            return true;
        }
        case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: close(); return false;
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: {
            if (menu::isOpen()) return false;
            const POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            RECT r;
            if (GetWindowRect(now_.panel->hwnd(), &r) && !PtInRect(&r, p)) close();
            return false;
        }
        case WM_CHAR: return !menu::isOpen() && !inside && now_.keys && c && c->window() == &w && now_.content->message(msg, wp, lp, result);
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) if (Window *to = Window::of(reinterpret_cast<HWND>(lp)); !to || hostOf(to) != hostOf(now_.panel)) post(close);
            return false;
        case WM_ACTIVATEAPP: if (!wp) post(close); return false;
        case WM_MOVE: case WM_SIZE: case WM_DPICHANGED: if (!inside && c && &w == hostOf(c->window())) post(close); return false;
        case WM_DISPLAYCHANGE: post(close); return false;
    }
    return false;
}

VEIN_LOAD {
    hooks().message = heard;
    hooks().key = [](Window &, const Key &k) {
        // A menu that opened from it has the keys.
        if (!now_.panel || !k.down || menu::isOpen()) return false;
        if (k.vk == VK_ESCAPE && !k.mods) { close(); return true; }
        if (!now_.keys) return false;
        const Ref still(now_.content);
        if (now_.content->key(k)) return true;
        if (!still || !now_.panel) return true;
        // The focus goes on from the control, and the panel with it.
        if (k.vk == VK_TAB) { close(); return false; }
        if ((k.vk == VK_F4 && !k.mods) || ((k.vk == VK_UP || k.vk == VK_DOWN) && k.mods == M_ALT)) { close(); return true; }
        return false;
    };
    hooks().scrolled = [](Node &n) { if (Control *c = now_.panel ? owner() : nullptr; c && isIn(c, &n)) post(close); };
    hooks().closing = [](Window &w) {
        if (!now_.panel || &w == now_.panel) return;
        Control *c = owner();
        if (!c || c->window() == &w || hostOf(now_.panel) == &w) close();
    };
}
}
