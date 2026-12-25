// The pointer: what is under it, what a press belongs to, drags, holds, the wheel, and its shape.
#include "core.h"
#include <windowsx.h>
#pragma comment(lib, "user32.lib")

namespace vein {

/// What a node asks to hear of the pointer.
struct Ear : Extra {
    uint32_t mask = 0, axis = 0, inside = 0, hold = 0;
    int cursor = -1;
    bool hover = false, slides = false;
};
static const uint32_t PRESSES = P_DOWN | P_MOVE | P_UP | P_CANCEL;

struct Capture {
    Win *w = nullptr;          // null while nothing is held
    Ref view, taker, point, hold, press, drag, scroll;
    std::vector<Ref> ears;     // facet 640, the outermost first
    Point start, last, velocity, origin;
    double time = 0;
    uint32_t button = 0, clicks = 1, axis = 0;
    bool held = false, scrolling = false, slides = false;
    Timer timer = 0;
    // A finger or a pen, HAND_* (host/win/touch): `waits` while it may still turn out to be for something else.
    bool waits = false;
    uint32_t hand = 0;
    Ref act, focus;            // what a tap does, and what has the keyboard after it
    Timer lights = 0;
};
static Capture cap;
static struct {
    Win *w = nullptr;          // the window it is over
    Point at;
    std::vector<Ref> hovered;  // the innermost first
    Ref direct;                // whose `press` heard it last
    HCURSOR shape = nullptr;
    bool asked = false;
} mouse;

uint32_t mods() {
    uint32_t m = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) m |= M_SHIFT;
    if (GetKeyState(VK_CONTROL) & 0x8000) m |= M_CTRL;
    if (GetKeyState(VK_MENU) & 0x8000) m |= M_ALT;
    return m;
}
bool acts(Node &n) {
    if (n.carries || n.heeds || (n.parent && n.parent->rowsMove) || n.paint.flags & (F_TAP | F_DOUBLE | F_DRAG | F_WINDOW_DRAG | F_MENU | F_PRESS) || canFocus(n)) return true;
    const Ear *e = n.get<Ear>();
    return e && (e->mask || e->hold || e->hover || e->cursor >= 0);
}

/// `p` of the window the pointer is in, in the points of a node that may be in a panel of it, or in what a panel is over.
static Point pointFor(const Node &n, Point p) {
    Window *w = n.window(), *in = cap.w ? cap.w : mouse.w;
    if (in && w && w != in) p = w->fromScreen(in->screen(p));
    return n.local(p);
}
/// What is under the pointer while `w` holds it, in whichever of the app's windows that is.
static Node *acrossWindows(Win &w, Point p) {
    Win *in = winOf(WindowFromPoint(w.screen(p)));
    if (!in || in == &w || hostWin(in) != hostWin(&w)) return hit(*w.content, p);
    return hit(*in->content, in->fromScreen(w.screen(p)));
}

// ---- Telling Blood

static void send(Node *n, uint32_t code, uint32_t phase, Point at, Point d, Point v, uint32_t button, uint32_t clicks) {
    Point p = pointFor(*n, at);
    Bytes b;
    b.u32(phase); b.f32(p.x); b.f32(p.y); b.f32(n->frame.w); b.f32(n->frame.h);
    b.f32(d.x); b.f32(d.y); b.f32(v.x); b.f32(v.y);
    b.u32(button); b.u32(mods()); b.u32(clicks);
    emit(n->slot, code, 0, b);
}
static void sendHeld(Node *n, uint32_t code, uint32_t phase) {
    send(n, code, phase, cap.last, {cap.last.x - cap.start.x, cap.last.y - cap.start.y}, cap.velocity, cap.button, cap.clicks);
}
static void tellPoint(uint32_t phase) {
    if (Node *n = cap.point.get()) if (Ear *e = n->get<Ear>(); e && e->mask & phase) sendHeld(n, 3, phase);
}
static void tellEars(uint32_t phase) {
    auto all = cap.ears;
    for (Ref r : all) if (Node *n = r.get()) if (Ear *e = n->get<Ear>(); e && e->inside & phase) sendHeld(n, 7300, phase);
}
static bool tellTaker(uint32_t phase) {
    Node *n = cap.taker.get();
    if (!n) return false;
    Press p{phase, n->local(cap.last), {}, cap.button, cap.clicks, mods()};
    p.hand = cap.hand;
    n->press(p);
    return true;
}

// ---- Hovering

static void setHovered(const std::vector<Ref> &now) {
    auto was = std::exchange(mouse.hovered, now);
    auto in = [](const std::vector<Ref> &all, Ref r) { return std::any_of(all.begin(), all.end(), [&](const Ref &o) { return o.id == r.id; }); };
    auto turn = [](Ref r, bool on) {
        Node *n = r.get();
        if (!n) return;
        setState(n, S_HOVERED, on);
        if (Ear *e = n->get<Ear>(); e && e->hover) emit(n->slot, 5, on);
    };
    for (Ref r : was) if (!in(now, r)) turn(r, false);
    for (size_t i = now.size(); i-- > 0;) if (!in(was, now[i])) turn(now[i], true);
}
static HCURSOR system(int which) {
    static const LPCWSTR ALL[] = {IDC_ARROW, IDC_HAND, IDC_IBEAM, IDC_CROSS, IDC_SIZEALL, IDC_SIZEALL, IDC_SIZEWE, IDC_SIZENS, IDC_SIZENWSE, IDC_SIZENESW, IDC_NO};
    return which == 11 ? nullptr : LoadCursorW(nullptr, ALL[which >= 0 && which < 11 ? which : 0]);
}
static HCURSOR shapeFor(Node *n) {
    for (; n; n = n->parent) {
        const Point p = pointFor(*n, mouse.at);
        if (HCURSOR own = n->systemCursor(p)) return own;
        if (Ear *e = n->get<Ear>(); e && e->cursor >= 0) return system(e->cursor);
        if (uint32_t c = n->cursor(p)) return system(int(c));
        if (n->kind == K_BOX && n->paint.flags & F_DRAG) return system(n->paint.flags & F_DRAG_Y ? 7 : 6);
    }
    return system(0);
}
static bool sliding(Node *n) {
    for (; n; n = n->outward()) if (Ear *e = n->get<Ear>(); e && e->slides) return true;
    return false;
}
/// Facet 522: who hears where on the screen the left button goes up, before the pointer's own release.
static std::vector<Ref> releases;
static void tellReleases(Win &w, Point p) {
    auto all = releases;
    const POINT at = w.screen(p);
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &m);
    Bytes b;
    b.f32((at.x - m.rcMonitor.left) / w.dots); b.f32((at.y - m.rcMonitor.top) / w.dots);
    for (Ref r : all) if (Node *n = r.get(); n && n->window() == &w) emit(n->slot, 6201, 0, b);
}
/// Looks at what is under the pointer now. `moved` when it is because the pointer did.
static void look(bool moved) {
    Win *w = mouse.w;
    if (!w) { setHovered({}); return; }
    Node *under = hit(*w->content, mouse.at);
    if (cap.w && cap.slides) under = acrossWindows(*w, mouse.at);
    Node *held = cap.w ? cap.view.get() : nullptr;
    const bool slides = cap.w && sliding(under);
    std::vector<Ref> now;
    for (Node *n = under; n; n = n->parent) {
        Ear *e = n->get<Ear>();
        if (!hasLooks(*n) && !(e && (e->hover || e->mask & P_HOVER))) continue;
        if (!cap.w || slides || isIn(held, n)) now.push_back(Ref(n));
    }
    HCURSOR shape = shapeFor(held ? held : under);
    if (shape != mouse.shape) { mouse.shape = shape; SetCursor(shape); }
    setHovered(now);
    if (!moved) return;
    if (!cap.w) {
        // One that follows the pointer itself, before those that only ask Blood.
        Node *direct = nullptr;
        for (Node *n = under; n && !direct; n = n->parent) if (n->press({P_HOVER, n->local(mouse.at), {}, 0, 0, mods()})) direct = n;
        if (Node *was = mouse.direct.get(); was && was != direct) was->press({P_LEAVE, was->local(mouse.at), {}, 0, 0, mods()});
        mouse.direct = Ref(direct);
    }
    for (Ref r : now) if (Node *n = r.get()) if (Ear *e = n->get<Ear>(); e && e->mask & P_HOVER) {
        if (cap.w && !slides) return;
        send(n, 3, P_HOVER, mouse.at, {}, {}, 0, 0);
        return;
    }
}
void repick() {
    if (!mouse.w || mouse.asked) return;
    mouse.asked = true;
    post([] { mouse.asked = false; look(false); });
}
void cursorChanged(Node *) { repick(); }
static void left(Win *w) {
    if (mouse.w != w) return;
    mouse.w = nullptr;
    setHovered({});
    if (Node *was = std::exchange(mouse.direct, {}).get()) was->press({P_LEAVE, was->local(mouse.at), {}, 0, 0, mods()});
}
static bool byPen;
static HWND tracked; // Windows says when the pointer leaves it
static void over(Win &w, Point p) {
    if (mouse.w != &w) {
        if (mouse.w) left(mouse.w);
        mouse.w = &w;
        mouse.shape = nullptr;
    }
    // A pen says itself that it left. Windows says it once, also while a press is held, and is asked again then.
    if (!byPen && !cap.w && tracked != w.window) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, w.window, 0}; if (TrackMouseEvent(&t)) tracked = w.window; }
    mouse.at = p;
}
/// Whether the pointer is over what `w` shows, with nothing before it that would hear it.
static bool isOver(const Win &w) {
    POINT p;
    return GetCursorPos(&p) && WindowFromPoint(p) == w.window && SendMessageW(w.window, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y)) == HTCLIENT;
}

// ---- Presses

static Point wherePointer(const Win &w) {
    POINT p;
    GetCursorPos(&p);
    ScreenToClient(w.window, &p);
    return {p.x / w.dots, p.y / w.dots};
}
static void setPress(Node *to) {
    Node *was = cap.press.get();
    if (was == to) return;
    setState(was, S_PRESSED, false);
    cap.press = Ref(to);
}
static void end() {
    vein::cancel(cap.timer);
    vein::cancel(cap.lights);
    Win *w = cap.w;
    cap = {};
    if (w && GetCapture() == w->window) ReleaseCapture();
}
void cancelPointer(Win *w) {
    if (!cap.w || (w && cap.w != w)) { if (w) left(w); return; }
    Win *was = cap.w;
    const uint32_t hand = cap.hand;
    if (cap.button == 0 && hooks().pointer) hooks().pointer(*was, P_CANCEL, cap.last, nullptr);
    setPress(nullptr);
    if (!tellTaker(P_CANCEL) && !cap.scrolling) tellPoint(P_CANCEL);
    tellEars(P_CANCEL);
    end();
    if (w) left(was); else if (!hand) look(false);
}
void cancelPress() { cancelPointer(nullptr); }
void cancelPressIn(Win &w) { if (cap.w == &w) cancelPointer(nullptr); }
void pointerGone(Node &n) { if (mouse.direct.id == n.id) mouse.direct = {}; }

static Node *menuAt(Node *n) { for (; n; n = n->outward()) if (n->paint.flags & F_MENU) return n; return nullptr; }

static struct { HWND w; Point at; uint32_t button, n; double when; } clickedLast;
void forgetClicks() { clickedLast = {}; }
static uint32_t count(Win &w, Point p, uint32_t button, bool hand = false) {
    auto &last = clickedLast;
    const double t = now();
    // A finger does not hit the same place twice.
    const float x = hand ? 22 * w.dots : GetSystemMetrics(SM_CXDOUBLECLK) / 2.f, y = hand ? x : GetSystemMetrics(SM_CYDOUBLECLK) / 2.f;
    const bool again = last.w == w.window && last.button == button && t - last.when <= GetDoubleClickTime() && std::abs(p.x - last.at.x) * w.dots <= x && std::abs(p.y - last.at.y) * w.dots <= y;
    last = {w.window, p, button, again ? last.n + 1 : 1, t};
    return last.n;
}
bool askMenu(Node *under) {
    Node *m = menuAt(under);
    if (!m) return false;
    const Ref asked(m);
    event(EV_MENU, m->slot);
    if (Node *still = asked.get(); still && hooks().menu) hooks().menu(*still, false);
    return true;
}
static void hold() {
    if (Node *h = cap.hold.get()) cap.timer = after(h->get<Ear>()->hold, [r = cap.hold] {
        cap.timer = 0;
        cap.held = true;
        if (Node *n = r.get()) emit(n->slot, 6);
    });
}
static void down(Win &w, Point p, uint32_t button) {
    clicked();
    if (cap.w) return; // another button while one is held
    over(w, p);
    Node *under = hit(*w.content, p);
    look(false);
    const uint32_t clicks = count(w, p, button);
    cap.w = &w;
    cap.view = Ref(under);
    cap.start = cap.last = p;
    cap.time = now();
    cap.button = button;
    cap.clicks = clicks;
    SetCapture(w.window);
    if (button == 0 && hooks().pointer) hooks().pointer(w, P_DOWN, p, under);
    for (Node *n = under; n; n = n->outward()) if (Ear *e = n->get<Ear>(); e && e->inside) cap.ears.insert(cap.ears.begin(), Ref(n));
    tellEars(P_DOWN);
    if (cap.w != &w) return; // hearing of it, the app opened a dialog or closed the window
    under = cap.view.get();

    Node *action = nullptr, *focus = nullptr;
    bool stays = false; // the focus, where it is
    for (Node *n = under; n; n = n->parent) {
        if (!action && !cap.point.id && !cap.taker.id && n->press({P_DOWN, n->local(p), {}, button, clicks, mods()})) cap.taker = Ref(n);
        Ear *e = n->get<Ear>();
        if (e && e->mask & PRESSES && !cap.point.id && !cap.taker.id) { cap.point = Ref(n); cap.axis = e->axis; }
        if (e && e->hold && !cap.hold.id && !action && !cap.taker.id && button == 0) cap.hold = Ref(n);
        stays = stays || !n->focuses(n->local(p));
        if (!focus && !stays && canFocus(*n) && !(n->paint.flags & F_PRESS) && (!action || takesRows(*n, w))) focus = n;
        if (!action && !cap.taker.id && n->paint.flags & (F_TAP | F_DOUBLE | F_DRAG | F_WINDOW_DRAG | F_PRESS)) action = n;
    }
    if (focus && w.focusedNode.get() != focus) setFocus(w, focus, Focused::Clicked);
    if (cap.axis) {
        cap.scroll = Ref(scrollAround(under));
        if (Node *s = cap.scroll.get()) cap.origin = scrolled(s).at; else cap.axis = 0;
    }
    if (button == 1 && !cap.taker.id) askMenu(under);
    if (button == 0 && action) {
        const uint32_t f = action->paint.flags, slot = action->slot;
        if (f & F_PRESS) { cap.press = Ref(action); setState(action, S_PRESSED, true); }
        if (f & F_DRAG) cap.drag = Ref(action);
        cap.slides = sliding(action);
        // Hearing of the press, Blood may have given its slot to another.
        if (!action->live()) {}
        else if (f & F_DOUBLE && clicks == 2) event(EV_DOUBLE, slot);
        else if (f & F_TAP && !(f & F_PRESS)) event(EV_TAP, slot, float(mods()));
    }
    if (cap.w != &w) return;
    hold();
    tellPoint(P_DOWN);
}
static void follow(Point p) {
    const double t = now(), dt = (t - cap.time) / 1000;
    const float dx = p.x - cap.last.x, dy = p.y - cap.last.y;
    if (dt > 0.1) cap.velocity = {};
    else if (dt > 0 && (dx != 0 || dy != 0)) {
        const float weight = float(std::min(dt / 0.032, 1.0)), s = float(1 / dt);
        cap.velocity = {cap.velocity.x + weight * (dx * s - cap.velocity.x), cap.velocity.y + weight * (dy * s - cap.velocity.y)};
    }
    cap.time = t;
    cap.last = p;
}
static void step(Win &w, Point p, bool up) {
    over(w, p);
    const float dx = p.x - cap.last.x, dy = p.y - cap.last.y;
    follow(p);
    if (cap.button == 0 && hooks().pointer) hooks().pointer(w, up ? P_UP : P_MOVE, p, nullptr);
    if (up && cap.button == 0 && !releases.empty()) { tellReleases(w, p); if (cap.w != &w) return; }
    tellEars(up ? P_UP : P_MOVE);
    if (cap.w != &w) return;
    if (cap.scrolling && !cap.scroll.id) { if (up) { end(); look(true); } return; } // a part has it
    if (tellTaker(up ? P_UP : P_MOVE)) { if (up) { end(); look(true); } else look(false); return; }

    const float x = p.x - cap.start.x, y = p.y - cap.start.y, far_ = std::hypot(x, y);
    Node *hold = cap.hold.get();
    if (cap.timer && (up || far_ > 10 || (hold && !inside(*hold, hold->local(p))))) { vein::cancel(cap.timer); cap.timer = 0; }
    if (cap.slides) {
        // In a menu the press goes on to the item under the pointer.
        Node *to = nullptr, *under = acrossWindows(w, p);
        if (sliding(under)) for (Node *n = under; n && !to; n = n->parent) if (n->paint.flags & F_PRESS) to = n;
        setPress(to);
    }
    if (cap.axis && std::max(std::abs(x), std::abs(y)) >= 5) {
        cap.scrolling = cap.axis == 1 ? std::abs(y) > std::abs(x) : std::abs(x) > std::abs(y);
        cap.axis = 0;
        if (cap.scrolling) {
            vein::cancel(cap.timer);
            cap.timer = 0;
            setPress(nullptr);
            tellPoint(P_CANCEL);
        }
    }
    // A drag that a container around the pressed node takes is no press.
    if (Node *point = cap.point.get(); point && far_ > 10) if (Ear *e = point->get<Ear>(); e && e->mask & P_MOVE)
        if (Node *press = cap.press.get(); press && press != point && isIn(press, point)) setPress(nullptr);
    if (cap.scrolling) {
        if (Node *s = cap.scroll.get()) { scrollTo(s, {cap.origin.x - x, cap.origin.y - y}, false); if (up) scrollLetGo(s); }
        if (up) end();
        return;
    }
    Node *press = cap.press.get();
    const bool within = press && press->paint.flags & F_PRESS && inside(*press, pointFor(*press, p));
    setState(press, S_PRESSED, !up && within);
    if (Node *drag = cap.drag.get(); drag && !up) event(EV_DRAG, drag->slot, drag->paint.flags & F_DRAG_Y ? dy : dx);
    if (cap.w != &w) return;
    if (!cap.axis || up) tellPoint(up ? P_UP : P_MOVE);
    if (!up) { look(true); return; }
    const Ref tapped = within && !cap.held ? cap.press : Ref();
    end();
    if (Node *n = tapped.get(); n && n->paint.flags & F_PRESS) event(EV_TAP, n->slot, float(mods()));
    look(true);
}

// ---- Fingers and pens, as host/win/touch leads them

static bool fingers;
bool forFingers() { return fingers; }
Node *underFinger(Window &w, Point p) { fingers = true; Node *n = under(w, p); fingers = false; return n; }
/// Where a finger was last, and where the mouse was then.
static struct { POINT at, mouse; bool known = false; } handLast;
static void handAt(const Win &w, Point p) { handLast.at = w.screen(p); handLast.known = GetCursorPos(&handLast.mouse); }
POINT pointerAt() {
    POINT p{};
    GetCursorPos(&p);
    return handLast.known && p.x == handLast.mouse.x && p.y == handLast.mouse.y ? handLast.at : p;
}
uint32_t dragWays(Node &n, Point at) {
    uint32_t ways = n.drags(at);
    if (n.paint.flags & F_DRAG) ways |= n.paint.flags & F_DRAG_Y ? 2 : 1;
    if (const Ear *e = n.get<Ear>(); e && e->mask & P_MOVE && e->axis) ways |= e->axis == 1 ? 1 : 2;
    return ways;
}
bool hearsHold(const Node &n) { const Ear *e = n.get<Ear>(); return e && e->hold; }

static void handFocus() {
    if (Node *f = cap.focus.get(); f && cap.w->focusedNode.get() != f) setFocus(*cap.w, f, Focused::Clicked);
    cap.focus = {};
}
/// Has what follows the pointer itself take the press, which it was not told of yet.
static bool handTake(uint32_t clicks) {
    Node *stop = cap.act.get();
    for (Node *n = cap.view.get(); n; n = n->parent) {
        Press p{P_DOWN, n->local(cap.start), {}, cap.button, clicks, mods()};
        p.hand = cap.hand;
        if (n->press(p)) {
            if (cap.w == nullptr) return true;
            cap.taker = Ref(n);
            cap.clicks = clicks;
            vein::cancel(cap.timer); cap.timer = 0;
            tellPoint(P_CANCEL);
            cap.point = cap.drag = cap.act = {};
            setPress(nullptr);
            vein::cancel(cap.lights); cap.lights = 0;
            return true;
        }
        if (n == stop) break;
    }
    return false;
}
void handDown(Window &window, Point p, Node *under, uint32_t hand, uint32_t button, bool waits) {
    Win &w = static_cast<Win &>(window);
    if (cap.w) cancelPointer(nullptr);
    handAt(w, p);
    if (button) { byPen = true; down(w, p, button); byPen = false; if (cap.w) { cap.hand = hand; if (GetCapture() == w.window) ReleaseCapture(); } return; }
    clicked();
    cap.w = &w;
    cap.hand = hand;
    cap.waits = waits;
    cap.view = Ref(under);
    cap.start = cap.last = p;
    cap.time = now();
    cap.button = 0;
    cap.clicks = count(w, p, 0, true);
    if (hooks().pointer) hooks().pointer(w, P_DOWN, p, under);
    for (Node *n = under; n; n = n->outward()) if (Ear *e = n->get<Ear>(); e && e->inside) cap.ears.insert(cap.ears.begin(), Ref(n));
    tellEars(P_DOWN);
    if (cap.w != &w) return;
    Node *action = nullptr, *focus = nullptr;
    bool stays = false;
    for (Node *n = cap.view.get(); n; n = n->parent) {
        Ear *e = n->get<Ear>();
        if (e && e->mask & PRESSES && !cap.point.id) cap.point = Ref(n);
        if (e && e->hold && !cap.hold.id && !action) cap.hold = Ref(n);
        stays = stays || !n->focuses(n->local(p));
        if (!focus && !stays && canFocus(*n) && !(n->paint.flags & F_PRESS) && (!action || takesRows(*n, w))) focus = n;
        if (!action && n->paint.flags & (F_TAP | F_DOUBLE | F_DRAG | F_WINDOW_DRAG | F_PRESS)) action = n;
    }
    cap.focus = Ref(focus);
    cap.act = Ref(action);
    if (action) {
        if (action->paint.flags & F_PRESS) cap.press = Ref(action);
        if (action->paint.flags & F_DRAG) cap.drag = Ref(action);
        cap.slides = sliding(action);
    }
    // What looks pressed says so once it is likely that nothing scrolls.
    if (cap.press.id) {
        if (!waits) setState(action, S_PRESSED, true);
        else cap.lights = after(130, [] { cap.lights = 0; setState(cap.press.get(), S_PRESSED, true); });
    }
    if (!waits) { handFocus(); if (cap.w == &w && handTake(cap.clicks)) return; }
    if (cap.w != &w) return;
    hold();
    tellPoint(P_DOWN);
}
void handDrags() {
    if (!cap.w || !cap.waits) return;
    cap.waits = false;
    vein::cancel(cap.lights);
    cap.lights = 0;
    handFocus();
    if (cap.w) handTake(cap.clicks);
}
bool handSelects() {
    if (!cap.w || !cap.waits) return false;
    cap.waits = false;
    handFocus();
    return cap.w && handTake(2);
}
void pressTaken() {
    if (!cap.w || cap.scrolling) return;
    cap.scrolling = true;
    cap.scroll = {};
    cap.axis = 0;
    vein::cancel(cap.timer);
    vein::cancel(cap.lights);
    cap.timer = cap.lights = 0;
    setPress(nullptr);
    if (tellTaker(P_CANCEL)) cap.taker = {}; else tellPoint(P_CANCEL);
}
void handMoved(Window &window, Point p, bool up) {
    Win &w = static_cast<Win &>(window);
    if (cap.w != &w || !cap.hand) return;
    handAt(w, p);
    const float dx = p.x - cap.last.x, dy = p.y - cap.last.y;
    follow(p);
    if (cap.button == 0 && hooks().pointer) hooks().pointer(w, up ? P_UP : P_MOVE, p, nullptr);
    if (up && cap.button == 0 && !releases.empty()) { tellReleases(w, p); if (cap.w != &w) return; }
    tellEars(up ? P_UP : P_MOVE);
    if (cap.w != &w) return;
    if (cap.scrolling) { if (up) end(); return; }
    if (up && cap.waits) {
        // A tap: all that waited comes now.
        cap.waits = false;
        handFocus();
        if (cap.w != &w) return;
        handTake(cap.clicks);
        if (cap.w != &w) return;
    }
    if (const Ref taker = cap.taker; tellTaker(up ? P_UP : P_MOVE)) {
        if (!up) return;
        end();
        // Nothing is over it any more.
        if (Node *n = taker.get()) n->press({P_LEAVE, n->local(p), {}, 0, 0, mods()});
        return;
    }
    const float far_ = std::hypot(p.x - cap.start.x, p.y - cap.start.y);
    Node *held = cap.hold.get();
    if (cap.timer && (up || far_ > 10 || (held && !inside(*held, held->local(p))))) { vein::cancel(cap.timer); cap.timer = 0; }
    if (cap.waits) return;
    if (cap.slides) {
        Node *to = nullptr, *under = acrossWindows(w, p);
        if (sliding(under)) for (Node *n = under; n && !to; n = n->parent) if (n->paint.flags & F_PRESS) to = n;
        setPress(to);
    }
    if (Node *point = cap.point.get(); point && far_ > 10) if (Ear *e = point->get<Ear>(); e && e->mask & P_MOVE)
        if (Node *press = cap.press.get(); press && press != point && isIn(press, point)) setPress(nullptr);
    Node *press = cap.press.get();
    const bool within = press && press->paint.flags & F_PRESS && inside(*press, pointFor(*press, p)), seen = press && press->state & S_PRESSED;
    if (!up) setState(press, S_PRESSED, within);
    if (Node *drag = cap.drag.get(); drag && !up) event(EV_DRAG, drag->slot, drag->paint.flags & F_DRAG_Y ? dy : dx);
    if (cap.w != &w) return;
    tellPoint(up ? P_UP : P_MOVE);
    if (cap.w != &w || !up) return;
    Node *act = cap.act.get();
    const bool held_ = cap.held, still = far_ <= 10;
    const uint32_t clicks = cap.clicks, f = act ? act->paint.flags : 0;
    const Ref tapped = held_ ? Ref() : within ? cap.press : still && f & (F_TAP | F_DOUBLE) && !(f & F_PRESS) ? cap.act : Ref(), twice = still && !held_ && f & F_DOUBLE && clicks == 2 ? cap.act : Ref();
    // A quick tap is seen for a moment all the same.
    if (press) {
        if (within && !seen && !held_) { setState(press, S_PRESSED, true); after(64, [r = Ref(press)] { if (Node *n = r.get(); n && cap.press.id != n->id) setState(n, S_PRESSED, false); }); }
        else setState(press, S_PRESSED, false);
    }
    end();
    if (Node *n = twice.get()) { event(EV_DOUBLE, n->slot); if (!(n->paint.flags & F_PRESS)) return; }
    if (Node *n = tapped.get(); n && n->paint.flags & (F_TAP | F_PRESS)) event(EV_TAP, n->slot, float(mods()));
}
void penHovers(Window *w, Point p) {
    if (!w) { if (mouse.w && !cap.w) left(mouse.w); return; }
    byPen = true;
    over(static_cast<Win &>(*w), p);
    byPen = false;
    if (!cap.w) look(true);
}

/// A touchpad's gesture stays with what it began on, while that is there.
static struct { Ref on; double until = 0; } gesture;
static void rolled(Win &w, Point p, int raw, bool across) {
    over(w, p);
    const bool precise = raw % WHEEL_DELTA != 0 || now() < gesture.until;
    UINT lines = 3;
    SystemParametersInfoW(across ? SPI_GETWHEELSCROLLCHARS : SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
    Node *under = now() < gesture.until ? gesture.on.get() : nullptr;
    if (!under) under = hit(*w.content, p);
    if (!under) under = w.content;
    if (precise) gesture = {Ref(under), now() + 150};
    const float page = lines == WHEEL_PAGESCROLL ? 0.875f * w.size().h : float(lines) * 100 / 3;
    const float points = float(raw) / WHEEL_DELTA * page;
    const uint32_t m = mods();
    // To the right counts up in Windows, and what is on the left comes back when it counts up here.
    const bool sideways = across || m & M_SHIFT;
    Point d = sideways ? Point{across ? -points : points, 0} : Point{0, points};
    for (Node *n = under; n; n = n->parent) {
        Press press{P_WHEEL, n->local(p), d, 0, 0, m};
        press.wheel[across ? 0 : 1] = raw;
        if (n->press(press)) return;
        if (Ear *e = n->get<Ear>(); e && e->mask & P_WHEEL && (e->axis == 0 || (e->axis == 1) == sideways)) { send(n, 3, P_WHEEL, p, d, {}, 0, 0); return; }
        if (m & M_CTRL || !isScroll(n)) continue;
        auto [x, y] = scrollWays(n);
        // One that runs sideways only goes along with a wheel that turns up and down, unless the page around it does:
        // a page would stop at the first such row the pointer meets.
        if (!precise && x && !y && !sideways) {
            Node *page = n->parent;
            while (page && !(isScroll(page) && scrollWays(page).second)) page = page->parent;
            if (!page && wheel(n, {d.y, 0}, false)) return;
        }
        if ((sideways ? x : y) && wheel(n, d, precise)) return;
    }
}

bool dragsWindow(Win &w, Point p) {
    Node *n = hit(*w.content, p);
    // A scroll view that reaches up there leaves the title bar what it is.
    const bool bar = w.dragsAnywhere || (w.buttons() && p.y < w.titleBar());
    if (!n || n == w.content) return bar;
    for (; n; n = n->parent) {
        if (n->covers(n->local(p))) return false;
        if (n->paint.flags & F_WINDOW_DRAG) return true;
        if (!isScroll(n) && n->hits(n->local(p))) return false;
    }
    return bar;
}

bool pointerMessage(Win &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    const Point p{GET_X_LPARAM(lp) / w.dots, GET_Y_LPARAM(lp) / w.dots};
    result = 0;
    // A finger has the press: the mouse waits.
    if (cap.w && cap.hand && ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL) || msg == WM_CAPTURECHANGED)) return true;
    switch (msg) {
        case WM_LBUTTONDOWN: down(w, p, 0); return true;
        case WM_RBUTTONDOWN: down(w, p, 1); return true;
        case WM_MBUTTONDOWN: down(w, p, 2); return true;
        case WM_XBUTTONDOWN: down(w, p, 2 + GET_XBUTTON_WPARAM(wp)); result = TRUE; return true;
        case WM_LBUTTONUP: if (cap.w == &w && cap.button == 0) step(w, p, true); return true;
        case WM_RBUTTONUP: if (cap.w == &w && cap.button == 1) step(w, p, true); return true;
        case WM_MBUTTONUP: if (cap.w == &w && cap.button == 2) step(w, p, true); return true;
        case WM_XBUTTONUP: if (cap.w == &w && cap.button == 2u + GET_XBUTTON_WPARAM(wp)) step(w, p, true); result = TRUE; return true;
        case WM_MOUSEMOVE:
            // Windows also sends one when nothing moved.
            if (mouse.w == &w && mouse.at.x == p.x && mouse.at.y == p.y) { over(w, p); return true; }
            if (cap.w == &w) step(w, p, false); else { over(w, p); look(true); }
            return true;
        case WM_MOUSELEAVE:
            if (tracked == w.window) tracked = nullptr;
            // Windows also says so when a panel that lets the pointer through opens over it; a move comes after it.
            if (cap.w != &w && !isOver(w)) left(&w);
            return true;
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: {
            POINT q{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(w.window, &q);
            rolled(w, {q.x / w.dots, q.y / w.dots}, GET_WHEEL_DELTA_WPARAM(wp), msg == WM_MOUSEHWHEEL);
            result = msg == WM_MOUSEHWHEEL;
            return true;
        }
        case WM_CAPTURECHANGED: if (cap.w == &w && reinterpret_cast<HWND>(lp) != w.window) cancelPointer(nullptr); return true;
        case WM_SETCURSOR:
            if (LOWORD(lp) != HTCLIENT) { mouse.shape = nullptr; return false; }
            if (mouse.w != &w) { over(w, wherePointer(w)); look(false); }
            SetCursor(mouse.shape);
            result = TRUE;
            return true;
    }
    return false;
}

VEIN_LOAD {
    auto ear = [](uint32_t id, void (*set)(Ear &, Reader &)) {
        onFacet(id, [set](uint32_t, Node *n, Reader r) { if (n) { set(n->ensure<Ear>(), r); repick(); } });
    };
    ear(5, [](Ear &e, Reader &r) { e.mask = r.u32(); e.axis = r.u32(); });
    ear(16, [](Ear &e, Reader &r) { e.cursor = r.has() ? int(r.u32()) : -1; });
    ear(110, [](Ear &e, Reader &r) { e.hover = r.flag(); });
    ear(111, [](Ear &e, Reader &r) { uint32_t ms = r.u32(); e.hold = !r.has() ? 0 : ms ? ms : 500; });
    ear(401, [](Ear &e, Reader &r) { e.slides = r.flag(); });
    ear(640, [](Ear &e, Reader &r) { e.inside = r.u32(); });
    onFacet(522, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        releases.erase(std::remove_if(releases.begin(), releases.end(), [&](const Ref &o) { return !o.get() || o.id == n->id; }), releases.end());
        if (r.flag()) releases.push_back(Ref(n));
    });
}
}
