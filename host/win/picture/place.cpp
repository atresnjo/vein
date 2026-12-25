// Where a node is seen right now, and scrolling to it (vein/place.blood). Both look when they are asked and keep nothing.
#include "../host.h"
#include <algorithm>
#include <cmath>

namespace vein::place {

/// The box around `r` once `m` moved it.
static Rect moved(const Matrix &m, Rect r) {
    float l = 0, t = 0, e = 0, b = 0;
    for (int i = 0; i < 4; i++) {
        const float x = i & 1 ? r.x + r.w : r.x, y = i & 2 ? r.y + r.h : r.y;
        const float ax = x * m._11 + y * m._21 + m._31, ay = x * m._12 + y * m._22 + m._32;
        if (!i || ax < l) l = ax;
        if (!i || ax > e) e = ax;
        if (!i || ay < t) t = ay;
        if (!i || ay > b) b = ay;
    }
    return {l, t, e - l, b - t};
}
static Rect turned(Rect r, float width) { return {width - (r.x + r.w), r.y, r.w, r.h}; }
/// The scroll view whose content `n` is, or null.
static Node *scrollWith(Node *n) { return n && isScroll(n->parent) && n->parent->inside() == n ? n->parent : nullptr; }
static void put(Bytes &b, Rect r) { b.f32(r.x); b.f32(r.y); b.f32(r.w); b.f32(r.h); }

/// What vein/place.blood reads in `Reply.placed`: where it is drawn at this moment, on the way there too.
static void look(uint32_t request, uint32_t slot, bool rtl) {
    Node *n = slot ? at(slot) : nullptr;
    Window *in = n ? n->window() : nullptr;
    if (!in) return reply(request, 1);
    Rect r{0, 0, n->drawn.w, n->drawn.h}, inScroll{};
    uint32_t has = 2;
    for (Node *p = n; p; p = p->parent) {
        r = moved(drawnAt(*p), r);
        Node *s = has & 1 ? nullptr : scrollWith(p->parent);
        if (!s) continue;
        has |= 1;
        inScroll = rightToLeft(s) ? turned(r, scrolled(s).content.w) : r;
    }
    // A panel's counts in the window it belongs to.
    Window *home = hostOf(in);
    if (!home) home = in;
    const POINT a = in->screen({r.x, r.y}), b = in->screen({r.x + r.w, r.y + r.h});
    const float dots = home->scale();
    const Rect onScreen{a.x / dots, a.y / dots, (b.x - a.x) / dots, (b.y - a.y) / dots};
    if (home != in) { const Point c = home->fromScreen(a), d = home->fromScreen(b); r = {c.x, c.y, d.x - c.x, d.y - c.y}; }
    // A window of a view has its content in a page under the toolbar.
    if (Node *view = home->root() ? home->root()->from.get() : nullptr) { const Rect page = view->inside()->frame; r.x -= page.x; r.y -= page.y; }
    if (rtl) r = turned(r, home->size().w);
    Bytes out;
    out.u32(has);
    put(out, r); put(out, inScroll); put(out, onScreen);
    reply(request, 0, out);
}

enum { TO_START, TO_CENTER, TO_END, NEAREST };
/// Where what shows, `room` long, begins for something at `at` to be at `place`; it begins at `from` now.
static float aimed(uint32_t place, float at, float size, float from, float room) {
    const float end = at + size - room;
    if (place == TO_START) return at;
    if (place == TO_CENTER) return at + (size - room) / 2;
    if (place == TO_END) return end;
    // Whole in view already, or all there is to see.
    if ((at >= from && end <= from) || (at <= from && end >= from)) return from;
    return (at < from) == (size > room) ? end : at; // the edge it is past, or its other one when it is longer than the view
}
/// Scrolls all scroll views around it, the innermost first, by where things are laid out.
static void show(Node *n, uint32_t down, uint32_t across, float margin, bool animated) {
    if (!n) return;
    Rect r{-margin, -margin, n->frame.w + 2 * margin, n->frame.h + 2 * margin};
    for (Node *p = n; p; p = p->parent) {
        r = moved(placeOf(*p), r);
        Node *s = scrollWith(p->parent);
        if (!s) continue;
        const Scrolled now = scrolled(s);
        const auto &in = now.inset;
        Point to = now.at;
        // Blood counts from the side the content starts from.
        const uint32_t side = rightToLeft(s) && across != TO_CENTER && across < NEAREST ? TO_END - across : across;
        float least = -in[0], most = now.content.w - now.view.w + in[2];
        if (most > least) to.x = std::clamp(aimed(side, r.x, r.w, now.at.x + in[0], now.view.w - in[0] - in[2]) - in[0], least, most);
        least = -in[1]; most = now.content.h - now.view.h + in[3];
        if (most > least) to.y = std::clamp(aimed(down, r.y, r.h, now.at.y + in[1], now.view.h - in[1] - in[3]) - in[1], least, most);
        if (std::abs(to.x - now.at.x) > 0.5f || std::abs(to.y - now.at.y) > 0.5f) scrollTo(s, to, animated); else to = now.at;
        // The scroll views around it go by where this one brings it.
        r.x -= to.x; r.y -= to.y;
        p = p->parent;
    }
}

VEIN_LOAD {
    onCall("place", [](uint32_t request, Reader r) {
        const uint32_t slot = r.u32();
        const bool rtl = r.flag();
        afterCommit([=] { look(request, slot, rtl); });
    });
    onCall("place.reveal", [](uint32_t request, Reader r) {
        const uint32_t slot = r.u32(), down = r.u32(), across = r.u32();
        const float margin = r.f32();
        const bool animated = r.flag();
        afterCommit([=] { show(slot ? at(slot) : nullptr, down, across, margin, animated); if (request) reply(request, 0); });
    });
}
}
