// What a clock, a scroll view or a drag moves: one timeline, asked for its place at each frame. vein/motion.blood
#include "moves.h"
#include <map>

namespace vein::motion {

static const double ENDLESS = 1e30;
static const Clock &clockFor(Mark &m) { m.clock = clockOf(m.curve); if (m.curve.kind != SPRING) m.clock.secs = 1; return m.clock; }

// ---- What the app says

/// Takes what the app says now. False when that is of another kind.
bool Drive::take(Reader r) {
    if (r.u32() != (source | (mirrored ? 16u : 0u))) return false;
    mask = r.u32(); secs = r.f32(); delay = r.f32(); passes = r.u32(); order = r.u32();
    r.u32(); // the run: another one makes other bytes, and so a new drive
    const uint64_t first = r.u32();
    name = first | uint64_t(r.u32()) << 32;
    r.flag(); r.f32(); // the tick that is felt: nothing here is
    rest = r.f32(); glides = r.flag(); keep = r.f32();
    const double a = r.f32(), b = r.f32();
    low = std::min(a, b); high = std::max(a, b);
    bounce = std::clamp(r.f32(), 0.f, 1.f); every = r.f32();
    snaps.clear();
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) { Snap s; s.at = r.f32(); s.share = r.f32(); s.speed = r.f32(); snaps.push_back(s); }
    std::vector<Mark> all;
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) {
        Mark m;
        m.at = r.f32();
        Pose &p = m.pose;
        p.x = r.f32(); p.y = r.f32(); p.sx = r.f32(); p.sy = r.f32(); p.turn = r.f32(); p.ox = r.f32(); p.oy = r.f32(); p.rx = r.f32(); p.ry = r.f32();
        m.opacity = r.f32(); m.bg = r.color(); m.border = r.color();
        m.curve = readWay(r);
        clockFor(m);
        all.push_back(m);
    }
    if (all.size() < 2) return false;
    marks = std::move(all);
    return true;
}

// ---- Where it is

/// Where something with a speed is after `t` seconds of friction, bouncing between two walls; and when it stops.
struct Slide { double from, speed, rate, low, high, bounce; };
static std::pair<double, double> slide(const Slide &g, double t) {
    double x = g.from, v = g.speed, past = 0;
    for (int i = 0; i < 16 && std::abs(v) >= 0.5; i++) {
        const double stop = x + v / g.rate, wall = std::clamp(stop, g.low, g.high), left = t - past;
        const double secs = wall == stop ? std::log(std::abs(v) / 0.5) / g.rate : -std::log(1 - (wall - x) * g.rate / v) / g.rate;
        if (left < secs) return {x + v / g.rate * (1 - std::exp(-g.rate * left)), past};
        past += secs;
        v = wall == stop ? 0 : -(v - (wall - x) * g.rate) * g.bounce;
        x = wall;
    }
    return {x, past};
}
double Drive::inputAt(double t, double *speed) const {
    if (speed) *speed = 0;
    if (source == BY_TIME) {
        const double n = std::max((t - begin) / std::max(secs, 0.001), 0.0);
        double pass = std::floor(n), part = n - pass;
        if (passes && n >= passes) { pass = passes - 1.0; part = 1; }
        if (order >= 2 && std::fmod(pass, 2) != 0) part = 1 - part;
        return mixed(marks.front().at, marks.back().at, order & 1 ? 1 - part : part);
    }
    if (!ride || t >= rideBegan + rideSecs) return at;
    const double gone = std::max(t - rideBegan, 0.0), here = ride(gone);
    if (speed) *speed = (ride(std::min(gone + 0.001, rideSecs)) - here) / 0.001;
    return here;
}
Driven Drive::value(double x) const {
    size_t i = 1;
    while (i < marks.size() - 1 && x > marks[i].at) i++;
    const Mark &a = marks[i - 1], &b = marks[i];
    double t = b.at > a.at ? std::clamp((x - a.at) / (b.at - a.at), 0.0, 1.0) : x >= b.at ? 1 : 0;
    if (a.curve.kind != LINEAR && t > 0 && t < 1) t = a.clock.at(a.clock.secs * t);
    Driven d;
    d.pose = blend(a.pose, b.pose, t);
    d.opacity = std::clamp(mixedf(a.opacity, b.opacity, t), 0.f, 1.f);
    if (mask & COLOR) { d.bg = blend(color(a.bg), color(b.bg), t); d.border = blend(color(a.border), color(b.border), t); }
    return d;
}
bool Drive::look(double t, bool reduced, Driven &out, bool &moves) const {
    moves = false;
    const double x = bound ? inputAt(t) : NAN;
    if (!std::isfinite(x)) return false;
    out = value(x);
    moves = mask & TRANSFORM;
    // With Reduce Motion a drag still follows the finger. The clock goes to its last pose at once; loops and scrolling do
    // not move.
    if (moves && reduced && !drags()) {
        if (source != BY_TIME || !passes) moves = false;
        else {
            const bool back = order & 1, returns = order >= 2 && passes % 2 == 0;
            out.pose = (back != returns ? marks.front() : marks.back()).pose;
        }
    }
    return true;
}
double Drive::left(double t) const {
    if (ride) return std::max(rideBegan + rideSecs - t, 0.0);
    if (source != BY_TIME || !passes) return 0;
    return std::max(begin + (reduceMotion() && mask == TRANSFORM ? 0 : secs * passes) - t, 0.0);
}
bool Drive::runs(double t) const {
    if (source == BY_TIME && !passes) return !(reduceMotion() && mask == TRANSFORM);
    return left(t) > 0;
}

// ---- Going by itself

void Drive::go(double to, double takes, std::function<double(double)> way) {
    Moves &m = *of;
    ride = nullptr;
    if (reduceMotion() && std::abs(to - at) > 0.01) {
        m.faded = false;
        m.dissolve();
        m.faded = m.pending;
    } else if (takes > 0) { ride = std::move(way); rideBegan = secondsNow(); rideSecs = takes; }
    // The node belongs to where it ends as soon as it leaves, so that it can be pressed there; the way is drawn.
    at = to;
    m.went = m.dragged = true;
    m.rested = to;
    m.wake();
    m.watch();
}
void Drive::spring(double to, double fast, double least, double most) {
    const Way w = of->move.what ? of->move : SPRINGY;
    const double from = at;
    double way = to - from;
    if (!w.lasts() || (std::abs(way) < 0.01 && std::abs(fast) < 1)) { go(to, 0, nullptr); return; }
    if (std::abs(way) < 0.01) way = std::copysign(0.01, fast);
    const Clock k = clockOf(w, fast / way);
    go(to, std::min(k.secs, 10.0), [=](double t) { return std::max(std::min(from + way * k.at(t), most), least); });
}
/// Where a drag let go at `x` with some speed stops, when friction would take it to `far_`.
double Drive::restFor(double x, double fast, double far_) const {
    const double wanted = std::clamp(far_, low, high);
    double best = wanted, least = ENDLESS;
    for (const Snap &s : snaps) {
        if (s.share > 0) {
            // It says itself when a drag is let on to it from the stop beside it, on the side the drag is on.
            bool found = false;
            double beside = 0;
            for (const Snap &o : snaps)
                if ((o.at - s.at) * (x - s.at) > 0 && !(found && std::abs(beside - s.at) <= std::abs(o.at - s.at))) { found = true; beside = o.at; }
            if (found) {
                const double way = (x - beside) / (s.at - beside);
                if (way >= s.share || (way > 0 && s.speed > 0 && fast * (s.at - beside) > 0 && std::abs(fast) >= s.speed)) return std::clamp(s.at, low, high);
                continue;
            }
        }
        const double at_ = std::clamp(s.at, low, high);
        if (std::abs(at_ - wanted) < least) { least = std::abs(at_ - wanted); best = at_; }
    }
    if (every > 0) {
        const double at_ = std::clamp(std::round(wanted / every) * every, low, high);
        if (std::abs(at_ - wanted) < least) best = at_;
    }
    return best;
}
void Drive::letGo() {
    if (!dragging) return;
    dragging = false;
    const double fast = secondsNow() - when < 0.1 ? speed : 0, from = at;
    if (!glides) { spring(rest, fast, -ENDLESS, ENDLESS); return; }
    const double rate = -std::log(std::clamp(keep, 0.5, 0.9999)) * 1000;
    if (!snaps.empty() || every > 0 || from < low || from > high) {
        // Never past the limits, unless it was dragged there.
        spring(restFor(from, fast, from + fast / rate), fast, std::min(low, from), std::max(high, from));
        return;
    }
    const Slide g{from, fast, rate, low, high, bounce};
    const auto [to, takes] = slide(g, ENDLESS);
    go(to, takes, [g](double t) { return slide(g, t).first; });
}

// ---- What moves it

void Drive::input(double x, bool released) {
    if (deaf) return;
    if (released) { letGo(); return; }
    Moves &m = *of;
    if (drags()) {
        const double t = secondsNow();
        if (!dragging) {
            // Caught on its way: it goes on from there.
            base = at = inputAt(t);
            ride = nullptr;
            dragging = true;
            speed = 0;
            when = t;
            m.dragged = false;
            m.stale = true;
            m.watch();
        }
        x = base + (mirrored && source == BY_DRAG_X ? -x : x);
        const double gap = t - when;
        if (gap > 0) speed = gap < 0.1 ? mixed(speed, (x - at) / gap, 0.7) : 0;
        when = t;
    }
    at = x;
    m.wake();
}
void Drive::attach() {
    if (deaf) return;
    if (drags()) {
        if (!follow) follow = onDragged(*of->node, source == BY_DRAG_X, [this](float by, bool released) { input(by, released); });
        return;
    }
    Node *to = name ? scrollNamed(name) : scrollAround(of->node);
    on = Ref(to);
    // While there is none, the node has its own look.
    at = NAN;
    if (to) { const Point p = scrolledAlong(to); at = source == BY_SCROLL_X ? p.x : p.y; }
    of->wake();
}
void Drive::bind() {
    if (deaf) return;
    if (!bound) {
        bound = true;
        begin = secondsNow() + std::max(delay, 0.0);
        if (source == BY_TIME) { if (passes) of->went = true; return; }
        if (drags()) at = asked = rest;
        attach();
        return;
    }
    if (source == BY_TIME) return;
    if (!drags()) { attach(); return; }
    if (dragging) return;
    double fast;
    const double t = secondsNow(), here = inputAt(t, &fast);
    if (ride && t >= rideBegan + rideSecs) ride = nullptr;
    // The app kept where it came to rest, or sends it elsewhere.
    if (rest == asked) return;
    asked = rest;
    if (std::abs(rest - at) <= 0.01) return;
    at = here;
    spring(rest, fast, -ENDLESS, ENDLESS);
}
void Drive::heard() {
    if (!bound || deaf || !drags() || dragging || std::abs(rest - at) <= 0.01) return;
    asked = rest;
    spring(rest, 0, -ENDLESS, ENDLESS);
}
void Drive::halt() { if (follow) std::exchange(follow, nullptr)(); }

// ---- Scroll views, and those by the id of their node

/// Of a scroll view: its id.
struct Called : Extra {
    uint64_t id = 0;
    void gone(Node &) override { lookAgain(); }
};
static auto &called() { static auto &all = *new std::map<uint64_t, Ref>; return all; }
Node *scrollNamed(uint64_t id) {
    auto i = called().find(id);
    Node *n = i == called().end() ? nullptr : i->second.get();
    const Called *c = n && !n->leaving ? n->get<Called>() : nullptr;
    if (c && c->id == id) return n; // one in a list goes by another id with another item
    if (i != called().end() && !n) called().erase(i);
    return nullptr;
}
/// The one a drive follows may come later than the drive, change and go.
void lookAgain() {
    static bool looking;
    if (std::exchange(looking, true)) return;
    afterCommit([] {
        looking = false;
        eachMoves([](Moves &m) { if (Drive *d = m.drive.get(); d && d->bound && d->name && !d->drags() && d->source != BY_TIME) d->attach(); });
    });
}

static void scrolls(Node &scroll) {
    eachMoves([&](Moves &m) {
        Drive *d = m.drive.get();
        if (!d || !d->bound || d->drags() || d->source == BY_TIME || d->on.id != scroll.id) return;
        const Point p = scrolledAlong(&scroll);
        d->input(d->source == BY_SCROLL_X ? p.x : p.y, false);
        // At once: a scroll view on its way moves in the frame that is about to be drawn, perhaps after this part's turn.
        if (!busy()) m.step(now(), reduceMotion());
    });
}

// ---- Drags that are followed without being taken from their owner

struct Follower {
    uint64_t id;
    Ref node;
    bool across, held = false, moved = false;
    Window *in = nullptr;
    Point start;
    std::function<void(float, bool)> fn;
};
static auto &followers() { static auto &all = *new std::vector<Follower>; return all; }
static uint64_t lastFollower;
Stop onDragged(Node &n, bool across, std::function<void(float, bool)> fn) {
    const uint64_t id = ++lastFollower;
    Follower f{id, Ref(&n), across};
    f.fn = std::move(fn);
    followers().push_back(std::move(f));
    return [id] { auto &all = followers(); all.erase(std::remove_if(all.begin(), all.end(), [id](const Follower &f) { return f.id == id; }), all.end()); };
}
static bool within(const Node *n, const Node *around) {
    for (; n; n = n->outward()) if (n == around) return true;
    return false;
}
/// Whether `a` stands in front of `b`, as a dialog or the newest toast of a stack does.
static bool covers(const Node *a, const Node *b) {
    std::vector<const Node *> up, vp;
    for (; a; a = a->parent) up.push_back(a);
    for (; b; b = b->parent) vp.push_back(b);
    size_t i = up.size(), j = vp.size();
    if (!i || !j || up[i - 1] != vp[j - 1]) return false;
    while (i && j && up[i - 1] == vp[j - 1]) i--, j--;
    if (!i || !j) return false; // one is in the other
    const Node *x = up[i - 1], *y = vp[j - 1];
    // What sticks to an edge is above the rest.
    const bool px = x->pinned.x != 0 || x->pinned.y != 0, py = y->pinned.x != 0 || y->pinned.y != 0;
    if (px != py) return px;
    for (const Node *c : up[i]->children) { if (c == y) return true; if (c == x) return false; }
    return false;
}
/// Whether a press at `p` is on `n`, and nothing in front of it.
static bool pressed(const Node &n, Window &w, Point p, const Node *under) {
    if (n.window() != &w || !shownAt(n, p)) return false;
    if (under && !within(under, &n) && covers(under, &n)) return false;
    for (const Follower &o : followers()) if (const Node *other = o.node.get(); other && other != &n && covers(other, &n) && shownAt(*other, p)) return false;
    return true;
}
void pointer(Window &w, uint32_t phase, Point p, Node *under) {
    if (phase == P_DOWN) {
        for (Follower &f : followers()) { f.start = p; f.moved = false; f.in = &w; const Node *n = f.node.get(); f.held = n && pressed(*n, w, p, under); }
        return;
    }
    std::vector<uint64_t> turn;
    for (const Follower &f : followers()) if (f.held && f.in == &w) turn.push_back(f.id);
    for (uint64_t id : turn) {
        auto &all = followers();
        auto f = std::find_if(all.begin(), all.end(), [id](const Follower &f) { return f.id == id; });
        if (f == all.end()) continue;
        auto fn = f->fn;
        if (phase & (P_UP | P_CANCEL)) {
            f->held = false;
            if (f->moved) fn(0, true);
            continue;
        }
        float dx = p.x - f->start.x, dy = p.y - f->start.y;
        if (!f->moved) {
            // A press that trembles is not a drag, and one across is not this one's.
            if (std::hypot(dx, dy) < 3) continue;
            if ((std::abs(dx) > std::abs(dy)) != f->across) { f->held = false; continue; }
            f->moved = true;
            f->start = p;
            dx = dy = 0;
        }
        fn(f->across ? dx : dy, false);
    }
}

VEIN_LOAD {
    hooks().scrolled = scrolls;
    hooks().pointer = pointer;
    onFacet(413, [](uint32_t, Node *n, Reader r) {
        if (!n || !r.has()) return;
        const uint64_t low = r.u32(), id = low | uint64_t(r.u32()) << 32;
        n->ensure<Called>().id = id;
        called()[id] = Ref(n);
        lookAgain();
    });
}
}
