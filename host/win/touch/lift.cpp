// Dragging the items of a list to another place (facet 210): the row that is lifted follows the pointer over the others,
// which make room for it. Blood hears where it was let go, and says where all of them are then.
#include "touch.h"
#include "../motion/motion.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace vein::touch {

struct Drags : Extra { bool side = false, on = false; };

/// What is behind the lifted row, so that it can be read over the others: its own ground is often the list's.
struct Ground final : Decor {
    D2D1_COLOR_F color{};
    void under(Draw &d, Node &row) override { if (auto g = row.outline()) d.dc->FillGeometry(g.Get(), brush(color)); }
};

static struct {
    Ref row, scroll;
    Window *window = nullptr;
    Point start, last;         // in the content, and in the window
    bool side = false, finger = false, shadow = false, moved = false;
    std::map<uint64_t, motion::Number> by; // how far the others are off their places
    Ticket ticket = 0;         // they are on the way, or the list scrolls on
    double when = 0;
} held;

Node *lifts(Node *n) {
    for (; n && n->parent; n = n->parent) {
        Node *s = n->parent->parent;
        if (!isScroll(s) || s->inside() != n->parent) continue;
        const Drags *d = s->get<Drags>();
        return d && d->on && n->slot && !isSticky(*n) ? n : nullptr;
    }
    return nullptr;
}

static float along(Point p) { return held.side ? p.x : p.y; }
static float middle(const Node &n) { return held.side ? n.frame.x + n.frame.w / 2 : n.frame.y + n.frame.h / 2; }
static float length(const Node &n) { return held.side ? n.frame.w : n.frame.h; }
static Node *contentNow() { Node *s = held.scroll.get(); return s ? s->inside() : nullptr; }

/// The others, where they are at a moment. True while one is on the way.
static bool drawOthers(double ms) {
    Node *content = contentNow();
    bool moves = false;
    if (content) for (Node *n : content->children) {
        auto i = held.by.find(n->id);
        if (i == held.by.end()) continue;
        const float by = float(i->second.at(ms));
        Rect to = n->frame;
        (held.side ? to.x : to.y) += by;
        moves = moves || i->second.moves(ms);
        if (to.x != n->drawn.x || to.y != n->drawn.y) { n->drawn = to; n->redraw(); }
    }
    return moves;
}
static bool tick(double ms);
static void follow() {
    Node *row = held.row.get(), *content = contentNow();
    if (!row || !content) return;
    const float by = along(content->local(held.last)) - along(held.start), size = length(*row), from = middle(*row), to = from + by;
    row->pinned = held.side ? Point{by, 0} : Point{0, by};
    row->redraw();
    const double t = now();
    for (Node *n : content->children) {
        if (n == row || !n->slot || isSticky(*n)) continue;
        const float mid = middle(*n), aside = by > 0 && mid > from && mid < to ? -size : by < 0 && mid < from && mid > to ? size : 0;
        auto i = held.by.find(n->id);
        if (i == held.by.end()) { if (!aside) continue; i = held.by.emplace(n->id, motion::Number(0)).first; }
        if (i->second.goal() == aside) continue;
        if (reduceMotion()) i->second.set(aside); else i->second.go(aside, motion::comes(0.2), t);
    }
    drawOthers(t);
    if (!held.ticket) { held.when = t; held.ticket = frames(tick); }
}
/// How far the list goes on by itself in a second: the pointer is near one of its edges.
static float pace() {
    Node *s = held.scroll.get();
    if (!s || !held.moved) return 0;
    const float at = along(s->local(held.last)), all = held.side ? s->frame.w : s->frame.h, zone = std::min(held.finger ? 40.f : 30.f, all / 4), fast = held.finger ? 360.f : 480.f;
    return at < zone ? -fast : at > all - zone ? fast : 0;
}
static bool tick(double ms) {
    Node *s = held.scroll.get();
    if (!s || !held.row.get()) { held.ticket = 0; liftEnd(false); return false; }
    const float by = pace() * float(std::min(ms - held.when, 50.0) / 1000);
    held.when = ms;
    bool scrolls = false;
    if (by != 0) {
        const Point at = scrolled(s).at;
        scrollTo(s, held.side ? Point{at.x + by, at.y} : Point{at.x, at.y + by}, false);
        if (!held.row.get() || !(s = held.scroll.get())) return true;
        const Point is = scrolled(s).at;
        scrolls = is.x != at.x || is.y != at.y;
        if (scrolls) follow();
    }
    const bool moves = drawOthers(ms);
    if (!moves && !scrolls) held.ticket = 0;
    return moves || scrolls;
}

bool lift(Node *row, Point p, bool finger) {
    Node *s = scrollAround(row);
    const Drags *d = s ? s->get<Drags>() : nullptr;
    if (!d || held.row.get()) return false;
    swipeClose(false);
    held = {};
    held.row = Ref(row);
    held.scroll = Ref(s);
    held.window = row->window();
    held.side = d->side;
    held.finger = finger;
    held.last = p;
    held.start = s->inside()->local(p);
    if (!(row->paint.flags & F_SHADOW)) { row->paint.flags |= F_SHADOW; held.shadow = true; }
    if (clear(row->paint.bg)) {
        auto &g = row->ensure<Ground>();
        VeinColor bg{5, 5}; // the window's
        for (Node *n = row->parent; n; n = n->parent) if (!clear(n->paint.bg)) { bg = n->paint.bg; break; }
        g.color = color(bg);
        g.color.a = 1;
        row->decorate(&g);
    }
    // Over the others from now on, which is what sticks.
    row->pinned = held.side ? Point{0.01f, 0} : Point{0, 0.01f};
    row->redraw();
    return true;
}
void liftEnd(bool drop) {
    if (!held.row.id) return;
    Node *row = held.row.get(), *content = contentNow();
    const Ticket ticket = held.ticket;
    const auto by = std::move(held.by);
    const bool shadow = held.shadow;
    held = {};
    stopFrames(ticket);
    if (content) for (Node *n : content->children) if (by.count(n->id)) { n->drawn = n->frame; n->redraw(); }
    if (!row) return;
    const float x = row->frame.x + row->pinned.x + row->frame.w / 2, y = row->frame.y + row->pinned.y + row->frame.h / 2;
    row->pinned = {};
    row->drop<Ground>();
    if (shadow) row->paint.flags &= ~uint32_t(F_SHADOW);
    row->redraw();
    if (!drop || !content) return;
    Bytes b;
    b.f32(rightToLeft(content->parent) ? content->frame.w - x : x); b.f32(y);
    emit(row->slot, 3102, 0, b);
}

// ---- The mouse drags them at once, a finger after a moment: finger.cpp

static struct { Ref row; Point from; } pressed;
/// Something in the row drags by itself from there: a slider, words that are selected, a file.
static bool own(Node *n, Node *row, Point p) {
    for (; n; n = n->parent) {
        const Point at = n->local(p);
        if (dragWays(*n, at) || n->types() || n->carries || n->cursor(at) == 2) return true;
        if (n == row) break;
    }
    return false;
}
static void hear(Window &w, uint32_t phase, Point p, Node *under) {
    if (phase == P_DOWN) {
        pressed = {};
        if (touching()) return;
        Node *row = lifts(under);
        if (row && !own(under, row, p)) pressed = {Ref(row), p};
        return;
    }
    if (held.row.id) {
        if (held.window != &w) return;
        if (phase == P_MOVE) { held.last = p; held.moved = true; follow(); }
        else liftEnd(phase == P_UP);
        return;
    }
    if (phase != P_MOVE) { pressed = {}; return; }
    Node *row = pressed.row.get();
    if (!row || std::hypot(p.x - pressed.from.x, p.y - pressed.from.y) <= 4) return;
    const Point from = pressed.from;
    pressed = {};
    if (!lift(row, from, false)) return;
    pressTaken();
    if (!held.row.get()) return;
    held.last = p;
    held.moved = true;
    follow();
}

VEIN_LOAD {
    onFacet(210, [](uint32_t, Node *n, Reader r) {
        if (!isScroll(n)) return;
        auto &d = n->ensure<Drags>();
        const uint32_t flags = r.u32();
        d.side = flags & 1;
        d.on = n->inside()->rowsMove = flags & 2;
    });
    hooks().pointer = hear;
}
}
