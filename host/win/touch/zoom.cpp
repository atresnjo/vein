// Two fingers: `View.on_pinch` and `on_turn` (facets 112, 113), and scroll views that zoom (facet 600, the service `zoom`).
// The wheel with Ctrl zooms as well, which is also what a touchpad makes of two fingers.
#include "touch.h"
#include "../overlay/menu.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace vein::touch {

enum { USER = 1, BOUNCES = 2, CENTERS = 4, GLIDES = 8 };

struct Twists : Extra { bool pinch = false, turn = false; };
struct Zooms : Extra {
    float low = 1, high = 1, asked = 0, wide = 0, due = 0;
    uint32_t flags = 0;
    bool glides = false, fresh = true, waits = false;
    // On the way to a scale: the content's points it goes between, and where in the view they are
    Ticket ticket = 0;
    float from = 1, to = 1;
    Point a, b, in;
    double began = 0;
    void stop() { stopFrames(ticket); ticket = 0; }
    void gone(Node &) override { stop(); }
    float held(float s) const { return std::clamp(s, low, high); }
};

// ---- A scroll view's scale

static float scaleOf(Node *n) { return scrolled(n).zoom; }
/// The content's point that is at `in` of the view.
static Point contentAt(Node *n, Point in) {
    const Rect &f = n->inside()->frame;
    const float s = scaleOf(n);
    return {(in.x - f.x) / s, (in.y - f.y) / s};
}
static void put(Node *n, float scale, Point of, Point in) {
    const Zooms *z = n->get<Zooms>();
    if (!z) return;
    const Zoomed to{scale, z->wide, (z->flags & CENTERS) != 0};
    scrollZoom(n, &to, of, in);
}
static void zoomTo(Node *n, float scale, Point of, Point in, bool animated) {
    Zooms *z = n->get<Zooms>();
    if (!z) return;
    z->stop();
    scale = z->held(scale);
    if (!animated || reduceMotion()) { put(n, scale, of, in); return; }
    z->from = scaleOf(n); z->to = scale;
    z->a = contentAt(n, in); z->b = of; z->in = in;
    z->began = now();
    z->ticket = frames([r = Ref(n)](double ms) {
        Node *n = r.get();
        Zooms *z = n ? n->get<Zooms>() : nullptr;
        if (!z || !z->ticket) return false;
        const float t = std::clamp(float((ms - z->began) / 300), 0.f, 1.f), k = t * t * (3 - 2 * t), s = z->from + (z->to - z->from) * k;
        // The point goes along as fast as the scale lets it, so that what is seen moves evenly.
        const float on = s > 0 ? k * z->to / s : k;
        if (t >= 1) z->ticket = 0;
        put(n, s, {z->a.x + (z->b.x - z->a.x) * on, z->a.y + (z->b.y - z->a.y) * on}, z->in);
        return t < 1;
    });
}
static Point middle(Node *n) { return {n->frame.w / 2, n->frame.h / 2}; }

static void zooming(Node *n, Reader r) {
    const bool has = r.has();
    const float low = r.f32(), high = r.f32(), to = r.f32();
    const uint32_t flags = r.u32();
    const float wide = r.f32();
    if (!has || low <= 0 || high <= low) {
        if (Zooms *z = n->get<Zooms>()) { z->stop(); n->drop<Zooms>(); scrollZoom(n, nullptr, {}, {}); }
        return;
    }
    auto &z = n->ensure<Zooms>();
    z.low = low; z.high = high; z.wide = wide; z.flags = flags;
    if (to > 0 && to != z.asked) { z.due = to; z.glides = !z.fresh && flags & GLIDES; }
    z.asked = to;
    z.fresh = false;
    if (std::exchange(z.waits, true)) return;
    // Once its content is in place.
    afterCommit([ref = Ref(n)] {
        Node *n = ref.get();
        Zooms *z = n ? n->get<Zooms>() : nullptr;
        if (!z) return;
        z->waits = false;
        const float due = std::exchange(z->due, 0.f), is = scaleOf(n);
        const Point start = contentAt(n, {}), mid = contentAt(n, middle(n));
        if (due > 0) { put(n, is, start, {}); zoomTo(n, due, mid, middle(n), z->glides); }
        else if (!z->ticket) { if (is == z->held(is)) put(n, is, start, {}); else put(n, z->held(is), mid, middle(n)); }
    });
}
/// The service: slot, what the scale goes around (0 the middle, 1 a point, 2 a rectangle), scale, x, y, w, h, animated.
static void zoomBy(uint32_t, Reader r) {
    const uint32_t slot = r.u32(), kind = r.u32();
    float scale = r.f32(), x = r.f32();
    const float y = r.f32(), w = r.f32(), h = r.f32();
    const bool animated = r.flag();
    afterCommit([=, ref = Ref(at(slot))]() mutable {
        Node *n = ref.get();
        Zooms *z = n ? n->get<Zooms>() : nullptr;
        if (!z) return;
        z->due = 0;
        if (rightToLeft(n)) x = n->inside()->frame.w - x - w;
        if (kind == 2) {
            if (w <= 0 || h <= 0) return;
            scale = std::min(n->frame.w / w, n->frame.h / h);
        }
        zoomTo(n, scale, kind ? Point{x + w / 2, y + h / 2} : contentAt(n, middle(n)), middle(n), animated);
    });
}

// ---- Two fingers

Node *twisted(Node *n) {
    for (; n; n = n->parent) {
        if (n->pinch(0, {}, 1)) return n;
        if (const Twists *t = n->get<Twists>(); t && (t->pinch || t->turn)) return n;
        if (const Zooms *z = n->get<Zooms>(); z && z->flags & USER) return n;
    }
    return nullptr;
}
static void tell(Node *n, uint32_t code, uint32_t phase, Point p, float by) {
    Bytes b;
    b.u32(phase); b.f32(p.x); b.f32(p.y); b.u32(mods()); b.f32(n->frame.w);
    emit(n->slot, code, by, b);
}
static struct {
    Ref on;
    float apart = 1, angle = 0; // at the last step
    float scale = 1, far_ = 1;  // of the scroll view when they came, and how far apart they were
    Point of;                   // the content's point between them
} two;

void twist(Node *n, uint32_t phase, Point a, Point b) {
    const float dx = b.x - a.x, dy = b.y - a.y, apart = std::max(std::hypot(dx, dy), 1.f), angle = std::atan2(dy, dx);
    const Point p = n->local({(a.x + b.x) / 2, (a.y + b.y) / 2});
    if (phase == P_DOWN) {
        two = {Ref(n), apart, angle, 1, apart, {}};
        if (Zooms *z = n->get<Zooms>()) { z->stop(); two.scale = scaleOf(n); two.of = contentAt(n, p); }
    }
    if (two.on.id != n->id) return;
    const float wider = apart / two.apart;
    float turned = (angle - two.angle) * 57.29578f;
    if (turned > 180) turned -= 360; else if (turned < -180) turned += 360;
    two.apart = apart; two.angle = angle;
    if (n->pinch(0, p, 1)) n->pinch(phase, p, wider);
    else if (const Twists *t = n->get<Twists>(); t && (t->pinch || t->turn)) {
        const bool pinch = t->pinch, turn = t->turn;
        const Ref still(n);
        if (pinch) tell(n, 7, phase, p, wider - 1);
        if (turn && still.get()) tell(n, 8, phase, p, turned);
    } else if (Zooms *z = n->get<Zooms>()) {
        const float to = two.scale * apart / two.far_;
        if (phase & (P_UP | P_CANCEL)) {
            // Past the limits it springs back around where the fingers were.
            if (const float is = scaleOf(n); is != z->held(is)) zoomTo(n, is, contentAt(n, p), p, true);
        } else put(n, z->flags & BOUNCES ? resisted(to, z->low, z->high) : z->held(to), two.of, p);
    }
    if (phase & (P_UP | P_CANCEL)) two.on = {};
}

// ---- The wheel with Ctrl

static struct { Ref on; Point at; Timer ends = 0; } turning;
static void turned() {
    turning.ends = 0;
    if (Node *n = std::exchange(turning.on, {}).get()) tell(n, 7, P_UP, n->local(turning.at), 0);
}
static bool wheeled(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    if (msg != WM_MOUSEWHEEL || !(GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) || menu::isOpen()) return false;
    const Point p = w.fromScreen({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
    Node *n = turning.on.get();
    for (Node *one = n ? nullptr : under(w, p); one && !n; one = one->parent) {
        if (one->drags(one->local(p)) == 3 && !isScroll(one)) return false; // one that does it itself, a map or a canvas
        const Twists *t = one->get<Twists>();
        const Zooms *z = one->get<Zooms>();
        if ((t && t->pinch) || (z && z->flags & USER)) n = one;
    }
    if (!n) return false;
    result = 0;
    const float factor = std::pow(1.1f, float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA);
    if (const Twists *t = n->get<Twists>(); !t || !t->pinch) {
        const Point in = n->local(p), of = contentAt(n, in);
        Zooms *z = n->get<Zooms>();
        if (!z) { turning.on = {}; return false; } // it does not hear of pinches any more
        z->stop();
        put(n, z->held(scaleOf(n) * factor), of, in);
        return true;
    }
    const bool begins = !turning.on.get();
    turning.on = Ref(n);
    turning.at = p;
    cancel(turning.ends);
    turning.ends = after(150, turned);
    const Ref still(n);
    if (begins) tell(n, 7, P_DOWN, n->local(p), 0);
    if ((n = still.get())) tell(n, 7, P_MOVE, n->local(p), factor - 1);
    return true;
}

VEIN_LOAD {
    onFacet(112, [](uint32_t, Node *n, Reader r) { if (n) n->ensure<Twists>().pinch = n->heeds = r.has(); });
    onFacet(113, [](uint32_t, Node *n, Reader r) { if (n && (n->ensure<Twists>().turn = r.has())) n->heeds = true; });
    onFacet(600, [](uint32_t, Node *n, Reader r) { if (isScroll(n)) zooming(n, r); });
    onCall("zoom", zoomBy);
    hooks().message = wheeled;
}
}
