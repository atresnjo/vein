// `navsplit` and `navcolumn`: a sidebar on the backdrop of the window, and beside it, on a layer of their own, a list and what
// is chosen in it. The edges between them can be dragged, and where they were is kept by name. Where there is no room for it
// the sidebar is over the others, for as long as the user wants something in it.
#include "nav.h"
#include "../controls/flyout.h"
#include "../overlay/menu.h"
#include "../overlay/overlay.h"
#include "../overlay/words.h"
#include "../system/system.h"
#include <cmath>

namespace vein::nav {
using namespace controls;

class Split;
class Column final : public Room {
public:
    void args(Reader r) override;
    Split *split() const;
    bool hits(Point p) override;
    void draw(Draw &d) override;
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_PANE; if (index == 0) a.name = words::own(words::Sidebar); }
};

/// Between two columns.
class Edge final : public Control {
public:
    static constexpr float WIDE = 8;
    Edge(Split &of, bool side) : of(of), side(side) {}
    bool takesKeys() override { return false; }
    int chosen() override { return -1; }
    uint32_t cursor(Point) override { return 6; }
    uint32_t drags(Point) override { return 1; }
    bool down(const Press &p) override;
    void moved(const Press &p) override;
    void up(const Press &p, bool cancelled) override;
    void draw(Draw &d) override;
    void axAbout(uint32_t, access::About &a) override;
    bool axStep(uint32_t, int by) override;
    bool axSet(uint32_t, double to) override;
private:
    Split &of;
    bool side;                 // the sidebar's edge, else the list's
    float from = 0, was = 0;
    bool pulls = false;
    float along(const Press &p) const;
};

static const wchar_t *const KEPT_COLUMNS = L"columns";
/// What a column may take and wants, as the app says, or as it is usual.
struct Breadth {
    float least, wants, most;
    static Breadth read(Reader &r, Breadth usual) {
        const float min = r.f32(), ideal = r.f32(), max = r.f32();
        Breadth b;
        b.least = min > 0 ? min : ideal > 0 ? std::min(usual.least, ideal) : max > 0 ? std::min(usual.least, max) : usual.least;
        b.most = std::max(max > 0 ? max : std::max(usual.most, ideal), b.least);
        b.wants = std::clamp(ideal > 0 ? ideal : usual.wants, b.least, b.most);
        return b;
    }
};

class Split final : public Owner {
public:
    static constexpr float LEAST = 240;   // of what is chosen
    bool three = false, wanted = true;    // the sidebar shows where there is room
    bool peeks = false, narrow = false;   // it is over the others now; there is no room beside them
    Breadth sideWay{180, 240, 400}, listWay{220, 300, 480};
    float sideWide = 0, listWide = 0;     // as the user has them, 0 as they want to be
    std::string name;

    Split() {
        clip = 1;
        // What Blood puts in it goes under what the host has over it.
        putIn(over = new Node, this);
        for (Edge **e : {&sideEdge, &listEdge}) { *e = new Edge(*this, e == &sideEdge); putIn(*e, over); seat(*e); }
    }
    void args(Reader r) override {
        const uint32_t flags = r.u32();
        r.u32(); // the column in front, where they would be one stack
        three = flags & 1;
        const bool on = flags & 2, first = !heard;
        sideWay = Breadth::read(r, {180, 240, 400});
        listWay = Breadth::read(r, {220, 300, 480});
        name = std::string(r.str());
        if (first) { heard = true; recall(); }
        // The user may have put it away without the app having a say in that: only another word of it counts.
        if (first || on != said) { said = on; fold(on, first); }
        changed();
    }
    float side() const { return std::clamp(sideWide > 0 ? sideWide : sideWay.wants, sideWay.least, sideWay.most); }
    float list() const {
        if (!three) return 0;
        const float room = frame.w - (beside() ? side() : 0) - LEAST;
        return std::max(std::min(std::clamp(listWide > 0 ? listWide : listWay.wants, listWay.least, listWay.most), room), std::min(listWay.least, frame.w / 2));
    }
    /// Whether the sidebar has room of its own.
    bool beside() const { return wanted && !narrow; }
    bool visible() const { return narrow ? peeks : wanted; }
    bool rtl() const { return rightToLeft(this); }
    Rect turned(Rect r) const { return rtl() ? Rect{frame.w - r.x - r.w, r.y, r.w, r.h} : r; }
    /// How much of the sidebar is in: all of it at 1.
    float share() const { return std::clamp(float(slides.at(now())), 0.f, 1.f); }

    void arrange() override {
        const float w = frame.w, h = frame.h;
        if (w <= 0 || h <= 0) return;
        const bool was = narrow;
        narrow = w < sideWay.least + (three ? listWay.least : 0) + LEAST;
        if (narrow != was) { peeks = false; slides.set(beside() ? 1 : 0); }
        const bool moves = slides.moves(now());
        const float top = covered(*this), s = std::min(side(), narrow ? std::max(w - 48, 100.f) : w), in = share();
        const float at = narrow ? 0 : s * in, l = list();
        // While it slides the others have the size already that they have without it, so that Blood lays them out once.
        const float rest = narrow || (moves || !beside()) ? w : w - s;
        place(*over, {0, 0, w, h});
        place(*sideEdge, turned({s - Edge::WIDE / 2, 0, Edge::WIDE, h}));
        place(*listEdge, turned({at + l - Edge::WIDE / 2, top, Edge::WIDE, h - top}));
        sideEdge->hidden = !beside() || moves;
        listEdge->hidden = !three || moves;
        const float now[6] = {w, h, top, s * in, l, float(narrow)};
        if (memcmp(now, laid, sizeof now)) { memcpy(laid, now, sizeof now); redraw(); }
        const auto all = rooms<Column>();
        // Over the others it is the last to be drawn; Blood has it first.
        if (narrow && peeks) for (Column *c : all) if (c->index == 0) {
            auto here = std::find(children.begin(), children.end(), c), end = std::find(children.begin(), children.end(), over);
            if (here + 1 != end) { std::rotate(here, here + 1, end); redraw(); }
        }
        std::vector<std::pair<Ref, Rect>> to;
        for (Column *c : all) {
            c->show(c->index > 0 ? c->index == 2 || three : visible() || moves);
            to.push_back({Ref(c), turned(c->index == 0 ? Rect{-s * (1 - in), 0, s, h} : c->index == 1 ? Rect{at, 0, l, h} : Rect{at + l, 0, std::max(rest - l, 1.f), h})});
        }
        for (auto &[r, room] : to) if (Node *c = r.get()) static_cast<Column *>(c)->give(room, top);
    }

    /// The user shows it or puts it away.
    void toggle() {
        if (narrow) { peek(!peeks); return; }
        fold(!wanted, false);
        tell();
    }
    void tell() {
        if (!live()) return; // the columns told their sizes before
        Bytes b;
        b.u32(1);
        emit(slot, ON_SPLIT, wanted ? 1 : 0, b);
    }
    void peek(bool on) {
        if (peeks == on) return;
        peeks = on;
        slide(on, false);
    }
    void gone() override { stopFrames(std::exchange(ticket, 0)); }
    void draw(Draw &d) override;

    // ---- Widths

    float wideOf(bool isSide) const { return isSide ? side() : list(); }
    const Breadth &wayOf(bool isSide) const { return isSide ? sideWay : listWay; }
    void widen(bool isSide, float to) {
        const Breadth &b = wayOf(isSide);
        const float room = frame.w - LEAST - (isSide ? three ? listWay.least : 0 : beside() ? side() : 0);
        (isSide ? sideWide : listWide) = std::max(std::clamp(to, b.least, b.most), 0.f);
        if (room > b.least) (isSide ? sideWide : listWide) = std::min(isSide ? sideWide : listWide, room);
        arrange();
        placeToolbars();
    }
    void keep() const {
        if (name.empty() || scripted()) return;
        auto all = sys::keptPairs(KEPT_COLUMNS);
        for (auto [which, wide] : {std::pair{"/sidebar", sideWide}, std::pair{"/content", listWide}}) {
            const std::string key = name + which;
            std::erase_if(all, [&](auto &one) { return one.first == key; });
            if (wide > 0) all.emplace_back(key, std::to_string(std::lround(wide)));
        }
        sys::keepPairs(KEPT_COLUMNS, std::move(all));
    }
    void fold(bool on, bool at_once) {
        wanted = on;
        if (!narrow) slide(on, at_once);
    }
private:
    Node *over;
    Edge *sideEdge = nullptr, *listEdge = nullptr;
    float laid[6] = {};
    bool heard = false, said = true;
    motion::Number slides{1};
    Ticket ticket = 0;

    void recall() {
        if (name.empty() || scripted()) return;
        for (auto &[key, wide] : sys::keptPairs(KEPT_COLUMNS)) {
            if (key == name + "/sidebar") sideWide = strtof(wide.c_str(), nullptr);
            if (key == name + "/content") listWide = strtof(wide.c_str(), nullptr);
        }
    }
    void slide(bool on, bool at_once) {
        if (!at_once && slides.goal() == (on ? 1 : 0)) return;
        Window *w = window();
        if (at_once || reduceMotion() || !w || !w->open() || frame.w <= 0) { slides.set(on ? 1 : 0); redraw(); if (!at_once && !busy()) { arrange(); placeToolbars(); } return; }
        slides.go(on ? 1 : 0, on ? motion::comes(0.25) : motion::curve(0.55, 0.55, 0, 1, 0.2));
        if (ticket) return;
        ticket = frames([this](double ms) {
            const bool goes = slides.moves(ms);
            if (!goes) { slides.set(slides.goal()); ticket = 0; }
            // Blood may answer the last one with the end of it.
            placeToolbars();
            arrange();
            return goes;
        });
    }
protected:
    void settle() override { redraw(); }
};

void Column::args(Reader r) { index = r.u32(); if (Split *s = split()) s->changed(); }
Split *Column::split() const { return dynamic_cast<Split *>(parent); }
bool Column::hits(Point p) {
    // Over the others, nothing of them is met through it.
    const Split *s = split();
    return Node::hits(p) || (s && index == 0 && s->narrow && Rect{0, 0, frame.w, frame.h}.contains(p));
}
void Column::draw(Draw &d) {
    const Split *s = split();
    if (!s || index != 0 || !s->narrow) return;
    const Palette &p = palette();
    const Rect all{0, 0, drawn.w, drawn.h};
    fill(d, all, 0, p.flyout);
    const float x = s->rtl() ? 0.5f : drawn.w - 0.5f;
    segment(d, {x, 0}, {x, drawn.h}, p.plain ? p.flyoutEdge : p.rule);
}
void Split::draw(Draw &d) {
    // A background of the app's own is all there is then.
    if (!clear(paint.bg)) return;
    const Palette &p = palette();
    if (!punch(d, *this)) fill(d, {0, 0, drawn.w, drawn.h}, 0, p.page);
    const float in = narrow ? 0 : share(), at = side() * in, top = covered(*this);
    // The layer, with a corner where the backdrop goes around it.
    const float round = p.plain ? 0 : std::min(at, 8.f);
    const float across = drawn.w - at + round + 1;
    const Rect card{rtl() ? -round - 1 : at, top, across, drawn.h - top + round + 1};
    d.dc->PushAxisAlignedClip(D2D1::RectF(0, top, drawn.w, drawn.h), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    fill(d, card, round, p.plain ? p.page : p.dark ? 0x4C3A3A3A : 0x80FFFFFF);
    if (at > 0 || top > 0) stroke(d, card, round, p.plain ? p.edge : p.cardEdge);
    d.dc->PopAxisAlignedClip();
    if (three) {
        const float x = at + list();
        fill(d, turned({x - 0.5f, top, 1, drawn.h - top}), 0, p.rule);
    }
}

// ---- The edges

float Edge::along(const Press &p) const {
    // It moves with the hand, so its own points do not count.
    const float x = frame.x + p.at.x;
    return of.rtl() ? -x : x;
}
bool Edge::down(const Press &p) {
    if (p.clicks == 2) {
        later([this] { of.widen(side, of.wayOf(side).wants); of.keep(); });
        return true;
    }
    pulls = true;
    from = along(p);
    was = of.wideOf(side);
    return true;
}
void Edge::moved(const Press &p) {
    if (!pulls) return;
    const Ref still(this);
    of.widen(side, was + along(p) - from);
    if (still) redraw();
}
void Edge::up(const Press &p, bool cancelled) {
    if (!std::exchange(pulls, false)) return;
    const float to = was + along(p) - from;
    if (cancelled) { of.widen(side, was); return; }
    // Pushed far enough together, it is to go.
    if (side && to < of.sideWay.least / 2) {
        of.sideWide = was;
        of.fold(false, false);
        of.tell();
        return;
    }
    if (to != was) of.keep();
}
void Edge::draw(Draw &d) {
    if (over < 0 && held < 0 && !pulls) return;
    const Palette &p = palette();
    fill(d, {(drawn.w - 2) / 2, 0, 2, drawn.h}, 1, pulls ? p.accent : p.plain ? p.edge : p.rail);
}
void Edge::axAbout(uint32_t, access::About &a) {
    const Breadth &b = of.wayOf(side);
    a.role = access::R_SEPARATOR;
    a.min = b.least; a.max = b.most; a.now = of.wideOf(side); a.step = 16;
    a.sets = a.steps = true;
}
bool Edge::axSet(uint32_t, double to) { const Ref still(&of); of.widen(side, float(to)); if (still) of.keep(); return true; }
bool Edge::axStep(uint32_t, int by) { return axSet(0, of.wideOf(side) + 16 * float(by)); }

// ---- For the toolbars

Split *splitNear(const Node &n) {
    Window *w = n.window();
    if (!w) return nullptr;
    const auto all = ownersIn<Split>(*w);
    for (const Node *up = &n; up; up = up->outward()) for (Split *s : all) if (isIn(s, up)) return s;
    return nullptr;
}
void toggleSidebar(Split &s) { s.toggle(); }
bool sidebarShows(const Split &s) { return s.visible(); }
std::optional<float> sidebarEdge(const Split &s) {
    const float in = s.share();
    if (s.narrow || in <= 0) return std::nullopt;
    const float at = s.side() * in;
    const Matrix m = s.toWindow();
    return (s.rtl() ? s.frame.w - at : at) * m._11 + m._31;
}

VEIN_LOAD {
    onNative("navsplit", [] { return new Split; });
    onNative("navcolumn", [] { return new Column; });
    // A sidebar over the others goes when the user goes on beside it, or with Escape.
    hooks().pointer = [](Window &w, uint32_t phase, Point, Node *under) {
        if (phase != P_DOWN) return;
        for (Split *s : ownersIn<Split>(w)) {
            if (!s->peeks) continue;
            bool in = false;
            for (Node *n = under; n && n != s; n = n->outward()) if (auto *c = dynamic_cast<Column *>(n); c && c->index == 0 && c->parent == s) in = true;
            // The button that toggles it sees to that itself, and is told of the press after this.
            if (!in && (!w.toolbar() || !isIn(under, w.toolbar()))) post([r = Ref(s)] { if (Node *n = r.get()) static_cast<Split *>(n)->peek(false); });
        }
    };
    hooks().key = [](Window &w, const Key &k) {
        if (!k.down || k.mods || k.vk != VK_ESCAPE || menu::isOpen() || menu::barShows() || controls::flyout::isOpen()) return false;
        if (Node *stage = hooks().stage ? hooks().stage(w) : nullptr; stage) return false;
        for (over::Floating *f : over::all()) if (f->box && f->dismiss && f->home() == hostOf(&w)) return false;
        for (Split *s : ownersIn<Split>(w)) if (s->peeks) { s->peek(false); return true; }
        return false;
    };
}
}
