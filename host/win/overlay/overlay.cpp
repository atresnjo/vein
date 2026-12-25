// `View.overlay`: where it goes, when it closes, and who has the keyboard while it is open.
#include "overlay.h"
#include "menu.h"
#include "../access/access.h"
#include "../controls/flyout.h"
#include <algorithm>
#include <dwmapi.h>
#include <windowsx.h>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "user32.lib")

namespace vein::over {

static std::vector<Floating *> &open_() { static auto &all = *new std::vector<Floating *>; return all; }
const std::vector<Floating *> &all() { return open_(); }
static bool isOpen(Floating *f) { return std::find(open_().begin(), open_().end(), f) != open_().end(); }
Floating *around(const Node *n) {
    while (n && !n->floats) n = n->parent;
    return dynamic_cast<Floating *>(const_cast<Node *>(n));
}
/// What it all belongs to in the end: a window, or a panel of its own, which an icon in the taskbar has.
static Window *baseOf(Window *w) {
    while (w && w->owner()) w = w->owner();
    return w;
}
Floating *topModal(Window &w) {
    Window *host = baseOf(&w);
    for (size_t i = open_().size(); i-- > 0;) if (Floating *f = open_()[i]; f->modal && host && f->home() == host) return f;
    return nullptr;
}
static bool keyed;
bool byKeyboard() { return keyed; }

// ---- Where they lie in a window

/// Holds the boxes and covers of one window, above its content.
class Layer final : public Node {
public:
    Window *of;
    explicit Layer(Window *w) : of(w) {}
};
static std::vector<Layer *> layers;
static Layer *layerOf(Window *w, bool make) {
    for (Layer *l : layers) if (l->of == w) return l;
    if (!make) return nullptr;
    auto *l = new Layer(w);
    layers.push_back(l);
    putIn(l, w->root());
    l->setFrame({0, 0, w->size().w, w->size().h}, false);
    return l;
}
/// Closes the way to a box: for one the pointer goes through, or that is on its way out.
struct Shut : Decor { bool on = false; bool reaches(Node &, Point) override { return !on; } };

// ---- The cover

Cover::Cover() : strip(new Node) {
    strip->paint.flags = F_WINDOW_DRAG;
    putIn(strip, this);
}
void Cover::setFrame(Rect r, bool animate) {
    Node::setFrame(r, animate);
    Window *w = window();
    strip->setFrame({0, 0, r.w, w ? w->titleBar() : 0}, false);
}
void Cover::draw(Draw &d) {
    D2D1_COLOR_F c = vein::color(color);
    c.a *= float(std::clamp(shown.at(now()), 0.0, 1.0)) * std::clamp(drive, 0.f, 1.f);
    if (c.a > 0) d.dc->FillRectangle(D2D1::RectF(0, 0, drawn.w, drawn.h), brush(c));
}
void Cover::gone() { if (ticket) stopFrames(std::exchange(ticket, 0)); }
void Cover::run(bool ends) {
    if (ticket) stopFrames(ticket);
    ticket = frames([this, ends](double ms) {
        redraw();
        if (shown.moves(ms)) return true;
        ticket = 0;
        if (ends) putAway(this);
        return false;
    });
}
void Cover::come(double secs) {
    if (secs <= 0) { shown.set(1); redraw(); return; }
    shown.go(1, motion::curve(0, 0, 1, 1, secs));
    run(false);
}
void Cover::leave(double secs) {
    if (secs <= 0) { putAway(this); return; }
    shown.go(0, motion::curve(0, 0, 1, 1, secs));
    run(true);
}

// ---- What overlays and sheets have in common

Floating::Floating() {
    floats = FLOATS;
    wanted.opacity = 1;
    open_().push_back(this);
    for (Window *w : windows()) if (w->active()) before = w->hwnd();
    // Once what Blood says of it is all here, its content too.
    afterCommit([r = this] { if (isOpen(r)) r->place(); });
}
Floating::~Floating() { open_().erase(std::remove(open_().begin(), open_().end(), this), open_().end()); }
Node *Floating::anchor() const {
    // One described in a window of its own hangs from the page in it.
    if (Node *n = from.get()) return n->kind == K_WINDOW ? n->inside() : n;
    return windows().empty() ? nullptr : windows()[0]->root();
}
Window *Floating::home() const {
    Node *a = anchor();
    return a ? baseOf(a->window()) : nullptr;
}
float Floating::lead() const { return panel && !frosted ? 36.f : 0.f; }
void Floating::setFrame(Rect r, bool animate) {
    size = {r.w, r.h};
    Node::setFrame({lead(), lead(), r.w, r.h}, animate);
    if (box) redraw();
}
void Floating::setPaint(const VeinPaint &p) { wanted = p; dress(); }
bool Floating::hits(Point p) { return p.x >= 0 && p.y >= 0 && p.x < frame.w && p.y < frame.h; }

void Floating::dress() {
    VeinPaint p = wanted;
    if (frosted && panel) {
        // Windows has two sizes of corners, and draws the shadow with them.
        const DWORD round = p.radius >= 6 ? DWMWCP_ROUND : p.radius >= 2 ? DWMWCP_ROUNDSMALL : DWMWCP_DONOTROUND;
        const COLORREF edge = p.borderWidth > 0 ? DWMWA_COLOR_NONE : DWMWA_COLOR_DEFAULT;
        DwmSetWindowAttribute(panel->hwnd(), DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof round);
        DwmSetWindowAttribute(panel->hwnd(), DWMWA_BORDER_COLOR, &edge, sizeof edge);
        p.radius = p.radius >= 6 ? 8.f : p.radius >= 2 ? 4.f : 0.f;
        p.flags &= ~uint32_t(F_SHADOW);
    }
    Node *by = carrier.get();
    frost(*this, material && !by);
    if (by) frost(*by, material);
    Node::setPaint(p);
}
void Floating::open(bool detached) {
    Window *owner = anchor()->window();
    back = Ref(owner->focused());
    box = new Node;
    box->ensure<Shut>();
    box->decorate(box->get<Shut>());
    if (detached) {
        frosted = material && !carrier.get();
        panel = openPanel(owner, passive, frosted);
        putIn(box, panel->root());
    } else putIn(box, layerOf(baseOf(owner), true));
    putIn(this, box);
    Node::setFrame({lead(), lead(), size.w, size.h}, false);
    dress();
    update();
}
void Floating::update() {
    floats = FLOATS | (modal ? FLOATS_MODAL : 0) | (passive ? FLOATS_ASIDE : 0);
    if (!box || closing) return;
    if (modal && !cover) {
        Layer *layer = layerOf(home(), true);
        cover = new Cover;
        // Under its box, or over all that is in the window when it has a panel.
        putIn(cover, layer);
        if (!panel) std::rotate(std::find(layer->children.begin(), layer->children.end(), box), layer->children.end() - 1, layer->children.end());
        cover->setFrame({0, 0, layer->frame.w, layer->frame.h}, false);
        cover->come(scripted() ? 0 : 0.16);
    } else if (!modal) uncover(0);
    if (cover) { cover->color = smoke; cover->redraw(); }
}
void Floating::uncover(double secs) { if (cover) std::exchange(cover, nullptr)->leave(secs); }
void Floating::put(Rect to) {
    Window *host = home();
    const float dots = host->scale(), l = lead();
    if (panel) {
        const LONG x = LONG(std::lround((to.x - l) * dots)), y = LONG(std::lround((to.y - l) * dots));
        box->setFrame({0, 0, to.w + 2 * l, to.h + 2 * l}, false);
        placePanel(panel, {x, y, x + LONG(std::ceil((to.w + 2 * l) * dots - 0.01f)), y + LONG(std::ceil((to.h + 2 * l) * dots - 0.01f))}, dots);
    } else if (box->frame.x != to.x || box->frame.y != to.y || box->frame.w != to.w || box->frame.h != to.h) box->setFrame(to, false);
    if (Shut *s = box->get<Shut>()) s->on = away || passive;
    if (std::exchange(hid, away) != away) { box->fade = away ? 0.f : 1.f; box->redraw(); }
    show();
}
void Floating::show() {
    // Its panel is drawn before it is on the screen, and has the keyboard only then.
    if (panel && !scripted() && !IsWindowVisible(panel->hwnd())) return;
    if (std::exchange(shown, true)) return;
    if (!modal || scripted()) return;
    Window *host = home();
    if (panel) {
        for (Window *w : windows()) if (w->active() && baseOf(w) == host) { SetFocus(panel->hwnd()); break; }
    } else if (Window *w = window(); w && !(w->focused() && isIn(w->focused(), this))) w->focus(nullptr);
}

// ---- Its end

void Floating::begin() {
    if (std::exchange(begun, true)) return;
    closing = true;
    Window *in = window();
    const bool held = in && !panel && in->focused() && isIn(in->focused(), this);
    open_().erase(std::remove(open_().begin(), open_().end(), this), open_().end());
    if (box) if (Shut *s = box->get<Shut>()) s->on = true;
    if (held) afterCommit([w = in->hwnd(), back = back] {
        Window *in = Window::of(w);
        Node *n = back.get();
        if (in && n && !n->leaving && n->window() == in && !in->focused()) in->focus(n);
    });
    if (panel && panel->active() && !scripted()) {
        // To where the keyboard came from, but not to a panel that is on its way out as well.
        Window *to = Window::of(before);
        if (to && to->panel() && std::none_of(open_().begin(), open_().end(), [&](Floating *f) { return f->panel == to; })) to = nullptr;
        if (!to || !to->open() || to == panel) to = hostOf(panel);
        if (to && to->open()) SetFocus(to->hwnd());
    }
}
bool Floating::leaves() {
    begin();
    if (!box || !shown || away || scripted()) { uncover(0); return false; }
    if (motion::leaveWithin(*this, [this] { release(*this); })) {
        const double ms = motion::exitLeft(*this);
        uncover(ms > 0 ? ms / 1000 : 0.16);
        if (frosted && panel) thawPanel(panel);
        return true;
    }
    uncover(0.16);
    return fades();
}
void Floating::close() {
    if (box) putAway(std::exchange(box, nullptr));
    if (panel) closePanel(std::exchange(panel, nullptr));
}
void Floating::gone() {
    begin();
    if (parent) { box = nullptr; cover = nullptr; } // they go with what is around them
    uncover(0);
    close();
}
void Floating::abandon() {
    begin();
    cover = nullptr;
    Node *b = std::exchange(box, nullptr);
    if (b) putAway(b); // and this in it
    if (panel) closePanel(std::exchange(panel, nullptr));
}

// ---- The overlay

enum { FROM_HERE, FROM_POINTER, FROM_CENTER, FROM_EDGE };
enum { BOTTOM, TOP, RIGHT, LEFT, OVER };
enum { FLIP = 1, MODAL = 4, DISMISS = 8, PASSIVE = 16, MATERIAL = 64, DETACH = 128 };

/// What a node covers in its window, with the transforms around it.
static Rect inWindow(const Node &n) {
    const Matrix m = n.toWindow();
    float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
    for (Point p : {Point{0, 0}, Point{n.frame.w, 0}, Point{0, n.frame.h}, Point{n.frame.w, n.frame.h}}) {
        const float x = p.x * m._11 + p.y * m._21 + m._31, y = p.x * m._12 + p.y * m._22 + m._32;
        l = std::min(l, x); t = std::min(t, y); r = std::max(r, x); b = std::max(b, y);
    }
    return {l, t, r - l, b - t};
}
static bool scrolledAway(const Node &n) {
    const Rect own = inWindow(n);
    for (const Node *p = &n; p; p = p->parent) {
        if (p->hidden) return true;
        if (p->floats) { Floating *f = around(p); return f && f->away; }
        if (p == &n || !isScroll(p)) continue;
        const Rect o = inWindow(*p);
        // One without a size counts as long as it is not outside.
        if (own.x + own.w + 0.5f < o.x || own.x - 0.5f > o.x + o.w || own.y + own.h + 0.5f < o.y || own.y - 0.5f > o.y + o.h) return true;
    }
    return false;
}
static float along(uint32_t align, float lo, float hi, float size) { return align == 0 ? lo : align == 2 ? hi - size : (lo + hi - size) / 2; }
static float within(float v, float lo, float hi, float size) { return std::max(std::min(v, hi - size), lo); }

class Overlay final : public Floating {
public:
    Overlay() {
        // Where the pointer was when it opened, if it led to it.
        pointed = !scripted() && !byKeyboard() && !access::asked();
        point = pointerAt();
    }
    void set(Reader r) {
        if (!r.has()) return;
        origin = r.u32(); side = r.u32(); align = r.u32();
        gap = r.f32(); margin = r.f32();
        flags = r.u32();
        smoke = r.color();
        if (!told) { went = side; told = true; }
        modal = flags & MODAL; dismiss = flags & DISMISS; passive = flags & PASSIVE;
        if (material != bool(flags & MATERIAL)) { material = flags & MATERIAL; if (box) dress(); }
        if (!box) return;
        update();
        redraw();
        // It may have to go elsewhere, and where that is shows only after the batch.
        afterCommit([this] { if (isOpen(this)) place(); });
    }
    void ask(Why why) override { emit(slot, 4, float(why)); }
    void place() override {
        Node *a = anchor();
        Window *w = a ? a->window() : nullptr, *host = baseOf(w);
        if (closing || !w || !host || !host->open()) return;
        // What comes from a panel is above it only in a panel, too.
        if (!box) {
            const POINT p = point;
            at = w->fromScreen(p);
            open((flags & DETACH && origin != FROM_EDGE) || w->panel());
        }
        const float dots = host->scale();
        // In points of the window, or for a panel of the screen.
        auto there = [&](Window *of, Rect r) {
            if (!panel) return r;
            const POINT p = of->screen({r.x, r.y});
            return Rect{p.x / dots, p.y / dots, r.w, r.h};
        };
        const Rect whole = there(host, {0, 0, host->size().w, host->size().h});
        const float title = host->titleBar();
        const Rect area{whole.x, whole.y + title, whole.w, std::max(0.f, whole.h - title)};
        Rect o = there(w, inWindow(*a));
        if (origin == FROM_POINTER) {
            if (pointed) o = there(w, {at.x, at.y, 0, 0});
            else {
                // No pointer led to it: the middle of what is seen of its anchor.
                const Rect seen = seenOf(*a);
                if (seen.w > 0 && seen.h > 0) o = there(w, seen);
                o = {o.x + o.w / 2, o.y + o.h / 2, 0, 0};
            }
        }
        Rect room = area;
        if (panel && !scripted()) {
            const POINT middle{LONG((o.x + o.w / 2) * dots), LONG((o.y + o.h / 2) * dots)};
            MONITORINFO m{sizeof m};
            HMONITOR on = origin < FROM_CENTER ? MonitorFromPoint(middle, MONITOR_DEFAULTTONULL) : nullptr;
            if (!on) on = MonitorFromWindow(host->hwnd(), MONITOR_DEFAULTTONEAREST);
            if (GetMonitorInfoW(on, &m)) room = {m.rcWork.left / dots, m.rcWork.top / dots, (m.rcWork.right - m.rcWork.left) / dots, (m.rcWork.bottom - m.rcWork.top) / dots};
        }
        const float l = room.x + margin, t = room.y + margin, r = room.x + room.w - margin, b = room.y + room.h - margin, tall = std::max(0.f, area.h - 2 * margin);
        float x, y;
        uint32_t to = side;
        if (origin == FROM_CENTER) {
            x = along(1, whole.x, whole.x + whole.w, size.w);
            y = to == TOP ? area.y + margin + std::min(tall / 5, std::max(tall - 420, 0.f)) : along(1, whole.y, whole.y + whole.h, size.h);
        } else if (origin == FROM_EDGE) {
            const float el = area.x + margin, et = area.y + margin, er = area.x + area.w - margin, eb = area.y + area.h - margin;
            x = to == LEFT ? el : to == RIGHT ? er - size.w : along(align, el, er, size.w);
            y = to == BOTTOM ? eb - size.h : to == LEFT || to == RIGHT ? along(align, et, eb, size.h) : et;
        } else {
            const float space[4] = {b - (o.y + o.h) - gap, o.y - gap - t, r - (o.x + o.w) - gap, o.x - gap - l};
            if (flags & FLIP && to < OVER) {
                const uint32_t other = to ^ 1;
                const float needs = to < RIGHT ? size.h : size.w;
                if (space[to] < needs && (space[other] >= needs || space[other] > space[to])) to = other;
            }
            x = to == RIGHT ? o.x + o.w + gap : to == LEFT ? o.x - gap - size.w : along(align, o.x, o.x + o.w, size.w);
            y = to == BOTTOM ? o.y + o.h + gap : to == TOP ? o.y - gap - size.h : to == OVER ? o.y + gap : along(align, o.y, o.y + o.h, size.h);
        }
        auto whole_ = [&](float v) { return std::round(v * dots) / dots; };
        away = origin == FROM_HERE && scrolledAway(*a);
        if (to != went) { went = to; post([r = Ref(this), to] { if (Node *n = r.get()) emit(n->slot, 13, float(to)); }); }
        put({whole_(within(x, l, r, size.w)), whole_(within(y, t, b, size.h)), size.w, size.h});
    }
private:
    uint32_t origin = FROM_HERE, side = BOTTOM, align = 0, flags = 0, went = BOTTOM;
    float gap = 0, margin = 0;
    bool pointed = false, told = false;
    POINT point{};                 // where the pointer was on the screen, and in the window of its anchor
    Point at;
};

// ---- What closes them

static void placeAll(Window *host) {
    static bool under;
    if (under) return;
    under = true;
    if (Layer *l = layerOf(host, false); l && (l->frame.w != host->size().w || l->frame.h != host->size().h)) {
        l->setFrame({0, 0, host->size().w, host->size().h}, false);
        for (Node *c : l->children) if (auto *cover = dynamic_cast<Cover *>(c)) cover->setFrame({0, 0, l->frame.w, l->frame.h}, false);
    }
    const auto now = open_();
    // One that came before its window showed has no box yet, and opens now.
    for (Floating *f : now) if (isOpen(f) && f->home() == host) f->place();
    under = false;
}

/// A press is told to every overlay it is outside of, from the top down to one it is in. The app closes them, or not: a
/// press on what opened one is outside, too. True when nobody else hears of the press.
static bool pressed(Window &w, Node *hit, bool chrome) {
    bool above = false;
    const auto now = open_();
    for (size_t i = now.size(); i-- > 0;) {
        Floating *f = now[i];
        if (!isOpen(f) || !f->box) continue;
        bool inside = false;
        for (Node *n = hit; n && !inside; n = n->parent) inside = n == f;
        if (hit && isIn(hit, f)) {
            if (f->modal) break;
            above = above || inside;
            continue;
        }
        if (f->modal) {
            if (f->home() != baseOf(&w)) continue;
            if (above || chrome) break; // the title bar still moves the window
            if (f->dismiss) f->ask(Floating::OUTSIDE);
            return true;
        }
        if (f->dismiss) f->ask(Floating::OUTSIDE);
    }
    return false;
}
/// Escape is for the top one, unless what has the focus in it takes the key.
static bool escaped(Window &w, const Key &k) {
    if (k.vk != VK_ESCAPE || k.mods || !k.down) return false;
    // What a control in it opened goes first, and so does the bar of menus.
    if (controls::flyout::isOpen() || menu::barShows()) return false;
    for (size_t i = open_().size(); i-- > 0;) {
        Floating *f = open_()[i];
        if (!f->box || f->home() != baseOf(&w) || !(f->dismiss || f->modal)) continue;
        if (Node *n = w.focused(); n && around(n) == f && keyToFocus(w, k)) return true;
        // Held on, it closed something above this one.
        if (isOpen(f) && f->dismiss && !k.repeat) f->ask(Floating::ESCAPE);
        return true;
    }
    return false;
}
/// The keyboard went to `w`, or to another app when it is null.
static void blurred(Window *w) {
    if (scripted()) return;
    const auto now = open_();
    for (size_t i = now.size(); i-- > 0;) {
        Floating *f = now[i];
        if (isOpen(f) && f->box && f->dismiss && !f->modal && (!w || f->home() != baseOf(w))) f->ask(Floating::BLUR);
    }
}
/// Under a modal overlay in a panel, the window it belongs to does not get the keyboard back.
static void refocus(Window &w) {
    Floating *f = topModal(w);
    if (!f || !f->panel || scripted()) return;
    for (Window *one = &w; one; one = one->owner()) if (one == f->panel) return;
    post([f, h = w.hwnd()] { if (isOpen(f) && f->panel && GetFocus() == h) SetFocus(f->panel->hwnd()); });
}

static bool overlayMessage(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    switch (msg) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN: keyed = true; return false;
        case WM_MOUSEMOVE: {
            // One comes also when something opened under a pointer that rests.
            static POINT last;
            POINT p;
            if (keyed && GetCursorPos(&p) && (p.x != last.x || p.y != last.y)) keyed = false;
            GetCursorPos(&last);
            return false;
        }
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
            keyed = false;
            if (menu::isOpen() || open_().empty() || controls::flyout::closedBy(w, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) return false;
            // The panel of a control is where the control is.
            if (Node *of = controls::flyout::of(w); !pressed(w, of ? of : under(w, {GET_X_LPARAM(lp) / w.scale(), GET_Y_LPARAM(lp) / w.scale()}), false)) return false;
            result = msg == WM_XBUTTONDOWN;
            return true;
        case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: case WM_NCMBUTTONDOWN:
            keyed = false;
            if (!menu::isOpen() && !open_().empty()) pressed(w, nullptr, true);
            return false;
        case WM_ACTIVATE: if (LOWORD(wp) != WA_INACTIVE) blurred(&w); return false;
        case WM_ACTIVATEAPP: if (!wp && !w.panel()) blurred(nullptr); return false;
        case WM_SETFOCUS: refocus(w); return false;
        case WM_MOVE: if (!w.owner()) placeAll(&w); return false;
        // Windows takes the panels along when their window is minimized, but not when it is hidden.
        case WM_SHOWWINDOW: if (!w.panel() && !wp && !lp) for (Floating *f : std::vector<Floating *>(open_())) if (isOpen(f) && f->panel && f->home() == &w) hidePanel(f->panel); return false;
    }
    return false;
}

VEIN_LOAD {
    onKind(K_OVERLAY, [](uint32_t, uint32_t) -> Node * { return new Overlay; });
    onFacet(9, [](uint32_t, Node *n, Reader r) { if (auto *o = dynamic_cast<Overlay *>(n)) o->set(r); });
    // `base.carries_material`: the node takes its overlay's material along.
    onFacet(411, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        afterCommit([ref = Ref(n), on = r.has()] {
            Node *n = ref.get();
            Floating *f = around(n);
            if (!f) return;
            if (!on) frost(*n, false);
            f->carrier = on ? ref : Ref();
            f->dress();
        });
    });
    motion::onBackdrop([](Node &n, float share) {
        Floating *f = around(&n);
        if (f && f->cover && f->cover->drive != share) { f->cover->drive = share; f->cover->redraw(); }
    });
    hooks().message = overlayMessage;
    hooks().key = [](Window &w, const Key &k) { return !menu::isOpen() && escaped(w, k); };
    hooks().stage = [](Window &w) -> Node * { return topModal(w); };
    hooks().plates = [](Node &a) {
        std::vector<Node *> on;
        for (Floating *f : open_()) if (f->box && f->anchor() == &a && !f->away && !f->modal && !f->passive) on.push_back(f);
        return on;
    };
    hooks().drawing = [](Window &w) { if (!open_().empty()) placeAll(baseOf(&w)); };
    hooks().closing = [](Window &w) {
        // A panel that closes with what is in it; or one a window takes along.
        const auto now = open_();
        if (!w.owner()) for (size_t i = now.size(); i-- > 0;) if (isOpen(now[i]) && now[i]->home() == &w) now[i]->abandon();
        for (size_t i = 0; i < layers.size(); i++) if (layers[i]->of == &w) { Layer *l = layers[i]; layers.erase(layers.begin() + i); putAway(l); break; }
    };
}
}
