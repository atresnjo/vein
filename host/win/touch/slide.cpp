// Adapted from other work and changed; see THIRD_PARTY.md.
// Scroll views under a finger: they follow it, glide on when it is lifted, give at their ends and come back, and rest at
// their stops.
#include "touch.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace vein::touch {

// ---- Speed

void Speed::add(double ms, Point at) { all[count++ % 16] = {ms, at}; }
Point Speed::now(double ms) const {
    if (count < 2) return {};
    const auto &last = all[(count - 1) % 16];
    // It rested before it was lifted.
    if (ms - last.ms > 100) return {};
    auto first = last;
    for (uint32_t i = 2; i <= std::min(count, 16u); i++) {
        const auto &one = all[(count - i) % 16];
        if (last.ms - one.ms > 100) break;
        first = one;
    }
    const double gone = last.ms - first.ms;
    if (gone < 1) return {};
    const float k = float(1000 / gone);
    return {(last.at.x - first.at.x) * k, (last.at.y - first.at.y) * k};
}

// ---- What gives

/// How far something that is pulled `over` its end goes, in a view so long.
static float given(float over, float length) {
    if (length <= 0) return 0;
    const float all = std::abs(over);
    return std::copysign((1 - 1 / (all * 0.55f / length + 1)) * length, over);
}
/// And how far it is pulled when it went that far.
static float pull(float shown, float length) {
    const float all = std::min(std::abs(shown), length * 0.98f);
    return length <= 0 ? 0 : std::copysign(all * length / (0.55f * (length - all)), shown);
}
float resisted(float scale, float low, float high) {
    const float edge = std::clamp(scale, low, high);
    return scale == edge ? scale : edge * std::pow(scale / edge, 0.3f);
}

// ---- One scroll view

struct Slide {
    enum { REST, GLIDES, SPRINGS };
    struct Way { float raw = 0, was = 0, speed = 0, to = 0; int how = REST; };
    Ref view;
    Way ways[2];        // `raw` is where it is: under a finger as if nothing gave, else as it shows. `was` is where it was put
    Point began;
    bool held = false;
    float rate = 0.998f;
    double last = 0;
    Ticket ticket = 0;
};
static auto &slides() { static auto &all = *new std::map<uint64_t, Slide>; return all; }
static Slide *find(const Node *n) { auto i = n ? slides().find(n->id) : slides().end(); return i == slides().end() ? nullptr : &i->second; }

static float &part(Point &p, int i) { return i ? p.y : p.x; }
struct Ends { float low, high, length; };
static Ends endsOf(const Scrolled &s, int i) {
    const float low = -s.inset[i], length = i ? s.view.h : s.view.w;
    return {low, std::max((i ? s.content.h : s.content.w) - length + s.inset[i + 2], low), length};
}

static void forget(uint64_t id) {
    auto i = slides().find(id);
    if (i == slides().end()) return;
    stopFrames(i->second.ticket);
    slides().erase(i);
}
/// Has it follow the finger from here on.
static Slide &take(Node *n) {
    Slide *s = find(n);
    if (!s) {
        s = &slides()[n->id];
        s->view = Ref(n);
        scrollHold(n, [id = n->id] { forget(id); });
    }
    if (s->ticket) { stopFrames(s->ticket); s->ticket = 0; }
    if (s->held) return *s;
    s->held = true;
    Scrolled at = scrolled(n);
    s->began = at.at;
    for (int i : {0, 1}) {
        const Ends e = endsOf(at, i);
        const float here = part(at.at, i), edge = std::clamp(here, e.low, e.high);
        s->ways[i] = {edge + pull(here - edge, e.length), here};
    }
    return *s;
}
/// Rows before what shows were measured anew, and all of it is somewhere else.
static void drift(Slide &s, Scrolled &at) {
    for (int i : {0, 1}) if (const float by = part(at.at, i) - s.ways[i].was; by != 0) { s.ways[i].raw += by; s.ways[i].to += by; s.ways[i].was += by; }
}
static void put(Slide &s, Point p) {
    s.ways[0].was = p.x;
    s.ways[1].was = p.y;
    if (Node *n = s.view.get()) scrollPlace(n, p); // after which `s` may be gone
}

// ---- Under a finger

uint32_t panWays(Node *n) {
    const Scrolls how = scrolls(n);
    if (how.flags & SCROLL_LOCKED) return 0;
    auto [x, y] = scrollWays(n);
    return (x ? 1 : 0) | (y || how.flags & SCROLL_REFRESH ? 2 : 0);
}
Pan panFrom(Node *n, uint32_t ways) {
    Pan p;
    p.ways = ways;
    for (n = scrollAround(n); n; n = scrollAround(n->parent)) if (panWays(n) & ways) p.views.push_back(Ref(n));
    return p;
}
void panBy(Pan &p, Point by) {
    std::vector<uint64_t> moved;
    for (int i : {0, 1}) {
        float left = -part(by, i);
        if (!(p.ways & (i ? 2 : 1)) || left == 0) continue;
        // What gave comes back first.
        Slide *gives = nullptr;
        for (Ref r : p.views) {
            Node *n = r.get();
            if (!n || !(panWays(n) & (i ? 2 : 1))) continue;
            Slide &s = take(n);
            Scrolled at = scrolled(n);
            drift(s, at);
            const Ends e = endsOf(at, i);
            Slide::Way &w = s.ways[i];
            const float edge = std::clamp(w.raw, e.low, e.high), over = w.raw - edge;
            const uint32_t flags = scrolls(n).flags;
            const float before = w.raw;
            if (over != 0) {
                // On past the same end it gives more.
                if ((over > 0) == (left > 0)) { w.raw += left; left = 0; }
                else { const float back = std::copysign(std::min(std::abs(left), std::abs(over)), left); w.raw += back; left -= back; }
            }
            if (left != 0) { const float to = std::clamp(w.raw + left, e.low, e.high); left -= to - w.raw; w.raw = to; }
            if (w.raw != before) { moved.push_back(n->id); p.last = r; }
            if (left == 0) break;
            if (!gives && !(flags & SCROLL_STIFF)) gives = &s;
            // One that is pulled to refresh keeps the pull.
            if (i && left < 0 && flags & SCROLL_REFRESH) { gives = &s; break; }
        }
        if (left != 0 && gives) { gives->ways[i].raw += left; moved.push_back(gives->view.id); if (!p.last.id) p.last = gives->view; }
    }
    for (uint64_t id : moved) {
        auto i = slides().find(id);
        Node *n = i == slides().end() ? nullptr : i->second.view.get();
        if (!n) continue;
        Slide &s = i->second;
        const Scrolled at = scrolled(n);
        Point to;
        for (int k : {0, 1}) {
            const Ends e = endsOf(at, k);
            const float edge = std::clamp(s.ways[k].raw, e.low, e.high);
            part(to, k) = edge + given(s.ways[k].raw - edge, e.length);
        }
        const float over = endsOf(at, 1).low - to.y;
        const Ref after(n);
        put(s, to);
        if (Node *still = after.get(); still && scrolls(still).flags & SCROLL_REFRESH) pulled(still, std::max(over, 0.f), false);
    }
}

// ---- By itself

static void done(uint64_t id) {
    auto i = slides().find(id);
    if (i == slides().end()) return;
    Node *n = i->second.view.get();
    forget(id);
    scrollFree(n);
}
static bool step(uint64_t id, double ms) {
    auto it = slides().find(id);
    if (it == slides().end()) return false;
    Slide &s = it->second;
    Node *n = s.view.get();
    if (!n) { s.ticket = 0; forget(id); return false; }
    const float t = float(std::clamp(ms - s.last, 0.0, 50.0) / 1000);
    s.last = ms;
    Scrolled at = scrolled(n);
    drift(s, at);
    const bool stiff = scrolls(n).flags & SCROLL_STIFF;
    Point to;
    bool moves = false;
    for (int i : {0, 1}) {
        const Ends e = endsOf(at, i);
        Slide::Way &w = s.ways[i];
        if (w.how == Slide::GLIDES) {
            const float k = std::pow(s.rate, t * 1000), fall = std::log(s.rate) * 1000;
            w.raw += w.speed * (k - 1) / fall;
            w.speed *= k;
            if (const float edge = std::clamp(w.raw, e.low, e.high); edge != w.raw) {
                if (stiff) { w.raw = edge; w.how = Slide::REST; } else { w.how = Slide::SPRINGS; w.to = edge; }
            } else if (std::abs(w.speed) < 10) w.how = Slide::REST;
        } else if (w.how == Slide::SPRINGS) {
            // As fast as it can without swinging. Where it goes to stays within the ends, whatever became of them.
            w.to = std::clamp(w.to, e.low, e.high);
            const float x = w.raw - w.to, f = std::max(11.f, x != 0 && (w.speed > 0) != (x > 0) ? std::min(std::abs(w.speed / x), 40.f) : 0.f), a = w.speed + f * x, k = std::exp(-f * t);
            w.raw = w.to + (x + a * t) * k;
            w.speed = (w.speed - f * a * t) * k;
            if (std::abs(w.raw - w.to) < 0.3f && std::abs(w.speed) < 10) { w.raw = w.to; w.how = Slide::REST; }
        }
        part(to, i) = w.raw;
        moves = moves || w.how != Slide::REST;
    }
    const Ticket mine = s.ticket;
    const float over = endsOf(at, 1).low - to.y;
    const Ref after(n);
    put(s, to);
    if (Node *still = after.get(); still && scrolls(still).flags & SCROLL_REFRESH) pulled(still, std::max(over, 0.f), true);
    // Hearing of it, the app may have sent it elsewhere.
    it = slides().find(id);
    if (it == slides().end() || it->second.ticket != mine) return false;
    if (!moves) { it->second.ticket = 0; done(id); }
    return moves;
}
/// Lets it go with a speed, in points a second.
static void launch(Node *n, Point speed) {
    Slide *s = find(n);
    if (!s) return;
    const Scrolls how = scrolls(n);
    Scrolled at = scrolled(n);
    s->held = false;
    s->rate = how.slows > 0 && how.slows < 1 ? std::clamp(how.slows, 0.5f, 0.9999f) : how.snaps ? 0.99f : 0.998f;
    const float fall = -std::log(s->rate) * 1000;
    const uint32_t ways = panWays(n);
    Point aims = at.at;
    for (int i : {0, 1}) if (std::abs(part(speed, i)) > 50 && ways & (i ? 2 : 1)) part(aims, i) += part(speed, i) / fall;
    const Point rests = scrollRest(n, aims, s->began);
    bool moves = false;
    for (int i : {0, 1}) {
        const Ends e = endsOf(at, i);
        Slide::Way &w = s->ways[i];
        float fast = ways & (i ? 2 : 1) ? part(speed, i) : 0;
        if (std::abs(fast) <= 50) fast = 0;
        const float here = part(at.at, i), edge = std::clamp(here, e.low, e.high);
        w = {here, here, fast, edge, Slide::REST};
        if (here != edge) { w.how = Slide::SPRINGS; w.speed = fast * 0.5f; }
        else if (how.snaps) { Point r = rests; w.to = part(r, i); if (w.to != here) w.how = Slide::SPRINGS; }
        else if (fast) w.how = Slide::GLIDES;
        moves = moves || w.how != Slide::REST;
    }
    if (!moves) { done(n->id); return; }
    s->last = vein::now();
    if (s->ticket) stopFrames(s->ticket);
    s->ticket = frames([id = n->id](double ms) { return step(id, ms); });
}
void panEnd(Pan &p, Point speed) {
    for (Ref r : p.views) {
        Node *n = r.get();
        if (const Slide *s = find(n); !s || !s->held) continue;
        Scrolled at = scrolled(n);
        const float over = endsOf(at, 1).low - at.at.y;
        if (over > 0 && scrolls(n).flags & SCROLL_REFRESH) { pulled(n, over, true); if (!(n = r.get())) continue; }
        launch(n, r.id == p.last.id ? Point{-speed.x * (p.ways & 1 ? 1.f : 0.f), -speed.y * (p.ways & 2 ? 1.f : 0.f)} : Point{});
    }
    p = {};
}
bool halt(Node *n) {
    bool any = false;
    for (n = scrollAround(n); n; n = scrollAround(n->parent)) if (Slide *s = find(n); s && s->ticket) {
        // What only comes to rest is let go on.
        if (std::max(std::abs(s->ways[0].speed), std::abs(s->ways[1].speed)) > 40) any = true;
        take(n);
    }
    return any;
}
void settle(Node *n, const std::function<void()> &first) {
    if (!n) return;
    const Slide *s = find(n);
    const bool finger = s && s->held;
    if (!finger) take(n);
    if (first) first();
    if (finger) return; // once that is gone
    launch(n, {});
}
}
