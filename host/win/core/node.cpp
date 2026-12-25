// Nodes: where they are, their shape, what the pointer meets, and how a box looks while something goes on with it.
#include "core.h"
#pragma comment(lib, "d2d1.lib")

namespace vein {

static uint64_t lastId;
Node::Node() : id(++lastId) { paint.opacity = 1; }

// ---- Places

float glide(float t) {
    // Out fast, then slowly to rest: the cubic curve through 0.2, 0.9 and 0.25, 1.
    auto at = [](float u, float a, float b) { float v = 1 - u; return 3 * v * v * u * a + 3 * v * u * u * b + u * u * u; };
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    float low = 0, high = 1, u = t;
    for (int i = 0; i < 18; i++) { (at(u, 0.2f, 0.25f) < t ? low : high) = u; u = (low + high) / 2; }
    return at(u, 0.9f, 1);
}

/// Boxes on the way to a new frame.
struct Glides {
    struct One { Ref node; Rect start; double began; };
    std::vector<One> all;
    Ticket ticket = 0;
};
static Glides glides;
static bool step(double ms) {
    for (size_t i = 0; i < glides.all.size();) {
        auto &g = glides.all[i];
        Node *n = g.node.get();
        float t = std::clamp(float((ms - g.began) / 280), 0.f, 1.f), k = glide(t);
        if (n) {
            const Rect &a = g.start, &b = n->frame;
            n->drawn = {a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.w + (b.w - a.w) * k, a.h + (b.h - a.h) * k};
            n->redraw();
        }
        if (!n || t >= 1) glides.all.erase(glides.all.begin() + i); else i++;
    }
    if (glides.all.empty()) glides.ticket = 0;
    return !glides.all.empty();
}
void Node::setFrame(Rect r, bool animate) {
    bool same = r.x == frame.x && r.y == frame.y && r.w == frame.w && r.h == frame.h;
    if (same) return;
    const bool taken = hooks().moving && hooks().moving(*this, r, animate);
    frame = r;
    auto g = std::find_if(glides.all.begin(), glides.all.end(), [&](auto &one) { return one.node.id == id; });
    if (g != glides.all.end()) glides.all.erase(g);
    if (taken) {}
    else if (animate && !reduceMotion()) {
        glides.all.push_back({Ref(this), drawn, now()});
        if (!glides.ticket) glides.ticket = frames(step);
    } else drawn = r;
    redraw();
}

Matrix poseMatrix(const Pose &p, Size size) {
    const float turn = 3.14159265f / 180;
    const float ox = size.w * p.ox, oy = size.h * p.oy;
    // A tilt is seen straight on, without depth: narrower, and past a quarter turn from behind.
    const float cx = std::cos(p.rx * turn), cy = std::cos(p.ry * turn);
    auto m = D2D1::Matrix3x2F::Translation(-ox, -oy);
    if (p.kx != 0 || p.ky != 0) m = m * D2D1::Matrix3x2F(1, std::tan(std::clamp(p.ky, -89.f, 89.f) * turn), std::tan(std::clamp(p.kx, -89.f, 89.f) * turn), 1, 0, 0);
    m = m * D2D1::Matrix3x2F(p.sx * cy, p.sx * std::sin(p.ry * turn) * std::sin(p.rx * turn), 0, p.sy * cx, 0, 0);
    return m * D2D1::Matrix3x2F::Rotation(p.turn) * D2D1::Matrix3x2F::Translation(ox + p.x, oy + p.y);
}
static Matrix placed(const Node &n, const Rect &r, const std::optional<Matrix> &instead) {
    const Matrix moved = D2D1::Matrix3x2F::Translation(r.x + n.pinned.x, r.y + n.pinned.y);
    if (instead) return times(*instead, moved);
    if (!n.posed && n.pose.kx == 0 && n.pose.ky == 0) return moved;
    return times(poseMatrix(n.pose, {r.w, r.h}), moved);
}
Matrix placeOf(const Node &n) { return placed(n, n.frame, n.rests); }
Matrix drawnAt(const Node &n) { return placed(n, n.drawn, n.way); }
bool invert(Matrix &m) { return D2D1::Matrix3x2F::ReinterpretBaseType(&m)->Invert(); }
bool turnedAway(const Node &n, bool drawn) {
    if (!n.pose.back) return false;
    // A picture's back is its mirror, unless the scale mirrors it as well.
    if (const auto &m = drawn ? n.way : n.rests) return (m->_11 * m->_22 - m->_12 * m->_21) * n.pose.sx * n.pose.sy < 0;
    const float turn = 3.14159265f / 180;
    return std::cos(n.pose.rx * turn) * std::cos(n.pose.ry * turn) < 0;
}

Matrix Node::toWindow() const {
    Matrix m = D2D1::Matrix3x2F::Identity();
    for (const Node *n = this; n; n = n->parent) m = times(m, placeOf(*n));
    return m;
}
Point Node::local(Point p) const {
    Matrix m = toWindow();
    return invert(m) ? through(m, p) : Point{-1, -1};
}
Window *Node::window() const {
    const Node *n = this;
    while (n->parent) n = n->parent;
    return n->host;
}
bool rightToLeft(const Node *n) { return n && n->dir ? n->dir == 2 : runsRightToLeft(); }
Node *Node::outward() const { Node *n = from.get(); return n ? n : parent; }
Node *under(Window &w, Point p) { return hit(*w.root(), p); }
Rect seenOf(const Node &n) {
    auto box = [](const Node &n) {
        const Matrix m = n.toWindow();
        const Point c[4] = {through(m, {0, 0}), through(m, {n.frame.w, 0}), through(m, {0, n.frame.h}), through(m, {n.frame.w, n.frame.h})};
        const auto [l, r] = std::minmax({c[0].x, c[1].x, c[2].x, c[3].x});
        const auto [t, b] = std::minmax({c[0].y, c[1].y, c[2].y, c[3].y});
        return Rect{l, t, r - l, b - t};
    };
    Rect seen = box(n);
    for (const Node *p = &n; p; p = p->parent) {
        if (p->hidden || p->fade <= 0) return {};
        if (p == &n || !clips(*p)) continue;
        const Rect o = box(*p);
        const float l = std::max(seen.x, o.x), t = std::max(seen.y, o.y), r = std::min(seen.x + seen.w, o.x + o.w), b = std::min(seen.y + seen.h, o.y + o.h);
        // What only touches the edge is out of it.
        if (r < l + 0.5f || b < t + 0.5f) return {};
        seen = {l, t, r - l, b - t};
    }
    return seen;
}
bool isIn(const Node *n, const Node *around) {
    for (; n; n = n->outward()) if (n == around) return true;
    return false;
}

// ---- Shapes

bool Node::rounded() const { return corners[0] > 0 || corners[1] > 0 || corners[2] > 0 || corners[3] > 0; }
bool clips(const Node &n) { return isScroll(&n) || n.clip == 1 || (n.clip == -1 && n.rounded() && !(n.paint.flags & F_SHADOW)); }

/// A corner in three curves, as shares of its radius from the corner along both sides: a circle's, and Apple's
/// continuous one, which begins earlier.
static const float CIRCLE[10][2] = {{1, 0}, {0.82447f, 0}, {0.65201f, 0.04621f}, {0.5f, 0.13397f}, {0.34799f, 0.22174f}, {0.22174f, 0.34799f}, {0.13397f, 0.5f}, {0.04621f, 0.65201f}, {0, 0.82447f}, {0, 1}};
static const float SMOOTH[10][2] = {{1.528665f, 0}, {1.088493f, 0}, {0.868407f, 0}, {0.631494f, 0.074911f}, {0.372824f, 0.16906f}, {0.16906f, 0.372824f}, {0.074911f, 0.631494f}, {0, 0.868407f}, {0, 1.088493f}, {0, 1.528665f}};

Com<ID2D1Geometry> shape(Rect r, const float corners[4], bool smooth) {
    ID2D1Factory1 *f = gfx().d2dFactory;
    r.w = std::max(r.w, 0.f); r.h = std::max(r.h, 0.f);
    float c[4], fits = 1;
    for (int i = 0; i < 4; i++) c[i] = std::max(corners[i], 0.f);
    auto fit = [&](float side, float a, float b) { if (a + b > side && a + b > 0) fits = std::min(fits, side / (a + b)); };
    fit(r.w, c[0], c[1]); fit(r.h, c[1], c[2]); fit(r.w, c[2], c[3]); fit(r.h, c[3], c[0]);
    for (float &one : c) one *= fits;
    bool even = c[0] == c[1] && c[1] == c[2] && c[2] == c[3];
    if (even && c[0] == 0) {
        Com<ID2D1RectangleGeometry> g;
        f->CreateRectangleGeometry(r.d2d(), &g);
        return g;
    }
    // Where two corners meet there is no room to begin early.
    float room = std::min(r.w, r.h) / 2, largest = *std::max_element(c, c + 4);
    float share = smooth ? std::clamp((room / largest - 1) / 0.528665f, 0.f, 1.f) : 0;
    if (even && share == 0) {
        Com<ID2D1RoundedRectangleGeometry> g;
        f->CreateRoundedRectangleGeometry(D2D1::RoundedRect(r.d2d(), c[0], c[0]), &g);
        return g;
    }
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> s;
    if (FAILED(f->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return nullptr;
    // Clockwise from the top left's end: each corner, and the direction along the side before and after it.
    struct Turn { float x, y, ax, ay, bx, by; } turns[4] = {{r.x, r.y, 0, 1, 1, 0}, {r.x + r.w, r.y, -1, 0, 0, 1}, {r.x + r.w, r.y + r.h, 0, -1, -1, 0}, {r.x, r.y + r.h, 1, 0, 0, -1}};
    for (int i = 0; i < 4; i++) {
        const Turn &t = turns[i];
        auto point = [&](int k) {
            float a = (CIRCLE[k][0] + (SMOOTH[k][0] - CIRCLE[k][0]) * share) * c[i], b = (CIRCLE[k][1] + (SMOOTH[k][1] - CIRCLE[k][1]) * share) * c[i];
            return D2D1::Point2F(t.x + t.ax * a + t.bx * b, t.y + t.ay * a + t.by * b);
        };
        if (i == 0) s->BeginFigure(point(0), D2D1_FIGURE_BEGIN_FILLED); else s->AddLine(point(0));
        if (c[i] > 0) for (int k = 1; k < 10; k += 3) s->AddBezier(D2D1::BezierSegment(point(k), point(k + 1), point(k + 2)));
    }
    s->EndFigure(D2D1_FIGURE_END_CLOSED);
    s->Close();
    return g;
}

/// The last shapes of a node, which most frames draw again.
struct Shapes : Extra {
    struct One { float w = -1, h = -1, inset = 0, corners[4] = {}; bool smooth = false; Com<ID2D1Geometry> made; } last[2];
    int next = 0;
};
Com<ID2D1Geometry> Node::outline(float inset) const {
    float w = drawn.w, h = drawn.h;
    auto &all = const_cast<Node *>(this)->ensure<Shapes>();
    for (auto &one : all.last)
        if (one.made && one.w == w && one.h == h && one.inset == inset && one.smooth == smooth && !memcmp(one.corners, corners, sizeof corners)) return one.made;
    float c[4];
    for (int i = 0; i < 4; i++) c[i] = corners[i] > 0 ? std::max(corners[i] - inset, 0.f) : 0;
    auto &one = all.last[all.next];
    all.next ^= 1;
    one.w = w; one.h = h; one.inset = inset; one.smooth = smooth;
    memcpy(one.corners, corners, sizeof corners);
    one.made = shape({inset, inset, w - 2 * inset, h - 2 * inset}, c, smooth);
    return one.made;
}

// ---- What the pointer meets

struct Slop : Extra { float l = 0, t = 0, r = 0, b = 0; };

bool inside(Node &n, Point p) {
    float l = 0, t = 0, r = 0, b = 0;
    if (auto *s = n.get<Slop>()) { l = s->l; t = s->t; r = s->r; b = s->b; }
    if (p.x < -l || p.y < -t || p.x >= n.frame.w + r || p.y >= n.frame.h + b) return false;
    for (Decor *d : n.decors) if (!d->reaches(n, p)) return false;
    return true;
}
bool Node::hits(Point p) { return acts(*this) && vein::inside(*this, p); }

using Also = std::function<bool(Node &)>;
/// `also` answers for those that take no press and are asked for all the same.
static Node *hit(Node &n, Point p, const Also *also) {
    if (n.hidden || n.leaving || n.fade <= 0 || turnedAway(n)) return nullptr;
    Matrix m = placeOf(n);
    if (!invert(m)) return nullptr;
    p = through(m, p);
    for (Decor *d : n.decors) if (!d->reaches(n, p)) return nullptr;
    if (n.covers(p)) return &n;
    if (!clips(n) || Rect{0, 0, n.frame.w, n.frame.h}.contains(p)) {
        Node *in = n.inside();
        if (in && in != &n) { if (Node *h = hit(*in, p, also)) return h; }
        else for (bool pinned : {true, false}) // what sticks is on top
            for (size_t i = n.children.size(); i-- > 0;) if (sticks(*n.children[i]) == pinned) if (Node *h = hit(*n.children[i], p, also)) return h;
    }
    return n.hits(p) || (also && vein::inside(n, p) && (*also)(n)) ? &n : nullptr;
}
Node *hit(Node &n, Point p) { return hit(n, p, nullptr); }
Node *under(Window &w, Point p, const Also &wanted) {
    for (Node *n = hit(*w.root(), p, &wanted); n; n = n->parent) if (wanted(*n)) return n;
    return nullptr;
}

// ---- Looks

struct States : Extra {
    Look hovered, pressed, focused, within;
    Ring hoverRing, pressedRing, focusRing, withinRing, own;
    bool styled = false, follow = false, hasWithin = false;
    float fade = 0;
    Shown from{}, to{}, now{};
    double began = 0;
    bool known = false;
};
static bool has(VeinColor c) { return c.light || c.dark; }
static Look over(Look l, const Look &x) {
    if (has(x.bg)) l.bg = x.bg;
    if (has(x.fg)) l.fg = x.fg;
    if (has(x.border)) l.border = x.border;
    if (x.width >= 0) l.width = x.width;
    if (x.opacity >= 0) l.opacity = x.opacity;
    if (x.scale != 1) l.scale = x.scale;
    return l;
}
/// Whose hover and press a node shows: its own, or those of the nearest box around it that is pressed.
static const Node *source(const Node &n, const States *s) {
    if (!s || !s->follow) return &n;
    for (const Node *p = n.parent; p; p = p->parent) if (p->paint.flags & F_PRESS) return p;
    return nullptr;
}
static Look lookOf(const Node &n, Ring *ring) {
    const States *s = n.get<States>();
    Look l{n.paint.bg, {}, n.paint.border, n.paint.borderWidth, n.paint.opacity, 1};
    const Node *from = source(n, s);
    uint32_t state = (from ? from->state : 0) & ~uint32_t(S_WITHIN);
    state |= n.state & S_WITHIN;
    if (state & S_HOVERED && has(n.paint.hover)) l.bg = n.paint.hover;
    if (!s) return l;
    if (s->styled) {
        if (state & S_HOVERED) l = over(l, s->hovered);
        if (state & S_WITHIN && s->hasWithin) l = over(l, s->within);
        if (state & S_FOCUSED) l = over(l, s->focused);
        if (state & S_PRESSED) l = over(l, s->pressed);
    }
    if (ring) {
        if (state & S_PRESSED && s->pressedRing.width > 0) *ring = s->pressedRing;
        else if (state & S_FOCUSED && s->focusRing.width > 0) *ring = s->focusRing;
        else if (state & S_WITHIN && s->withinRing.width > 0) *ring = s->withinRing;
        else if (state & S_HOVERED && s->hoverRing.width > 0) *ring = s->hoverRing;
        else *ring = s->own;
    }
    return l;
}
bool hasLooks(const Node &n) { return has(n.paint.hover) || n.paint.flags & F_PRESS || n.kind == K_NATIVE || n.get<States>(); }
static D2D1_COLOR_F between(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    if (a.a == 0) a = {b.r, b.g, b.b, 0};
    if (b.a == 0) b = {a.r, a.g, a.b, 0};
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
static bool alike(const Shown &a, const Shown &b) {
    return !memcmp(&a.bg, &b.bg, sizeof a.bg) && !memcmp(&a.border, &b.border, sizeof a.border) && a.width == b.width && a.opacity == b.opacity && a.scale == b.scale;
}
static Shown stated(Node &n) {
    Ring ring;
    Look l = lookOf(n, &ring);
    // The few colors of a contrast theme have none for a fill (`FILL` in vein/types.blood) that differs from the
    // background: a line around it shows it, as around the theme's own buttons.
    if (contrast() && l.bg.light == 8 && l.bg.dark == 8 && l.width <= 0 && !n.sided) { l.border = {1, 1}; l.width = 1; }
    Shown to{color(l.bg), color(l.border), l.width, l.opacity, l.scale, ring};
    States *s = n.get<States>();
    if (!s || !s->styled || s->fade <= 0 || onPaper() || reduceMotion()) return to;
    if (!s->known) { s->known = true; s->to = s->now = to; return to; }
    if (!alike(to, s->to)) {
        s->from = s->now; s->to = to; s->began = now();
        frames([r = Ref(&n)](double ms) {
            Node *n = r.get();
            States *s = n ? n->get<States>() : nullptr;
            if (!s) return false;
            n->redraw();
            return ms - s->began < s->fade * 1000;
        });
    }
    float t = std::clamp(float((now() - s->began) / (s->fade * 1000)), 0.f, 1.f);
    if (t < 1) {
        t = t * t * (3 - 2 * t);
        const Shown &a = s->from;
        to = {between(a.bg, to.bg, t), between(a.border, to.border, t), a.width + (to.width - a.width) * t, a.opacity + (to.opacity - a.opacity) * t, a.scale + (to.scale - a.scale) * t, ring};
    }
    s->now = to;
    return to;
}
Shown shown(Node &n) {
    Shown s = stated(n);
    if (n.extras.empty() || !hooks().look) return s;
    Seen now{s.bg, s.border, s.opacity};
    hooks().look(n, now);
    s.bg = now.bg; s.border = now.border; s.opacity = now.opacity;
    return s;
}
bool tint(const Node *n, VeinColor &out) {
    for (n = n ? n->parent : nullptr; n; n = n->parent) {
        const States *s = n->get<States>();
        if (!s || !s->styled) continue;
        Look l = lookOf(*n, nullptr);
        if (has(l.fg)) { out = l.fg; return true; }
    }
    return false;
}
void setState(Node *n, uint32_t bits, bool on) {
    if (!n) return;
    uint32_t to = on ? n->state | bits : n->state & ~bits;
    if (to == n->state) return;
    n->state = to;
    n->redraw();
}

void Node::setPaint(const VeinPaint &p) {
    bool pressed = paint.flags & F_PRESS;
    if (hooks().changing) hooks().changing(*this, nullptr);
    paint = p;
    if (!cornered) for (float &c : corners) c = p.radius;
    if (pressed && !(p.flags & F_PRESS)) setState(this, S_PRESSED, false);
    redraw();
}

// ---- What Blood says of any box

static Look readLook(Reader &r) {
    Look l;
    l.bg = r.color(); l.fg = r.color(); l.border = r.color();
    l.width = r.f32(); l.opacity = r.f32(); l.scale = r.f32();
    return l;
}
static Ring readRing(Reader &r) { Ring g; g.width = r.f32(); g.color = r.color(); g.line = r.u32(); g.gap = r.f32(); return g; }

VEIN_LOAD {
    onFacet(1, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        auto &s = n->ensure<States>();
        s.styled = r.has();
        s.hovered = r.has() ? readLook(r) : Look{};
        s.pressed = r.has() ? readLook(r) : Look{};
        s.focused = r.has() ? readLook(r) : Look{};
        s.follow = r.flag();
        s.fade = r.f32();
        n->redraw();
    });
    onFacet(611, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        auto &s = n->ensure<States>();
        s.hoverRing = readRing(r); s.pressedRing = readRing(r); s.focusRing = readRing(r); s.withinRing = readRing(r);
        s.hasWithin = r.flag();
        s.within = s.hasWithin ? readLook(r) : Look{};
        n->redraw();
    });
    onFacet(610, [](uint32_t, Node *n, Reader r) { if (n) { n->ensure<States>().own = readRing(r); n->redraw(); } });
    onFacet(8, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        n->sided = r.has();
        float all = 0;
        for (float &c : n->corners) { c = r.f32(); all += c; }
        // Without corners of its own it keeps the plain ones.
        n->cornered = r.has() && all > 0;
        if (!n->cornered) for (float &c : n->corners) c = n->paint.radius;
        n->smooth = r.has() ? r.flag() : true;
        for (float &w : n->widths) w = r.f32();
        // They come as top, right, bottom, left.
        VeinColor top = r.color(), right = r.color(), bottom = r.color(), left = r.color();
        n->sides[0] = left; n->sides[1] = top; n->sides[2] = right; n->sides[3] = bottom;
        n->line = std::min(r.u32(), 2u);
        n->dash = r.f32(); n->gap = r.f32();
        n->redraw();
    });
    onFacet(206, [](uint32_t, Node *n, Reader r) { if (n) { n->clip = r.has() ? (r.flag() ? 1 : 0) : -1; n->redraw(); } });
    // By a view that is unseen, and by a dock for a panel it keeps: a node has one of the two.
    for (uint32_t id : {615u, 520u}) onFacet(id, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        n->hidden = r.flag();
        if (n->hidden) focusGone(*n);
        n->redraw();
        repick();
    });
    onFacet(14, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) { n->drop<Slop>(); return; }
        auto &s = n->ensure<Slop>();
        s.l = r.f32(); s.t = r.f32(); s.r = r.f32(); s.b = r.f32();
    });
    onFacet(7, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (hooks().changing) hooks().changing(*n, nullptr);
        n->posed = r.has();
        const Pose was = n->pose;
        Pose &p = n->pose = {};
        p.kx = was.kx; p.ky = was.ky; p.back = was.back;
        if (r.has()) {
            p.x = r.f32(); p.y = r.f32(); p.sx = r.f32(); p.sy = r.f32(); p.turn = r.f32(); p.ox = r.f32(); p.oy = r.f32(); p.rx = r.f32(); p.ry = r.f32();
        }
        n->redraw();
    });
    onFacet(440, [](uint32_t, Node *, Reader) {}); // where a leaf stands on a line of words: Blood lays it out
    // Which way it runs: Blood has turned the places already, so only what the host lays out asks.
    onFacet(420, [](uint32_t, Node *n, Reader r) { if (n) { n->dir = r.has() ? (r.flag() ? 2 : 1) : 0; n->redraw(); } });
}
}
