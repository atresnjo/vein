// Scroll views: content larger than what shows of it, moved by the wheel, a touchpad, the bars, the keyboard and Blood.
#include "core.h"

namespace vein {

enum { PAGING = 1, ONE_STOP = 2, BARE = 8, LOCKED = SCROLL_LOCKED };

class ScrollNode;
struct Bars final : Decor {
    ScrollNode *of = nullptr;
    void over(Draw &d, Node &) override;
    bool tops(Node &, Rect part) override;
};
class ScrollNode final : public Node {
public:
    Node &content = *new Node; // goes with this one, as all that is inside
    Size asked;               // the content's size as Blood says it
    Point at;                 // what shows first, from the top left
    // How it scrolls, facet 12
    uint32_t flags = 0, align = 0;
    float snap = 0, inset[4] = {}, slows = 0;
    uint32_t dismiss = 0;
    float room = 0;           // over the content, beside the inset
    Zoomed zoom;
    bool zooms = false;
    std::function<void()> lost; // it is held by hand, and may be past its ends
    // On the way somewhere
    Ticket moving = 0;
    Point from, to;
    double began = 0;
    int edge = 0;             // 1 to the end, -1 to the start: a content that grows on the way moves the goal
    Point rested;             // where the last gesture began
    bool resting = true;
    Timer rest = 0;
    // The bars
    double seen = -1e9;
    bool over = false;
    int dragged = 0;          // 1 the one below, 2 the one at the side
    float grabbed = 0;
    Timer hide = 0;

    ScrollNode() {
        content.parent = this;
        auto &b = ensure<Bars>();
        b.of = this;
        decorate(&b);
    }
    Node *inside() override { return &content; }
    bool rtl() const { return rightToLeft(this); }
    Size view() const { return {frame.w, frame.h}; }
    /// The content as it is, at its scale: when it zooms, it does not grow to fill the view.
    Size own() const { return {(zoom.centers && zoom.wide > 0 ? zoom.wide : asked.w) * zoom.scale, asked.h * zoom.scale}; }
    Size whole() const {
        if (zooms) { Size o = own(); return {std::max(o.w, frame.w), std::max(o.h, frame.h)}; }
        return {asked.w > frame.w + 0.5f ? asked.w : frame.w, std::max(asked.h, frame.h)};
    }
    Point least() const { return {-inset[0], -inset[1] - room}; }
    Point most() const { Size w = whole(); return {std::max(w.w - frame.w + inset[2], -inset[0]), std::max(w.h - frame.h + inset[3], -inset[1])}; }
    Point held(Point p) const { Point a = least(), b = most(); return {std::clamp(p.x, a.x, b.x), std::clamp(p.y, a.y, b.y)}; }
    /// x as Blood counts it: from the side it starts from.
    float along(float x) const { return rtl() ? whole().w - frame.w - x : x; }

    /// Where the content starts in `whole`, while it zooms.
    Point lead() const {
        if (!zooms) return {};
        const Size w = whole(), o = own();
        Point p{w.w - o.w, w.h - o.h};
        p = zoom.centers ? Point{p.x / 2, p.y / 2} : Point{rtl() ? p.x : 0, 0};
        // Run from the right, what Blood counts beyond the content's own width is to the left of it.
        if (zoom.centers && zoom.wide > 0 && rtl()) p.x -= (asked.w - zoom.wide) * zoom.scale;
        return p;
    }
    void lay() {
        const Size w = zooms ? asked : whole();
        const Point l = lead();
        content.posed = zooms;
        content.pose = {};
        if (zooms) { content.pose.sx = content.pose.sy = zoom.scale; content.pose.ox = content.pose.oy = 0; }
        content.frame = content.drawn = {l.x - at.x, l.y - at.y, w.w, w.h};
        redraw();
        if (hooks().scrolled) hooks().scrolled(*this);
    }
    /// Moves there at once and says so.
    void go(Point p) { place(held(p)); }
    void place(Point p) {
        if (p.x == at.x && p.y == at.y) return;
        at = p;
        lay();
        show();
        if (!busy()) pinStickies(*this);
        tell();
        repick();
    }
    void tell() {
        if (!slot) return;
        Bytes b;
        b.f32(along(at.x)); b.f32(frame.w);
        if (zooms) b.f32(zoom.scale);
        event(EV_SCROLL, slot, at.y, frame.h, b);
    }
    void show() {
        seen = now();
        if (flags & BARE || hide) return;
        fadeLater();
    }
    bool showing() const { return over || dragged || now() - seen < 850; }
    void fadeLater() {
        // They go a moment after the last move, unless the pointer is on them.
        hide = after(900, [r = Ref(this)] {
            auto *s = static_cast<ScrollNode *>(r.get());
            if (!s) return;
            s->hide = 0;
            if (s->showing()) s->fadeLater(); else s->redraw();
        });
    }
    void stop() { if (moving) { stopFrames(moving); moving = 0; } edge = 0; if (lost) std::exchange(lost, nullptr)(); }
    void glideTo(Point p, int toEdge = 0) {
        p = held(p);
        if (lost) stop();
        if (reduceMotion()) { stop(); go(p); return; }
        if (moving && to.x == p.x && to.y == p.y) return;
        from = at; to = p; began = now(); edge = toEdge;
        if (p.x == at.x && p.y == at.y) { stop(); return; }
        if (moving) return;
        moving = frames([r = Ref(this)](double ms) {
            auto *s = static_cast<ScrollNode *>(r.get());
            return s && s->tick(ms);
        });
    }
    bool tick(double ms) {
        if (edge > 0) { const Point e = most(); if (whole().w > frame.w + 0.5f && whole().h <= frame.h + 0.5f) to.x = e.x; else to.y = e.y; }
        const float t = std::clamp(float((ms - began) / 200), 0.f, 1.f), k = 1 - std::pow(1 - t, 3.f);
        const Ticket mine = moving;
        go({from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k});
        if (t < 1 || moving != mine) return moving == mine;
        moving = 0; edge = 0;
        return false;
    }
    /// Everything moved by `d` below what shows: rows before it were measured anew.
    void shift(Point d) {
        from.x += d.x; from.y += d.y; to.x += d.x; to.y += d.y;
        at = {at.x + d.x, at.y + d.y};
        lay();
    }

    // ---- Stops

    float step(bool across) const { return zooms ? 0 : flags & PAGING && snap <= 0 ? (across ? frame.w : frame.h) : snap; }
    float stopNear(float p, float start, bool across) const {
        const float s = step(across), all = across ? frame.w : frame.h, lead = align == 1 ? (all - s) / 2 : align == 2 ? all - s : 0;
        if (s <= 0) return p;
        float n = std::round((p + lead) / s);
        if (flags & ONE_STOP) { const float was = std::round((start + lead) / s); n = std::clamp(n, was - 1, was + 1); }
        return n * s - lead;
    }
    Point restFor(Point p, Point start) const {
        auto [x, y] = ways();
        return held({x ? stopNear(p.x, start.x, true) : p.x, y ? stopNear(p.y, start.y, false) : p.y});
    }
    void settle() {
        resting = true;
        if (lost || (step(false) <= 0 && step(true) <= 0)) return;
        glideTo(restFor(at, rested));
    }
    std::pair<bool, bool> ways() const { Point a = least(), b = most(); return {b.x > a.x + 0.5f, b.y > a.y + 0.5f}; }

    // ---- Operations

    void setFrame(Rect r, bool animate) override {
        const float right = whole().w - frame.w - at.x;
        const bool first = frame.w == 0;
        Node::setFrame(r, animate);
        if (rtl()) at.x = first ? whole().w - frame.w : whole().w - frame.w - right;
        clampNow();
    }
    void setContent(Size s) override {
        const float right = whole().w - frame.w - at.x;
        asked = s;
        if (rtl()) at.x = whole().w - frame.w - right;
        clampNow();
    }
    void clampNow() {
        Point p = lost ? at : held(at);
        const bool moved = p.x != at.x || p.y != at.y;
        at = p;
        lay();
        if (moved) tell();
    }
    void gone() override { lost = nullptr; stop(); cancel(hide); cancel(rest); hide = rest = 0; }

    // ---- The bars

    struct Bar { Rect track, thumb; };
    std::optional<Bar> bar(int which) const {
        if (flags & BARE) return std::nullopt;
        auto [x, y] = ways();
        const bool below = which == 1;
        if (!(below ? x : y)) return std::nullopt;
        const float wide = 12, length = (below ? frame.w : frame.h) - (x && y ? wide : 0), all = below ? whole().w + inset[0] + inset[2] : whole().h + inset[1] + inset[3];
        if (length < 24) return std::nullopt;
        const float shown = below ? frame.w : frame.h, span = std::max(length * shown / all, 24.f), room = below ? most().x - least().x : most().y - least().y;
        const float a = (length - span) * std::clamp((below ? at.x - least().x : at.y - least().y) / room, 0.f, 1.f);
        const float side = rtl() ? 0 : frame.w - wide;
        return below ? Bar{{0, frame.h - wide, length, wide}, {a, frame.h - wide, span, wide}} : Bar{{side, 0, wide, length}, {side, a, wide, span}};
    }
    bool covers(Point p) override {
        if (dragged) return true;
        if (forFingers()) return false;
        // Only where they show: what is under a bar that is gone takes its presses.
        if (!showing()) return false;
        for (int i : {1, 2}) if (auto b = bar(i); b && b->track.contains(p)) return true;
        return false;
    }
    /// It is there to be scrolled wherever nothing in it takes the pointer.
    bool hits(Point p) override { return vein::inside(*this, p); }
    bool press(const Press &p) override {
        if (p.phase == P_DOWN) {
            if (p.button || p.hand == HAND_FINGER) return false;
            for (int i : {1, 2}) if (auto b = bar(i); b && b->track.contains(p.at)) {
                stop();
                const float here = i == 1 ? p.at.x : p.at.y, a = i == 1 ? b->thumb.x : b->thumb.y, span = i == 1 ? b->thumb.w : b->thumb.h;
                if (here >= a && here < a + span) { dragged = i; grabbed = here - a; redraw(); return true; }
                const float d = (here < a ? -0.875f : 0.875f) * (i == 1 ? frame.w : frame.h);
                glideTo(i == 1 ? Point{at.x + d, at.y} : Point{at.x, at.y + d});
                return true;
            }
            return false;
        }
        if (p.phase == P_LEAVE) { if (over) { over = false; redraw(); } return false; }
        if (p.phase == P_HOVER) {
            bool on = false;
            for (int i : {1, 2}) if (auto b = bar(i)) on = on || b->track.contains(p.at);
            if (on != over) { over = on; show(); redraw(); }
            return on;
        }
        if (p.phase == P_MOVE && dragged) {
            if (auto b = bar(dragged)) {
                const bool below = dragged == 1;
                const float room = below ? b->track.w - b->thumb.w : b->track.h - b->thumb.h, a = (below ? p.at.x : p.at.y) - grabbed;
                const float share = room > 0 ? std::clamp(a / room, 0.f, 1.f) : 0;
                go(below ? Point{least().x + share * (most().x - least().x), at.y} : Point{at.x, least().y + share * (most().y - least().y)});
            }
            return true;
        }
        if (p.phase & (P_UP | P_CANCEL) && dragged) { dragged = 0; show(); redraw(); return true; }
        return false;
    }
    uint32_t drags(Point p) override { return covers(p) ? 3 : 0; }
    void drawBars(Draw &d) {
        if (d.paper || !showing()) return;
        for (int i : {1, 2}) if (auto b = bar(i)) {
            const bool big = over || dragged;
            const float thick = big ? 6 : 2;
            Rect r = b->thumb;
            if (i == 1) r = {r.x + 2, r.y + r.h - thick - 3, r.w - 4, thick};
            else r = {rtl() ? r.x + 3 : r.x + r.w - thick - 3, r.y + 2, thick, r.h - 4};
            d.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), thick / 2, thick / 2), brush(dark() ? D2D1::ColorF(0xFFFFFF, 0.54f) : D2D1::ColorF(0, 0.45f)));
        }
    }
    static void pinStickies(ScrollNode &s);
};
void Bars::over(Draw &d, Node &) { of->drawBars(d); }
bool Bars::tops(Node &, Rect part) {
    if (of->showing()) for (int i : {1, 2}) if (auto b = of->bar(i)) if (Rect in = overlap(b->thumb, part); in.w > 0 && in.h > 0) return true;
    return false;
}

bool isScroll(const Node *n) { return n && n->kind == K_SCROLL; }
static ScrollNode *scrollOf(Node *n) { return isScroll(n) ? static_cast<ScrollNode *>(n) : nullptr; }
Node *scrollAround(Node *n) { for (; n; n = n->parent) if (isScroll(n)) return n; return nullptr; }
Scrolled scrolled(Node *n) { auto *s = scrollOf(n); return s ? Scrolled{s->at, s->whole(), s->view(), {s->inset[0], s->inset[1] + s->room, s->inset[2], s->inset[3]}, s->zoom.scale} : Scrolled{}; }
Scrolls scrolls(Node *n) { auto *s = scrollOf(n); return s ? Scrolls{s->flags, s->dismiss, s->slows, s->step(false) > 0 || s->step(true) > 0} : Scrolls{}; }
void scrollHold(Node *n, std::function<void()> lost) {
    auto *s = scrollOf(n);
    if (!s) return;
    s->stop();
    cancel(s->rest);
    s->rest = 0; s->resting = true;
    s->lost = std::move(lost);
}
void scrollPlace(Node *n, Point p) { if (auto *s = scrollOf(n); s && s->lost) s->place(p); }
void scrollFree(Node *n) {
    auto *s = scrollOf(n);
    if (!s || !s->lost) return;
    s->lost = nullptr;
    s->clampNow();
}
Point scrollRest(Node *n, Point to, Point from) { auto *s = scrollOf(n); return s ? s->restFor(to, from) : to; }
void scrollRoom(Node *n, float top) { if (auto *s = scrollOf(n)) { s->room = top; s->redraw(); } }
void scrollZoom(Node *n, const Zoomed *z, Point of, Point in) {
    auto *s = scrollOf(n);
    if (!s) return;
    const Point was = s->at;
    const float scale = s->zoom.scale;
    s->zooms = z != nullptr;
    s->zoom = z ? *z : Zoomed{};
    const Point l = s->lead(), to{of.x * s->zoom.scale + l.x - in.x, of.y * s->zoom.scale + l.y - in.y};
    s->at = s->lost ? to : s->held(to);
    s->lay();
    if (s->at.x == was.x && s->at.y == was.y && s->zoom.scale == scale) return;
    s->show();
    s->tell();
    repick();
}
std::pair<bool, bool> scrollWays(Node *n) { auto *s = scrollOf(n); return s && !(s->flags & LOCKED) ? s->ways() : std::pair{false, false}; }
std::vector<Node *> inReadingOrder(Node *n) {
    std::vector<Node *> all = n->inside()->children;
    ScrollNode *s = scrollOf(n);
    if (!s || all.size() < 2) return all;
    const auto [x, y] = s->ways();
    const bool sideways = x && !y, rtl = rightToLeft(n);
    // To half a point, so that a row of a grid is not taken apart by its rounding.
    const auto place = [&](const Node *c) {
        const long along = std::lround((rtl ? -c->frame.x - c->frame.w : c->frame.x) * 2), down = std::lround(c->frame.y * 2);
        return sideways ? std::pair{along, down} : std::pair{down, along};
    };
    std::stable_sort(all.begin(), all.end(), [&](const Node *a, const Node *b) { return place(a) < place(b); });
    return all;
}

Point scrolledAlong(Node *n) { auto *s = scrollOf(n); return s ? Point{s->along(s->at.x), s->at.y} : Point{}; }
/// Blood counts x from the side it starts from.
static Point placed(const ScrollNode &s, Point p) { return {s.along(p.x), p.y}; }
void scrollTo(Node *n, Point p, bool animated) {
    auto *s = scrollOf(n);
    if (!s) return;
    if (animated) s->glideTo(p); else { s->stop(); s->go(p); }
}
void reveal(Node *n, float y) {
    auto *s = scrollOf(n);
    if (!s) return;
    float to = s->moving ? s->to.y : s->at.y;
    if (y - 40 < to) to = y - 40; else if (y + 40 > to + s->frame.h) to = y + 40 - s->frame.h; else return;
    s->glideTo({s->at.x, to});
}
bool scrollBy(Node *n, Point by) {
    for (n = scrollAround(n); n; n = scrollAround(n->parent)) {
        auto *s = scrollOf(n);
        if (s->flags & LOCKED) continue;
        const Point to = s->held({s->at.x + by.x, s->at.y + by.y});
        if (to.x == s->at.x && to.y == s->at.y) continue;
        s->stop();
        s->go(to);
        return true;
    }
    return false;
}
void scrollIntoView(Node *n) { showPart(n, {0, 0, n->frame.w, n->frame.h}); }
void showPart(Node *n, Rect r) {
    // The part, step by step, in the content of each scroll view around it.
    for (Node *p = n; p->parent; p = p->parent) {
        auto *s = scrollOf(p->parent);
        const float k = s && p == &s->content ? s->zoom.scale : 1;
        r = {r.x * k + p->frame.x, r.y * k + p->frame.y, r.w * k, r.h * k};
        if (!s || p != &s->content) continue;
        // Here `r` is where it shows in the scroll view.
        const float room = 8;
        Point to = s->at;
        if (r.w < s->frame.w) { if (r.x < room) to.x += r.x - room; else if (r.x + r.w > s->frame.w - room) to.x += r.x + r.w - s->frame.w + room; }
        if (r.h < s->frame.h) { if (r.y < room) to.y += r.y - room; else if (r.y + r.h > s->frame.h - room) to.y += r.y + r.h - s->frame.h + room; }
        to = s->held(to);
        r.x -= to.x - s->at.x; r.y -= to.y - s->at.y;
        s->glideTo(to);
    }
}
bool wheel(Node *from, Point d, bool precise) {
    const bool across = std::abs(d.x) > std::abs(d.y);
    for (Node *n = from; n; n = n->parent) {
        auto *s = scrollOf(n);
        if (!s) continue;
        auto [x, y] = scrollWays(s);
        if (!(across ? x : y)) continue;
        if (!precise && s->edge) s->edge = 0;
        if (s->resting) { s->resting = false; s->rested = s->at; }
        Point base = s->moving && !precise ? s->to : s->at;
        Point to{x ? base.x - d.x : base.x, y ? base.y - d.y : base.y};
        if (precise) { s->stop(); s->go(to); } else s->glideTo(to);
        cancel(s->rest);
        s->rest = after(precise ? 120 : 220, [r = Ref(s)] { if (auto *s = scrollOf(r.get())) { s->rest = 0; s->settle(); } });
        return true;
    }
    return false;
}
void scrollLetGo(Node *n) { if (auto *s = scrollOf(n)) s->settle(); }

bool scrollKey(Win &w, UINT vk, uint32_t mods) {
    const bool shift = mods & M_SHIFT, ctrl = mods & M_CTRL;
    if (mods & (M_ALT | M_WIN)) return false;
    int way = 0;
    enum { LINE, PAGE, EDGE } much = LINE;
    bool across = false;
    switch (vk) {
        case VK_UP: way = -1; break;
        case VK_DOWN: way = 1; break;
        case VK_LEFT: way = -1; across = true; break;
        case VK_RIGHT: way = 1; across = true; break;
        case VK_PRIOR: way = -1; much = PAGE; break;
        case VK_NEXT: way = 1; much = PAGE; break;
        case VK_SPACE: way = shift ? -1 : 1; much = PAGE; break;
        case VK_HOME: way = -1; much = EDGE; break;
        case VK_END: way = 1; much = EDGE; break;
        default: return false;
    }
    if (shift && vk != VK_SPACE) return false;
    if (ctrl && much != EDGE) return false;
    // Around what has the focus; else the first one in the window that can.
    Node *start = w.focusedNode.get();
    ScrollNode *s = nullptr;
    for (Node *n = scrollAround(start); n && !s; n = scrollAround(n->parent)) {
        auto [x, y] = scrollWays(n);
        // A list that runs sideways goes through its pages and to its ends with the same keys.
        if (across ? x : much == LINE ? y : x || y) s = scrollOf(n);
    }
    if (!s && !start) {
        // Nothing under a modal overlay scrolls.
        Node *stage = hooks().stage ? hooks().stage(w) : nullptr;
        std::vector<Node *> all{stage ? stage : w.content};
        for (size_t i = 0; i < all.size() && !s; i++) {
            Node *n = all[i];
            if (n->hidden) continue;
            if (isScroll(n)) { auto [x, y] = scrollWays(n); if (across ? x : much == LINE ? y : x || y) { s = scrollOf(n); break; } }
            Node *in = n->inside();
            all.insert(all.end(), in->children.begin(), in->children.end());
        }
    }
    if (!s) return false;
    auto [x, y] = scrollWays(s);
    if (!across && !y) across = x;
    Point to = s->moving ? s->to : s->at;
    const float d = much == LINE ? 40.f : 0.875f * (across ? s->frame.w : s->frame.h);
    float &a = across ? to.x : to.y;
    if (much == EDGE) {
        const bool end = across && s->rtl() ? way < 0 : way > 0;
        a = way > 0 ? (across ? s->most().x : s->most().y) : (across ? s->least().x : s->least().y);
        emit(s->slot, 3105, end);
        s->glideTo(to, way);
    } else { a += float(way) * d; s->glideTo(to); }
    return true;
}

// ---- Headers that stay while their items go by

struct Sticky : Extra { bool side = false; };
static std::vector<Ref> stickies;
bool isSticky(const Node &n) { return n.get<Sticky>() != nullptr; }
void ScrollNode::pinStickies(ScrollNode &s) {
    std::vector<Node *> all;
    for (Ref r : stickies) if (Node *n = r.get(); n && n->parent == &s.content) all.push_back(n);
    if (all.empty()) return;
    const bool flip = s.rtl();
    auto starts = [&](Node *n) { bool side = n->get<Sticky>()->side; return side ? (flip ? s.content.frame.w - n->frame.x - n->frame.w : n->frame.x) : n->frame.y; };
    std::sort(all.begin(), all.end(), [&](Node *a, Node *b) { return starts(a) < starts(b); });
    for (size_t i = 0; i < all.size(); i++) {
        Node *n = all[i];
        const bool side = n->get<Sticky>()->side;
        const float own = starts(n), size = side ? n->frame.w : n->frame.h, next = i + 1 < all.size() ? starts(all[i + 1]) : 1e30f;
        const float top = (side ? s.along(s.at.x) : s.at.y) / s.zoom.scale;
        const float by = std::max(own, std::min(top, next - size)) - own;
        const Point to = side ? Point{flip ? -by : by, 0} : Point{0, by};
        if (to.x != n->pinned.x || to.y != n->pinned.y) { n->pinned = to; n->redraw(); }
    }
}
void scrollCommitted() {
    std::vector<ScrollNode *> all;
    for (size_t i = 0; i < stickies.size();) {
        Node *n = stickies[i].get();
        if (!n) { stickies.erase(stickies.begin() + i); continue; }
        if (auto *s = scrollOf(n->parent ? n->parent->parent : nullptr); s && std::find(all.begin(), all.end(), s) == all.end()) all.push_back(s);
        i++;
    }
    for (ScrollNode *s : all) ScrollNode::pinStickies(*s);
}

VEIN_LOAD {
    onKind(K_SCROLL, [](uint32_t, uint32_t) -> Node * { return new ScrollNode; });
    onFacet(12, [](uint32_t, Node *n, Reader r) {
        auto *s = scrollOf(n);
        if (!s) return;
        s->flags = r.u32();
        s->snap = r.f32();
        s->align = r.u32();
        for (float &i : s->inset) i = r.f32();
        s->dismiss = r.u32();
        s->slows = r.f32();
        s->clampNow();
        hooks().scrolls(*n);
    });
    onFacet(211, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) {
            for (size_t i = 0; i < stickies.size(); i++) if (stickies[i].id == n->id) { stickies.erase(stickies.begin() + i); break; }
            n->drop<Sticky>();
            n->pinned = {};
            n->redraw();
            return;
        }
        if (!n->get<Sticky>()) stickies.push_back(Ref(n));
        n->ensure<Sticky>().side = r.flag();
    });
    onCall("scroll", [](uint32_t, Reader r) {
        const uint32_t slot = r.u32(), what = r.u32();
        const float x = r.f32(), y = r.f32();
        const bool animated = r.flag();
        afterCommit([=, ref = Ref(at(slot))] {
            auto *s = scrollOf(ref.get());
            if (!s) return;
            const float way = s->rtl() ? -1 : 1;
            switch (what) {
                case 0: { // rows before what shows were measured anew, or a step
                    if (animated) { Point p = s->moving ? s->to : s->at; scrollTo(s, {p.x + way * x, p.y + y}, true); }
                    else if (s->moving || s->lost) { s->shift({way * x, y}); s->tell(); }
                    else s->go({s->at.x + way * x, s->at.y + y});
                    break;
                }
                case 1: scrollTo(s, placed(*s, {x, y}), animated); break;
                case 2: if (animated) s->glideTo({s->at.x, s->most().y}, 1); else scrollTo(s, {s->at.x, s->most().y}, false); break;
                case 3: scrollTo(s, {s->rtl() ? s->least().x : s->most().x, s->at.y}, animated); break;
                case 4: if (s->moving) s->glideTo(placed(*s, {x, y})); break;
            }
        });
    });
}
}
