// `navstack` and `navpage`: a stack of pages of which the top one shows. The others are hidden and keep where they are. A page
// that Blood takes away stays, by `leaves`, until it has moved out of sight, and is let go then.
#include "nav.h"
#include "../controls/flyout.h"
#include "../draw/effect.h"
#include "../overlay/menu.h"
#include <windowsx.h>
#include <cmath>

namespace vein::nav {

enum Move : uint32_t { AS_WINDOWS, SLIDE, FADE, SHARED, AT_ONCE };
/// Facet 460: what grows out of the element with the same key on the other page.
struct Twin : Extra { std::string name; };

/// What lies over both pages while they change: elements on their way from one to the other.
class Flight final : public Node {
public:
    struct Pair { Com<ID2D1Image> from, to; Rect begin, end; };
    std::vector<Pair> pairs;
    std::vector<Ref> covered;              // what the pictures stand for, unseen meanwhile
    float at = 0;                          // of the way
    uint32_t generation = gfx().generation;

    void land() {
        for (const Ref &r : covered) if (Node *n = r.get()) { n->fade = 1; n->redraw(); }
        covered.clear();
    }
    float reach() override { return 0; }
    void draw(Draw &d) override {
        if (generation != gfx().generation) return;
        const auto here = D2D1::Matrix3x2F::ReinterpretBaseType(&d.at);
        for (const Pair &p : pairs) {
            const auto between = [&](float a, float b) { return a + (b - a) * at; };
            const Rect r{between(p.begin.x, p.end.x), between(p.begin.y, p.end.y), between(p.begin.w, p.end.w), between(p.begin.h, p.end.h)};
            // The new one comes over the old one, so that nothing shows through halfway.
            for (int i : {0, 1}) {
                const Rect &own = i ? p.end : p.begin;
                const float much = i ? at : 1;
                if (much <= 0 || own.w <= 0 || own.h <= 0) continue;
                d.dc->SetTransform(D2D1::Matrix3x2F::Scale(r.w / own.w, r.h / own.h) * D2D1::Matrix3x2F::Translation(r.x, r.y) * *here);
                if (much < 1) d.dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), much), nullptr);
                d.dc->DrawImage((i ? p.to : p.from).Get());
                if (much < 1) d.dc->PopLayer();
            }
        }
        d.dc->SetTransform(d.at);
    }
};

class Stack;
class Page final : public Room {
public:
    Stack *of = nullptr;
    uint32_t flags = 0;
    std::string title;
    uint32_t move() const { return flags >> 8 & 7; }
    void args(Reader r) override;
    bool leaves() override;
    void gone() override;
    bool current() const override;
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_PANE; a.name = title; }
    /// Where it belongs, and all of it to be seen.
    void rest() { drawn = frame; fade = 1; redraw(); }
};

class Stack final : public Owner {
public:
    uint32_t flags = 0, depth = 0;
    Page *top = nullptr;                   // the one that shows, or comes
    Page *parting = nullptr;               // that one, once Blood took it away and until the batch is in
    Page *in = nullptr, *out = nullptr;    // while they change

    Stack() { clip = 1; }
    void args(Reader r) override { flags = r.u32(); depth = r.u32(); changed(); }
    void arrange() override {
        const Rect all{0, 0, frame.w, frame.h};
        const float over = covered(*this);
        std::vector<Ref> now;
        for (Page *p : rooms<Page>()) now.push_back(Ref(p));
        for (const Ref &r : now) if (Node *p = r.get()) static_cast<Page *>(p)->give(all, over);
    }
    void gone() override { stopFrames(std::exchange(ticket, 0)); }
    void forget(Page *p) { for (Page **one : {&top, &parting, &in, &out}) if (*one == p) *one = nullptr; }
    /// Blood takes one away: whether it stays for its way out.
    bool keeps(Page &p) {
        changed();
        if (&p == in || &p == out) end();
        Window *w = window();
        if (&p != top || !w || !w->open() || !shows(this)) return false;
        parting = &p;
        return true;
    }

    // ---- Going back

    bool can() const { return depth > 1; }
    void goBack() { if (flags & 1) emit(slot, ON_POP, float(depth - 1)); else emit(slot, ON_BACK); }
    /// Fingers that swipe to where pages go, and nothing in it takes that: over the screen, or over a touchpad.
    uint32_t rolls() override { return can() && flags & 2 ? 1 : 0; }
    bool press(const Press &p) override;

protected:
    void settle() override {
        const auto all = rooms<Page>();
        Page *to = all.empty() ? nullptr : all.back(), *was = parting ? parting : top;
        if (to == was) {
            for (Page *p : all) p->show(p == top || p == in || (p == out && !passing));
            return;
        }
        end();
        parting = nullptr;
        top = to;
        const bool stays = was && !was->leaving, goes = !stays || (to ? to->index : 0) < was->index;
        for (Page *p : all) if (p != to && p != was) p->show(false);
        if (to) { to->show(true); bring(to, was, goes); }
        uint32_t how = !was || !to ? uint32_t(AT_ONCE) : goes ? was->move() : to->move();
        Window *w = window();
        if (!w || !w->open() || !shows(this) || frame.w <= 0) how = AT_ONCE;
        in = to; out = was; back = goes;
        if (was && shows(this)) recent = Ref(this);
        if (Node *f = w ? w->focused() : nullptr; f && was && isIn(f, was)) w->focus(nullptr);
        if (to && was) begin(how);
        const Ref a(to), b(stays ? was : nullptr);
        moved(a, 0, false);
        moved(b, 0, true);
        if (!ticket && !passing) end();
    }
private:
    bool back = false;
    bool passing = false, starts = false;  // through a shader, which draws all of the change
    uint32_t move = AT_ONCE;
    double secs = 0, began = 0;
    Ticket ticket = 0;
    Flight *flight = nullptr;

    static void moved(const Ref &page, float state, bool leaving) {
        if (!page) return;
        Bytes b;
        b.u32(leaving);
        emit(page.slot, ON_MOVED, state, b);
    }
    /// The page that belongs above is drawn after the other.
    void bring(Page *to, Page *was, bool goes) {
        if (!was) return;
        auto a = std::find(children.begin(), children.end(), goes ? was : to), b = std::find(children.begin(), children.end(), goes ? to : was);
        if (a != children.end() && b != children.end() && a < b) std::rotate(a, a + 1, b + 1);
    }
    bool rtl() const { return rightToLeft(this); }
    static bool opaque(const Page *p) { return p && p->paint.opacity >= 1 && argb(p->paint.bg) >> 24 == 255; }

    void begin(uint32_t how) {
        const bool calm = reduceMotion();
        Window *w = window();
        if (!w || !w->open() || !shows(this)) return;
        if (Page &above = back ? *out : *in; art::passes(above)) {
            passing = starts = true;
            // From a picture of the page that goes, alone, to the one that comes.
            art::passThrough(above, *this, {in}, back, [this] { if (std::exchange(passing, false) && !starts) end(); });
            starts = false;
            if (passing) out->show(false);
            return;
        }
        if (how == AT_ONCE) return;
        move = calm ? uint32_t(FADE) : how;
        secs = calm ? 0.15 : move == SLIDE ? 0.35 : move == AS_WINDOWS ? back ? 0.18 : 0.3 : 0.25;
        if (move == SHARED) {
            flight = new Flight;
            pair();
            putIn(flight, this);
            flight->setFrame({0, 0, frame.w, frame.h}, false);
        }
        began = 0;
        step(0);
        ticket = frames([this](double ms) {
            if (began == 0) began = ms;
            const double t = (ms - began) / 1000 / secs;
            if (t < 1 && in && out) { step(t); return true; }
            ticket = 0;
            end();
            return false;
        });
    }
    /// Elements with the same key on both pages.
    void pair() {
        std::vector<std::pair<std::string, Node *>> from, to;
        const auto find = [](auto &self, Node *n, std::vector<std::pair<std::string, Node *>> &all) -> void {
            if (n->hidden) return;
            if (const Twin *k = n->get<Twin>(); k && n->frame.w > 0 && n->frame.h > 0) all.push_back({k->name, n});
            for (Node *c : n->inside()->children) self(self, c, all);
        };
        find(find, out, from);
        find(find, in, to);
        const auto place = [&](Node *n) {
            const Matrix m = n->toWindow();
            const auto at = [&](float x, float y) { return local({x * m._11 + y * m._21 + m._31, x * m._12 + y * m._22 + m._32}); };
            const Point a = at(0, 0), b = at(n->frame.w, n->frame.h);
            return Rect{std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)};
        };
        for (auto &[name, a] : from) for (auto &[other, b] : to) if (name == other) {
            if (seenOf(*a).w <= 0 && seenOf(*b).w <= 0) break;
            Flight::Pair p{picture(*a), picture(*b), place(a), place(b)};
            if (!p.from || !p.to) break;
            // The picture is as large as the element, wherever that stands turned or scaled.
            flight->pairs.push_back(std::move(p));
            for (Node *n : {a, b}) { flight->covered.push_back(Ref(n)); n->fade = 0; n->redraw(); }
            break;
        }
    }
    void step(double t) {
        static const motion::Way glides = motion::curve(0.2, 0.8, 0.2, 1, 1), comes = motion::comes(1);
        const float e = float(motion::share(move == AS_WINDOWS ? comes : glides, t)), w = rtl() ? -frame.w : frame.w;
        if (flight) { flight->at = e; flight->redraw(); }
        if (!in || !out) return;
        if (move == SLIDE) {
            in->drawn = in->frame; out->drawn = out->frame;
            in->drawn.x += back ? -w / 3 * (1 - e) : w * (1 - e);
            out->drawn.x += back ? w * e : -w / 3 * e;
        } else {
            // The one above fades over the other, which shows as it is as long as nothing is seen through the one above.
            Page *above = back ? out : in, *below = back ? in : out;
            const float much = back ? 1 - e : e;
            above->fade = much;
            below->fade = opaque(above) ? 1 : 1 - much;
            if (move == AS_WINDOWS && !back) { in->drawn = in->frame; in->drawn.y += 28 * (1 - e); }
        }
        in->redraw();
        out->redraw();
    }
    /// Both are where they belong, and what Blood took away goes.
    void end() {
        stopFrames(std::exchange(ticket, 0));
        if (std::exchange(passing, false)) art::endPassage(*this);
        Page *a = std::exchange(in, nullptr), *b = std::exchange(out, nullptr);
        if (Flight *f = std::exchange(flight, nullptr)) { f->land(); putAway(f); }
        if (!a && !b) return;
        const Ref came(a), went(b && !b->leaving ? b : nullptr);
        if (a) a->rest();
        if (b) {
            b->rest();
            if (b->leaving) release(*b); else if (b != top) b->show(false);
        }
        redraw();
        moved(came, 1, false);
        moved(went, 1, true);
    }
public:
    /// The one that was used last, for the keys while nothing has them.
    static inline Ref recent;
};

void Page::args(Reader r) {
    index = r.u32();
    flags = r.u32();
    r.color(); r.color(); r.color();
    title = std::string(r.str());
    if (!of) { of = dynamic_cast<Stack *>(parent); hidden = of != nullptr; }
    if (of) of->changed();
}
bool Page::leaves() { return (of && of->keeps(*this)) || Node::leaves(); }
bool Page::current() const { return of ? of->top == this : Room::current(); }
void Page::gone() { if (of) of->forget(this); }

// ---- Back: a button of the mouse, a key, fingers

static Stack *asStack(Node *n) { return dynamic_cast<Stack *>(n); }
/// The innermost one around `n` that can go back.
static Stack *backFrom(Node *n) {
    for (; n; n = n->outward()) if (Stack *s = asStack(n); s && s->can() && !s->leaving) return s;
    return nullptr;
}

/// Fingers on a touchpad, or one on the screen, on their way. Each time they go back once.
static struct { Ref on; float x = 0, y = 0; double last = 0; bool hand = false, precise = false, done = false; } swipe;
static const float FAR_ENOUGH = 100;
bool Stack::press(const Press &p) {
    if (p.phase != P_WHEEL || !rolls() || (!p.hand && !p.wheel[0])) return false;
    const double t = now();
    const bool hand = p.hand != 0;
    // A finger that is lifted says so (`fingers`); a touchpad does not.
    if (swipe.on.id != id || swipe.hand != hand || (!hand && t - swipe.last > 200)) swipe = {Ref(this), 0, hand ? 0 : swipe.y, t, hand};
    swipe.last = t;
    // A wheel that tilts goes by whole notches.
    if (!hand && p.wheel[0] % WHEEL_DELTA) swipe.precise = true;
    if (!hand && !swipe.precise) return false;
    swipe.x += rtl() ? -p.delta.x : p.delta.x;
    if (swipe.done || swipe.x < FAR_ENOUGH || swipe.x < 2 * std::abs(swipe.y)) return true;
    swipe.done = true;
    goBack();
    return true;
}

static bool message(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    static double rolled;
    switch (msg) {
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
            // Fingers that scroll up and down do not go back by the way.
            if (const double t = now(); t - std::exchange(rolled, t) > 200) swipe = {};
            if (msg == WM_MOUSEWHEEL) swipe.y += GET_WHEEL_DELTA_WPARAM(wp) * 100.f / WHEEL_DELTA;
            return false;
        case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: {
            // A press beside a menu, or what a control opened, only closes that.
            if (GET_XBUTTON_WPARAM(wp) != XBUTTON1 || menu::isOpen() || controls::flyout::isOpen()) return false;
            const float dots = w.scale();
            Stack *s = backFrom(under(w, {GET_X_LPARAM(lp) / dots, GET_Y_LPARAM(lp) / dots}, [](Node &n) { return asStack(&n) != nullptr; }));
            if (!s) return false;
            result = TRUE;
            s->goBack();
            return true;
        }
        case WM_APPCOMMAND: {
            if (GET_APPCOMMAND_LPARAM(lp) != APPCOMMAND_BROWSER_BACKWARD || menu::isOpen()) return false;
            Node *f = w.focused();
            Stack *s = backFrom(f ? f : Stack::recent.get());
            if (!s || s->window() != &w || !shows(s)) return false;
            result = TRUE;
            s->goBack();
            return true;
        }
    }
    return false;
}

VEIN_LOAD {
    onNative("navstack", [] { return new Stack; });
    onNative("navpage", [] { return new Page; });
    onFacet(460, [](uint32_t, Node *n, Reader r) { if (n) { if (r.has()) n->ensure<Twin>().name = std::string(r.str()); else n->drop<Twin>(); } });
    hooks().message = message;
    hooks().pointer = [](Window &w, uint32_t phase, Point, Node *under) {
        if (phase != P_DOWN) return;
        swipe = {};
        // A toolbar is for what lies below it.
        if (under && w.toolbar() && isIn(under, w.toolbar())) return;
        Node *n = under;
        while (n && !asStack(n)) n = n->outward();
        Stack::recent = Ref(n);
    };
    // Blood hears Escape and Alt+Left itself while the keyboard is with something in the stack.
    hooks().unused = [](Window &w, const Key &k) {
        if (!k.down || k.repeat || w.focused() || !((k.vk == VK_ESCAPE && !k.mods) || (k.vk == VK_LEFT && k.mods == M_ALT))) return false;
        // A button for it comes first.
        if (k.vk == VK_ESCAPE && controls::escapes(w)) return false;
        Stack *s = backFrom(Stack::recent.get());
        if (!s || s->window() != &w || !shows(s)) return false;
        if (Node *stage = hooks().stage ? hooks().stage(w) : nullptr; stage && !isIn(s, stage)) return false;
        s->goBack();
        return true;
    };
}
}
