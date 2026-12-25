// Motion of a node: how its frame, colors and opacity get from one value to the next, its transform, how it comes and
// goes, shared elements, and who hears that all of it settled. vein/facet.blood, vein/motion.blood
#include "moves.h"
#include "../system/system.h"
#include <d2d1effects_2.h>
#include <map>
#pragma comment(lib, "dxguid.lib")

namespace vein::motion {

// ---- Values between two others

float blend(float a, float b, double t) { return mixedf(a, b, t); }
D2D1_COLOR_F blend(D2D1_COLOR_F a, D2D1_COLOR_F b, double t) {
    // Clear has no color of its own. A spring that overshoots stays a color.
    if (a.a <= 0) a = {b.r, b.g, b.b, 0};
    if (b.a <= 0) b = {a.r, a.g, a.b, 0};
    auto part = [t](float x, float y) { return std::clamp(mixedf(x, y, t), 0.f, 1.f); };
    return {part(a.r, b.r), part(a.g, b.g), part(a.b, b.b), part(a.a, b.a)};
}
Pose blend(const Pose &a, const Pose &b, double t) {
    Pose p;
    p.x = mixedf(a.x, b.x, t); p.y = mixedf(a.y, b.y, t);
    p.sx = mixedf(a.sx, b.sx, t); p.sy = mixedf(a.sy, b.sy, t);
    p.turn = mixedf(a.turn, b.turn, t);
    p.ox = mixedf(a.ox, b.ox, t); p.oy = mixedf(a.oy, b.oy, t);
    p.rx = mixedf(a.rx, b.rx, t); p.ry = mixedf(a.ry, b.ry, t);
    p.kx = mixedf(a.kx, b.kx, t); p.ky = mixedf(a.ky, b.ky, t);
    return p;
}
Six parts(float n) { return {n, 0, 0, 0, 0, 0}; }
Six parts(D2D1_COLOR_F c) { return {c.r, c.g, c.b, c.a, 0, 0}; }
Six parts(const Pose &p) {
    // The matrix alone would take a whole turn for none.
    const Matrix m = poseMatrix(p, {0, 0});
    return {m._11 + p.turn / 57.3, m._12 + p.rx / 57.3, m._21 + p.ry / 57.3, m._22, m._31, m._32};
}
Matrix product(const Matrix &a, const Matrix &b) { return *D2D1::Matrix3x2F::ReinterpretBaseType(&a) * *D2D1::Matrix3x2F::ReinterpretBaseType(&b); }
bool turnBack(Matrix &m) { return D2D1::Matrix3x2F::ReinterpretBaseType(&m)->Invert(); }

/// The same transform around another fixed point, given in shares of `s`.
static Pose around(Pose p, float ox, float oy, Size s) {
    if (p.ox == ox && p.oy == oy) return p;
    const Matrix m = poseMatrix(p, s);
    const Point o{ox * s.w, oy * s.h}, to = put(m, o);
    p.ox = ox; p.oy = oy;
    p.x = to.x - o.x; p.y = to.y - o.y;
    return p;
}
/// `p` with its turns less than half a turn from those of `to`, so that it goes the short way.
static Pose nearTo(Pose p, const Pose &to) {
    auto near_ = [](float a, float b) { return b - std::remainder(b - a, 360.f); };
    p.turn = near_(p.turn, to.turn); p.rx = near_(p.rx, to.rx); p.ry = near_(p.ry, to.ry);
    return p;
}
static bool still(const Pose &p) { return parts(p) == parts(Pose{}); }
static Pose readPose(Reader &r) {
    Pose p;
    if (!r.has()) return p;
    p.x = r.f32(); p.y = r.f32(); p.sx = r.f32(); p.sy = r.f32(); p.turn = r.f32(); p.ox = r.f32(); p.oy = r.f32(); p.rx = r.f32(); p.ry = r.f32();
    return p;
}
static bool same(VeinColor a, VeinColor b) { return a.light == b.light && a.dark == b.dark; }

// ---- All that have a state, and the clock they share

static auto &everyone() { static auto &all = *new std::vector<Moves *>; return all; }
static Ticket ticket;
static int names; // of shared elements, on nodes that are there

Moves::Moves() { everyone().push_back(this); }
Moves::~Moves() {
    auto &all = everyone();
    all.erase(std::remove(all.begin(), all.end(), this), all.end());
}
void Moves::gone(Node &) {
    drive.reset();
    done = nullptr;
    asks = awake = false;
    if (!name.empty()) { names--; name.clear(); }
}
Moves *movesOf(const Node *n) { return n && !n->extras.empty() ? n->get<Moves>() : nullptr; }
void eachMoves(const std::function<void(Moves &)> &fn) { for (Moves *m : std::vector<Moves *>(everyone())) fn(*m); }

static void settled(Ref at);
/// Out of sight a loop need not draw. It goes on by itself, as it is a matter of the time alone.
static bool hiddenAway(const Node &n) {
    for (const Node *p = &n; p; p = p->parent) if (p->hidden) return true;
    return false;
}
static bool tick(double ms) {
    const bool reduced = reduceMotion();
    bool more = false;
    std::vector<Ref> rest;
    std::vector<std::function<void()>> left;
    for (Moves *m : everyone()) {
        if (!m->awake) continue;
        m->awake = m->step(ms, reduced);
        if (m->settles > 0 && ms >= m->settles) { m->settles = 0; rest.push_back(Ref(m->node)); }
        if (m->leaving && m->done && m->exitLeft(ms) <= 0) {
            // What it is in may wait for others: until then it is not to be seen.
            m->node->hidden = true;
            left.push_back(std::exchange(m->done, nullptr));
        }
        more = more || m->awake;
    }
    if (!more) ticket = 0;
    // From here on nodes may come, go and start to move.
    for (auto &fn : left) fn();
    for (Ref r : rest) settled(r);
    return more;
}
void Moves::wake() {
    awake = true;
    if (!ticket) ticket = frames(tick);
}

// ---- Where a node is now

Pose Moves::poseNow(double ms) const { return pose.on ? pose.at(ms) : posed; }
Matrix Moves::ownPlace(double ms, Size s) const {
    Matrix m = poseMatrix(poseNow(ms), s);
    if (entering.on || !still(entering.to)) m = product(poseMatrix(entering.at(ms), s), m);
    return m;
}
double Moves::left(double ms) const {
    double most = 0;
    for (auto *t : {&x, &y, &w, &h, &opacity, &coming}) most = std::max(most, t->left(ms));
    for (auto *t : {&pose, &entering}) most = std::max(most, t->left(ms));
    for (auto *t : {&bg, &border}) most = std::max(most, t->left(ms));
    return std::max(most, old.left(ms));
}
bool Moves::step(double ms, bool reduced) {
    Node &n = *node;
    const double t = ms / 1000;
    if (framed) {
        const Rect &f = n.frame;
        auto part = [ms](Track<float> &k, float goal) { if (!k.on) return goal; if (k.done(ms)) { k.stop(goal); return goal; } return k.at(ms); };
        n.drawn = {part(x, f.x), part(y, f.y), std::max(part(w, f.w), 0.f), std::max(part(h, f.h), 0.f)};
        framed = x.on || y.on || w.on || h.on;
    }
    const Size s{n.drawn.w, n.drawn.h}, room{n.frame.w, n.frame.h};
    if (pose.on && pose.done(ms)) pose.on = false;
    if (entering.on && entering.done(ms)) entering.on = false;
    Driven d;
    bool moves = false;
    const bool drives = drive && drive->look(t, reduced, d, moves);
    if (pose.on || entering.on || !still(entering.to) || moves) {
        Matrix m = ownPlace(ms, s);
        if (moves) {
            // It turns and scales the node under the node's own look, and moves it on from there.
            const Point by{std::exchange(d.pose.x, 0.f), std::exchange(d.pose.y, 0.f)};
            m = product(product(poseMatrix(d.pose, s), m), byPoints(by.x, by.y));
        }
        n.way = m;
    } else n.way.reset();
    if (moves) {
        // It is met where it belongs: a drag that is let go at once where it will end, one under way where it was taken.
        Driven to = d;
        if (drive->drags()) to = drive->value(drive->dragging ? drive->base : drive->at);
        const Point by{std::exchange(to.pose.x, 0.f), std::exchange(to.pose.y, 0.f)};
        n.rests = product(product(poseMatrix(to.pose, room), poseMatrix(n.pose, room)), byPoints(by.x, by.y));
    } else n.rests.reset();
    if (drive && veils) {
        const double at = drive->inputAt(t);
        if (std::isfinite(at)) tellBackdrop(n, clear == full ? 1.f : float(1 - std::clamp((at - full) / (clear - full), 0.0, 1.0)));
    }
    if (old.image && old.left(ms) <= 0) { old = {}; decorates(); }
    if (!hiddenAway(n)) n.redraw();
    const double over = left(ms);
    if (over <= 0) for (auto *k : {&opacity, &coming}) k->on = false;
    if (over <= 0) bg.on = border.on = false;
    return over > 0 || (drives && drive->runs(t)) || settles > 0 || (leaving && done);
}
Matrix toWindowNow(const Node &n) {
    Matrix m = D2D1::Matrix3x2F::Identity();
    for (const Node *p = &n; p; p = p->parent) m = product(m, drawnAt(*p));
    return m;
}
/// It hides its back, and that is what it shows.
static bool showsBack(const Node &n) {
    if (!n.pose.back) return false;
    const Matrix m = n.way ? *n.way : poseMatrix(n.pose, {0, 0});
    return (m._11 * m._22 - m._12 * m._21) * n.pose.sx * n.pose.sy < 0;
}
bool shownAt(const Node &n, Point p) {
    for (const Node *up = &n; up; up = up->parent) {
        const Moves *m = movesOf(up);
        const float shows = (m && m->seen ? m->seenOpacity : up->paint.opacity) * up->fade;
        if (up->hidden || up->leaving || shows < 0.01f || showsBack(*up)) return false;
        if (up != &n && !clips(*up)) continue;
        Matrix back = toWindowNow(*up);
        if (!turnBack(back)) return false;
        if (!Rect{0, 0, up->drawn.w, up->drawn.h}.contains(put(back, p))) return false;
    }
    return true;
}

// ---- Pictures of what it showed

void Moves::decorates() {
    const bool on = old.image;
    const bool is = std::find(node->decors.begin(), node->decors.end(), this) != node->decors.end();
    if (on == is) return;
    if (!on) { node->undecorate(this); return; }
    node->decorate(this);
    // Around all the others: a picture of the whole node takes the place of all they draw.
    auto &all = node->decors;
    std::rotate(all.begin(), std::find(all.begin(), all.end(), this), all.end());
}
void Moves::takeOld(const Clock &k, double delay) {
    if (!node->window() || node->drawn.w <= 0 || node->drawn.h <= 0) return;
    // What changes at every frame would put a picture into a picture without end.
    if (old.image && old.depth >= 3) { old = {}; decorates(); }
    const int depth = old.image ? old.depth + 1 : 0;
    Com<ID2D1Image> image = picture(*node);
    if (!image) return;
    old = {};
    old.depth = depth;
    old.image = image;
    old.generation = gfx().generation;
    old.place = drawnAt(*node);
    old.size = {node->drawn.w, node->drawn.h};
    old.opacity = seen ? seenOpacity : node->paint.opacity;
    old.clock = k;
    old.began = now() + delay * 1000;
    decorates();
    wake();
}
void Moves::dissolve() {
    if (faded) return;
    faded = true;
    takeOld(clockOf(FADE), 0);
    went = true;
}
void Moves::push(Draw &d, Node &) {
    if (!old.image) return;
    const float t = old.along = std::clamp(float(old.clock.at((now() - old.began) / 1000)), 0.f, 1.f);
    // One layer for both, in which their shares add up to the whole; and one for the new.
    vein::enter(d, D2D1::LayerParameters1());
    vein::enter(d, D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), t));
}
void Moves::pop(Draw &d, Node &n) {
    if (!old.image) return;
    leave(d);
    const float t = old.along;
    // Once, on the first sheet, when what other devices draw lies in it.
    const bool first = d.sheet < 0 || d.sheet == n.last.from;
    if (first && old.generation == gfx().generation && t < 1) {
        if (!old.thin && SUCCEEDED(d.dc->CreateEffect(CLSID_D2D1Opacity, &old.thin))) old.thin->SetInput(0, old.image.Get());
        // Where it was, seen from where the node is now, whose opacity is around both.
        Matrix here = drawnAt(n), was = old.place;
        const float own = std::max(seenOpacity * n.fade, 0.001f);
        if (old.thin && (old.stays || turnBack(here))) {
            old.thin->SetValue(D2D1_OPACITY_PROP_OPACITY, std::clamp((1 - t) * (old.stays ? 1.f : old.opacity / own), 0.f, 1.f));
            Matrix all;
            d.dc->GetTransform(&all);
            if (!old.stays) d.dc->SetTransform(product(product(was, here), all));
            d.dc->DrawImage(old.thin.Get(), nullptr, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_PLUS);
            d.dc->SetTransform(all);
        }
    }
    leave(d);
}
float Moves::reach(Node &n) {
    if (!old.image) return 0;
    // The old may be larger than what is there now.
    if (old.stays) return std::max({old.size.w - n.drawn.w, old.size.h - n.drawn.h, 0.f}) + 2;
    // As far as the picture lies from where the node is.
    Matrix here = drawnAt(n);
    if (!turnBack(here)) return 0;
    const Matrix m = product(old.place, here);
    float far_ = 0;
    for (Point p : {Point{0, 0}, Point{old.size.w, 0}, Point{0, old.size.h}, Point{old.size.w, old.size.h}}) {
        const Point q = put(m, p);
        far_ = std::max({far_, -q.x, -q.y, q.x - n.drawn.w, q.y - n.drawn.h});
    }
    return far_;
}

// ---- Changes, as the core tells of them

static void finish(Moves &m);
Moves &prepare(Node &n) {
    Moves *m = n.get<Moves>();
    if (!m) {
        m = &n.ensure<Moves>();
        m->node = &n;
        m->posed = n.pose;
        // Facets come before the first frame: one that has none yet was made in this batch.
        m->fresh = n.frame.w == 0 && n.frame.h == 0 && n.frame.x == 0 && n.frame.y == 0;
        m->paintBg = n.paint.bg; m->paintBorder = n.paint.border; m->paintOpacity = n.paint.opacity;
    }
    if (m->pending) return *m;
    m->pending = true;
    afterCommit([r = Ref(&n)] { if (Moves *m = movesOf(r.get())) finish(*m); });
    return *m;
}

/// The frame of a node changes to `to`; `frame` and `drawn` are the old ones still. True when motion sees to `drawn`.
static bool moving(Node &n, Rect to, bool) {
    Moves *mine = movesOf(&n), *around_ = movesOf(n.parent);
    Way way;
    if (around_) way = around_->resizing;
    if (!way.what && mine && mine->move.what & FRAME) way = mine->move;
    if (!mine && !way.what) return false;
    const bool first = n.frame.w == 0 && n.frame.h == 0 && n.frame.x == 0 && n.frame.y == 0;
    const bool resize = to.w != n.frame.w || to.h != n.frame.h;
    Moves &m = prepare(n);
    bool play = way.what && !first && !m.fresh && n.window();
    if (play && reduceMotion()) { m.dissolve(); play = false; }
    if (play && resize) m.resizing = way;
    if (!play) {
        for (auto *t : {&m.x, &m.y, &m.w, &m.h}) t->on = false;
        m.framed = false;
        m.stale = true;
        n.drawn = to;
        return true;
    }
    const double ms = now();
    const Rect was = n.drawn;
    bool any = m.x.go(was.x, to.x, way, ms);
    any = m.y.go(was.y, to.y, way, ms) || any;
    any = m.w.go(was.w, to.w, way, ms) || any;
    any = m.h.go(was.h, to.h, way, ms) || any;
    m.framed = true;
    m.went = m.went || any;
    if (!m.x.on) n.drawn.x = to.x;
    if (!m.y.on) n.drawn.y = to.y;
    if (!m.w.on) n.drawn.w = to.w;
    if (!m.h.on) n.drawn.h = to.h;
    m.wake();
    return true;
}
/// The paint, pose or text of a node is about to change; `text` is the new one, or null.
static void changing(Node &n, const VeinText *text) {
    Moves *m = movesOf(&n);
    if (!m || m->leaving) return;
    if (!text) { prepare(n).painting = true; return; }
    if (same(text->fg, m->ink)) return;
    m->ink = text->fg;
    if (m->fresh || !(m->move.what & COLOR) || n.frame.w <= 0) return;
    // The words are set anew, so the old ones go as a picture while the new ones come.
    const Way &w = m->move;
    Clock k = reduceMotion() ? clockOf(FADE) : clockOf(w.kind == SPRING ? curve(0, 0, 0.58, 1, w.a) : w);
    if (k.secs <= 0) return;
    m->takeOld(k, reduceMotion() ? 0 : w.delay);
    m->old.stays = true;
    prepare(n).went = true;
}
/// How a node looks, with all its states, before it is drawn.
static void look(Node &n, Seen &d) {
    Moves *m = movesOf(&n);
    if (!m) return;
    const double ms = now();
    if (m->bg.on) d.bg = blend(m->bg.from, d.bg, m->bg.done(ms) ? 1 : m->bg.clock.at((ms - m->bg.began) / 1000));
    if (m->border.on) d.border = blend(m->border.from, d.border, m->border.done(ms) ? 1 : m->border.clock.at((ms - m->border.began) / 1000));
    if (m->opacity.on) d.opacity = blend(m->opacity.from, d.opacity, m->opacity.done(ms) ? 1 : m->opacity.clock.at((ms - m->opacity.began) / 1000));
    m->seenBg = d.bg; m->seenBorder = d.border; m->seenOpacity = d.opacity;
    m->seen = true;
    if (m->coming.on || m->leaving) d.opacity *= m->coming.at(ms);
    Driven by;
    bool moves = false;
    if (m->drive && m->drive->look(ms / 1000, reduceMotion(), by, moves)) {
        if (m->drive->mask & OPACITY) d.opacity *= by.opacity;
        if (m->drive->mask & COLOR) { d.bg = by.bg; d.border = by.border; }
    }
    d.opacity = std::clamp(d.opacity, 0.f, 1.f);
}

// ---- Shared elements: a diff may add the destination before removing the source, or drop an entire ancestor

struct Origin { Rect at; Window *in; };
static auto &origins() { static auto &all = *new std::map<std::string, Origin>; return all; }
static Rect boundsOf(const Matrix &m, Size s) {
    const Point p[4] = {put(m, {0, 0}), put(m, {s.w, 0}), put(m, {0, s.h}), put(m, {s.w, s.h})};
    float l = p[0].x, t = p[0].y, r = l, b = t;
    for (Point q : p) { l = std::min(l, q.x); t = std::min(t, q.y); r = std::max(r, q.x); b = std::max(b, q.y); }
    return {l, t, r - l, b - t};
}
static void giveUp(Moves &m) {
    std::string name = std::exchange(m.name, {});
    if (name.empty()) return;
    names--;
    Window *w = m.node->window();
    if (!w) return;
    if (origins().empty()) post([] { origins().clear(); }); // after every destination of this batch
    origins()[name] = {boundsOf(toWindowNow(*m.node), {m.node->drawn.w, m.node->drawn.h}), w};
}
static bool arrive(Moves &m) {
    Node &n = *m.node;
    auto found = origins().find(m.name);
    if (found == origins().end() || found->second.in != n.window()) return false;
    const Rect from = found->second.at;
    origins().erase(found);
    Matrix back = n.parent ? toWindowNow(*n.parent) : Matrix(D2D1::Matrix3x2F::Identity());
    if (!turnBack(back)) return false;
    const Rect r = boundsOf(product(byPoints(from.x, from.y), back), {from.w, from.h});
    if (r.w <= 0 || r.h <= 0 || n.frame.w <= 0 || n.frame.h <= 0) return false;
    const double ms = now();
    if (reduceMotion()) { m.went = m.coming.go(0, 1, FADE, ms) || m.went; return true; }
    Pose p;
    p.ox = p.oy = 0;
    p.x = r.x - n.frame.x - n.pinned.x; p.y = r.y - n.frame.y - n.pinned.y;
    p.sx = r.w / n.frame.w; p.sy = r.h / n.frame.h;
    m.pose.on = false;
    m.went = m.pose.go(around(p, m.posed.ox, m.posed.oy, {n.frame.w, n.frame.h}), m.posed, m.move.what ? m.move : SPRINGY, ms) || m.went;
    return true;
}

// ---- The end of a batch

static auto &throughShaders() { static auto &fn = *new std::function<bool(Node &)>; return fn; }
void onPasses(std::function<bool(Node &)> fn) { throughShaders() = std::move(fn); }
static auto &backdrops() { static auto &fn = *new std::function<void(Node &, float)>; return fn; }
void onBackdrop(std::function<void(Node &, float)> fn) { backdrops() = std::move(fn); }
void tellBackdrop(Node &n, float share) { if (backdrops()) backdrops()(n, share); }

static void painted(Moves &m, bool reduced) {
    Node &n = *m.node;
    const VeinPaint &p = n.paint;
    const bool bg = !same(p.bg, m.paintBg), border = !same(p.border, m.paintBorder), opacity = p.opacity != m.paintOpacity;
    m.paintBg = p.bg; m.paintBorder = p.border; m.paintOpacity = p.opacity;
    if (m.fresh || !m.seen) return; // nothing to travel from before it was seen
    const Way &way = reduced ? FADE : m.move;
    const double ms = now();
    if (m.move.what & COLOR) {
        if (bg) m.went = m.bg.go(m.seenBg, color(p.bg), way, ms) || m.went;
        if (border) m.went = m.border.go(m.seenBorder, color(p.border), way, ms) || m.went;
    } else { if (bg) m.bg.on = false; if (border) m.border.on = false; }
    if (opacity) { if (m.move.what & OPACITY) m.went = m.opacity.go(m.seenOpacity, p.opacity, way, ms) || m.went; else m.opacity.on = false; }
}
static void finish(Moves &m) {
    Node &n = *m.node;
    const bool reduced = reduceMotion();
    const double ms = now();
    m.resizing = {};
    if (std::exchange(m.painting, false)) painted(m, reduced);
    if (parts(n.pose) != parts(m.posed) || n.pose.ox != m.posed.ox || n.pose.oy != m.posed.oy) {
        const Pose to = n.pose;
        const bool animate = !m.fresh && m.move.what & TRANSFORM && n.window();
        if (animate && reduced) {
            // The node has its new pose already, and goes from where the last one had it.
            if (!n.way) n.way = m.ownPlace(ms, {n.drawn.w, n.drawn.h});
            m.dissolve();
        }
        if (animate && !reduced) {
            Pose from = around(m.poseNow(ms), to.ox, to.oy, {n.drawn.w, n.drawn.h});
            // One that hides its back goes through every angle, so that it is gone from the moment it is on edge.
            if (!to.back) from = nearTo(from, to);
            m.went = m.pose.go(from, to, m.move, ms) || m.went;
        } else { m.pose.on = false; m.stale = true; }
        m.posed = to;
    }
    const bool shared = m.named && !m.name.empty() && arrive(m);
    if (!shared && m.fresh && m.present && !(throughShaders() && throughShaders()(n))) {
        if (!reduced) m.went = m.entering.go(m.start, Pose{}, m.enter, ms) || m.went;
        m.went = m.coming.go(reduced ? 0 : m.initial, 1, reduced ? FADE : m.enter, ms) || m.went;
    }
    if (m.drive) m.drive->bind();
    m.pending = m.fresh = m.named = m.faded = false;
    // What is drawn next already shows it where it begins.
    m.step(ms, reduced);
    m.wake();
    m.watch();
}

// ---- Settling

void Moves::watch() {
    if (!went && !stale) return;
    const bool moved = std::exchange(went, false);
    stale = false;
    settles = 0;
    if (!asks) return;
    const double ms = now();
    double over = left(ms);
    if (drive) over = std::max(over, drive->left(ms / 1000) * 1000);
    if (!moved && over <= 0) return;
    settles = std::max(ms + over, 1.0);
    wake();
}
static void settled(Ref at) {
    Node *n = at.get();
    Moves *m = movesOf(n);
    if (!m || !m->asks || m->settles > 0) return;
    const bool dragged = std::exchange(m->dragged, false);
    Bytes b;
    b.u32(dragged);
    emit(n->slot, 2300, dragged ? float(m->rested) : 0, b);
    if (dragged) if (Moves *m = movesOf(at.get()); m && m->drive) m->drive->heard();
}

// ---- Leaving

/// The box whose exit a node has: a window's is its content.
static Node &bodyOf(Node &n) { Node *in = n.kind == K_WINDOW ? n.inside() : nullptr; return in ? *in : n; }
/// Names go to who takes them over, and what a finger or a scroll view drives stays as it is.
static void letGo(Node &n) {
    if (Moves *m = movesOf(&n)) {
        giveUp(*m);
        m->asks = false;
        m->settles = 0;
        if (m->drive && m->drive->source != BY_TIME) { m->drive->deaf = true; if (m->drive->follow) std::exchange(m->drive->follow, nullptr)(); }
    }
    for (Node *c : n.children) letGo(*c);
    if (Node *in = n.inside(); in && in != &n) letGo(*in);
}
static Moves *exits(Node &n) {
    Moves *m = movesOf(&n);
    return m && !m->leaving && m->present && m->exit.lasts() && !n.hidden && n.window() && n.drawn.w > 0 && n.drawn.h > 0 ? m : nullptr;
}
static void goAway(Moves &m, std::function<void()> done) {
    const bool reduced = reduceMotion();
    const double ms = now();
    m.leaving = true;
    m.node->leaving = true;
    m.done = std::move(done);
    if (!reduced) m.entering.go(around(m.entering.at(ms), m.end.ox, m.end.oy, {m.node->drawn.w, m.node->drawn.h}), m.end, m.exit, ms);
    const float now_ = m.coming.on ? m.coming.at(ms) : 1;
    m.coming.go(now_, reduced ? 0 : m.final, reduced ? FADE : m.exit, ms);
    m.wake();
}
bool leave(Node &n, std::function<void()> done) {
    letGo(n);
    Moves *m = exits(n);
    if (!m) return false;
    goAway(*m, std::move(done));
    return true;
}
bool leaveWithin(Node &n, std::function<void()> done) {
    if (throughShaders() && throughShaders()(n)) { letGo(n); return false; }
    if (leave(n, done)) return true;
    Node *in = n.inside() ? n.inside() : &n;
    std::vector<Moves *> all;
    for (Node *c : in->children) if (Moves *m = exits(*c)) all.push_back(m);
    if (all.empty()) return false;
    auto open = std::make_shared<size_t>(all.size());
    for (Moves *m : all) goAway(*m, [open, done] { if (!--*open) done(); });
    return true;
}
double exitLeft(Node &n) {
    const double ms = now();
    double most = 0;
    if (Moves *m = movesOf(&n); m && m->leaving) most = m->exitLeft(ms);
    if (Node *in = n.inside()) for (Node *c : in->children) if (Moves *m = movesOf(c); m && m->leaving) most = std::max(most, m->exitLeft(ms));
    return most;
}
bool frameWay(Node &n, Way &out) {
    Moves *m = movesOf(&n);
    if (!m || !(m->move.what & FRAME) || !m->move.lasts() || reduceMotion()) return false;
    out = m->move;
    return true;
}

// ---- What the app says

VEIN_LOAD {
    hooks().moving = moving;
    hooks().changing = changing;
    hooks().look = look;
    hooks().leaves = [](Node &n) {
        // Most of what goes has no exit, and nothing in it a name.
        Node &body = bodyOf(n);
        if (!names && !movesOf(&body)) return false;
        return leave(body, [node = &n] { release(*node); });
    };
    auto says = [](uint32_t id, void (*take)(Moves &, Reader)) {
        onFacet(id, [take](uint32_t, Node *n, Reader r) { if (n) take(prepare(bodyOf(*n)), r); });
    };
    says(6, [](Moves &m, Reader r) { m.move = r.has() ? readWay(r) : Way{}; });
    says(11, [](Moves &m, Reader r) {
        m.present = r.has();
        m.start = readPose(r); m.initial = r.f32();
        m.end = readPose(r); m.final = r.f32();
        m.enter = r.has() ? readWay(r) : Way{};
        m.exit = r.has() ? readWay(r) : Way{};
    });
    says(15, [](Moves &m, Reader r) {
        if (r.has() && m.drive && m.drive->source != BY_TIME && m.drive->take(r)) return;
        m.drive.reset();
        m.stale = true;
        if (!r.has()) return;
        auto next = std::make_unique<Drive>();
        next->of = &m;
        const uint32_t by = Reader(r).u32();
        next->source = by & 15;
        next->mirrored = by & 16;
        next->at = NAN;
        if (next->take(r)) m.drive = std::move(next);
    });
    says(130, [](Moves &m, Reader r) {
        giveUp(m);
        m.name = r.has() ? std::string(r.str()) : std::string();
        if (!m.name.empty()) names++;
        m.named = true;
    });
    says(131, [](Moves &m, Reader r) { m.asks = r.has(); });
    // `base.fades_backdrop`: the inputs of the node's drive at which the backdrop is whole, and gone.
    says(412, [](Moves &m, Reader r) {
        m.veils = r.has();
        if (!m.veils) { tellBackdrop(*m.node, 1); return; }
        m.full = r.f32(); m.clear = r.f32();
    });
    says(613, [](Moves &m, Reader r) {
        Node &n = *m.node;
        n.pose.kx = std::clamp(r.f32(), -89.f, 89.f);
        n.pose.ky = std::clamp(r.f32(), -89.f, 89.f);
    });
    says(614, [](Moves &m, Reader r) { m.node->pose.back = r.flag(); });
    // Reduce Motion may be another now.
    atLaunch([] {
        sys::onMessage(WM_SETTINGCHANGE, [](WPARAM, LPARAM) -> std::optional<LRESULT> {
            eachMoves([](Moves &m) { if (m.drive) m.wake(); });
            return std::nullopt;
        });
        return true;
    });
}
}
