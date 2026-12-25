// Swipe actions (facet 212): a row of a list pulled aside uncovers what can be done with it.
#include "touch.h"
#include "../drop/drag.h"
#include "../motion/motion.h"
#include "../overlay/menu.h"
#include "../picture/picture.h"
#include "../text/layout.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace vein::touch {

static const float WIDE = 74; // of an action

struct Action { bool full = false; VeinColor color{}; std::string title, symbol; };
/// Those of a row, on it or on what fills it: the ones at its start, then the ones at its end.
struct Actions : Extra { std::vector<Action> all; size_t lead = 0; };
/// The actions, drawn beside the row where it was.
struct Shelf final : Decor {
    float by = 0; // how far the row is moved, to the right
    int down = -1;
    float reach(Node &) override { return std::abs(by); }
    void under(Draw &d, Node &row) override;
};
/// The row that is open or being swiped. `by` counts from the side the list starts from.
static struct {
    Ref row, scroll;
    float by = 0;
    bool busy = false, flips = false, closes = false;
    Point at;                  // where the list was
    motion::Number way;
    Ticket ticket = 0;
    std::function<void()> then;
} swipe;

static Actions *acting(Node *row, Node **on = nullptr) {
    for (Node *n = row; n; n = n->children.size() == 1 ? n->children[0] : nullptr)
        if (auto *a = n->get<Actions>(); a && !a->all.empty()) { if (on) *on = n; return a; }
    return nullptr;
}
/// How many there are on the side the row uncovers when it is moved by `by`, and which is the first.
static std::pair<size_t, size_t> side(const Actions &a, float by) { return by > 0 ? std::pair{a.lead, size_t(0)} : std::pair{a.all.size() - a.lead, a.lead}; }
/// Where action `j` of so many on the open side is, in the row's points.
static Rect placeOf(const Node &row, float shift, size_t j, size_t n) {
    const float each = std::abs(shift) / n;
    return {shift > 0 ? -shift + j * each : row.drawn.w - shift - (j + 1) * each, 0, each, row.drawn.h};
}

void Shelf::under(Draw &d, Node &row) {
    const Actions *a = acting(&row);
    if (!a || by == 0 || d.paper) return;
    const auto [n, first] = side(*a, rightToLeft(swipe.scroll.get()) ? -by : by);
    for (size_t j = 0; j < n; j++) {
        const Action &one = a->all[first + j];
        const Rect r = placeOf(row, by, j, n);
        d.dc->PushAxisAlignedClip(r.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        d.dc->FillRectangle(r.d2d(), brush(one.color));
        if (down == int(first + j)) d.dc->FillRectangle(r.d2d(), brush(D2D1::ColorF(0, 0.12f)));
        const bool both = !one.symbol.empty() && !one.title.empty() && r.h >= 44;
        const VeinColor white{0xFFFFFFFF, 0xFFFFFFFF};
        // Against the edge it is pulled from, so that it stands still while there is more room than it needs.
        const float room = std::max(r.w, WIDE), x = by > 0 ? r.x + r.w - room : r.x, mid = r.h / 2;
        if (!one.symbol.empty()) pics::drawSymbol(d, one.symbol, {x, both ? mid - 21 : mid - 12, room, 24}, 18, 400, D2D1::ColorF(D2D1::ColorF::White));
        if (both || one.symbol.empty()) {
            text::Words w;
            w.text = wide(one.title);
            w.size = 12;
            w.align = 1;
            w.lines = 1;
            text::Page page = text::set(w, room - 8, -1);
            page.draw(d, {x + 4, both ? mid + 5 : mid - page.used().h / 2}, white);
        }
        d.dc->PopAxisAlignedClip();
    }
}

static void place() {
    Node *row = swipe.row.get();
    if (!row) return;
    const float to = swipe.flips ? -swipe.by : swipe.by;
    auto *s = row->get<Shelf>();
    if (s) s->by = to;
    row->pinned.x = to;
    row->redraw();
}
static void clearRow() {
    Node *row = swipe.row.get();
    swipe.row = swipe.scroll = {};
    swipe.by = 0;
    swipe.busy = swipe.closes = false;
    if (!row) return;
    row->pinned = {};
    row->drop<Shelf>();
    row->redraw();
}
static void halted() { stopFrames(swipe.ticket); swipe.ticket = 0; swipe.then = nullptr; }
static void go(float to, std::function<void()> then) {
    halted();
    if (reduceMotion()) { swipe.by = to; place(); if (then) then(); return; }
    swipe.way.set(swipe.by);
    swipe.way.go(to, motion::comes(0.25));
    swipe.then = std::move(then);
    swipe.ticket = frames([](double ms) {
        if (!swipe.row.get()) { swipe.ticket = 0; clearRow(); return false; }
        swipe.by = float(swipe.way.at(ms));
        place();
        if (swipe.way.moves(ms)) return true;
        swipe.ticket = 0;
        if (auto then = std::exchange(swipe.then, nullptr)) then();
        return false;
    });
}
void swipeClose(bool animated) {
    if (!swipe.row.id) return;
    swipe.busy = false;
    if (animated && swipe.closes) return;
    if (animated && swipe.by != 0) { swipe.closes = true; go(0, clearRow); } else { halted(); clearRow(); }
}
static void use(size_t i) {
    Node *on = nullptr;
    if (acting(swipe.row.get(), &on)) {
        const uint32_t slot = on->slot;
        swipeClose(true);
        emit(slot, 3101, float(i));
    }
}

Node *swipes(Node *n) {
    for (; n && n->parent; n = n->parent) {
        Node *s = n->parent->parent;
        if (!isScroll(s) || s->inside() != n->parent) continue;
        // One that is held at the edge has another way to be moved.
        return acting(n) && !isSticky(*n) ? n : nullptr;
    }
    return nullptr;
}
bool opened(Node *n) { Node *row = swipe.row.get(); return row && !swipe.busy && !swipe.closes && isIn(n, row); }
void swipeBegin(Node *row) {
    if (swipe.row.id != row->id || !swipe.row.get()) {
        // The one that is open elsewhere is gone at once: there is one shelf.
        swipeClose(false);
        swipe.row = Ref(row);
        swipe.scroll = Ref(scrollAround(row));
        swipe.flips = rightToLeft(swipe.scroll.get());
        row->decorate(&row->ensure<Shelf>());
    }
    halted();
    swipe.at = scrolled(swipe.scroll.get()).at;
    swipe.busy = true;
    swipe.closes = false;
}
void swipeBy(float dx) {
    Node *row = swipe.row.get();
    const Actions *a = acting(row);
    if (!a || !swipe.busy) return;
    float by = swipe.by + (swipe.flips ? -dx : dx);
    if (!a->lead) by = std::min(by, 0.f);
    if (a->lead == a->all.size()) by = std::max(by, 0.f);
    const auto [n, first] = side(*a, by);
    const bool full = n && a->all[first].full;
    const float room = n * WIDE, past = std::abs(by) - room;
    if (past > 0 && !full) {
        // It gives less and less, whatever was pulled before.
        const float was = std::max(std::abs(swipe.by) - room, 0.f), more = std::abs(by) - std::max(std::abs(swipe.by), room);
        by = std::copysign(room + was + (more > 0 ? more * 0.3f : more), by);
    }
    swipe.by = std::clamp(by, -row->frame.w, row->frame.w);
    place();
}
void swipeEnd(float speed) {
    Node *row = swipe.row.get(), *on = nullptr;
    const Actions *a = acting(row, &on);
    if (!a) { swipeClose(false); return; }
    swipe.busy = false;
    if (swipe.flips) speed = -speed;
    const float by = swipe.by, w = row->frame.w;
    const auto [n, first] = side(*a, by);
    if (n && a->all[first].full && std::abs(by) > w * 0.55f) {
        go(std::copysign(w, by), [slot = on->slot, i = first] { emit(slot, 3101, float(i)); swipeClose(false); });
        return;
    }
    const bool open = n && by != 0 && (std::abs(by) > n * WIDE / 2 || (std::abs(speed) > 400 && (speed > 0) == (by > 0)));
    if (open) go(std::copysign(n * WIDE, by), nullptr); else swipeClose(true);
}

// ---- Presses and the touchpad

/// Which action is at a point of the window, or -1.
static int actionAt(Window &w, Point p) {
    Node *row = swipe.row.get();
    const Actions *a = acting(row);
    if (!a || swipe.busy || swipe.closes || row->window() != &w || swipe.by == 0) return -1;
    const float shift = swipe.flips ? -swipe.by : swipe.by;
    const auto [n, first] = side(*a, swipe.by);
    // Not where the list ends, or something lies on it.
    Node *there = under(w, p);
    if (!there || !isIn(there, swipe.scroll.get()) || !seenOf(*swipe.scroll.get()).contains(p)) return -1;
    p = row->local(p);
    for (size_t j = 0; j < n; j++) if (placeOf(*row, shift, j, n).contains(p)) return int(first + j);
    return -1;
}
static void press(int i) {
    Node *row = swipe.row.get();
    if (auto *s = row ? row->get<Shelf>() : nullptr; s && s->down != i) { s->down = i; row->redraw(); }
}

static struct { float across = 0, down = 0; bool swipes = false; Timer rest = 0; } pad;
static void rested() { pad.rest = 0; if (std::exchange(pad, {}).swipes) swipeEnd(0); }
/// Two fingers on a touchpad swipe a row, too.
static bool rolled(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    const int raw = GET_WHEEL_DELTA_WPARAM(wp);
    if (menu::isOpen() || touching() || (!pad.rest && raw % WHEEL_DELTA == 0)) return false;
    const float points = float(raw) / WHEEL_DELTA * 100;
    if (msg == WM_MOUSEHWHEEL) pad.across -= points; else pad.down += points;
    cancel(pad.rest);
    pad.rest = after(120, rested);
    if (!pad.swipes) {
        if (msg != WM_MOUSEHWHEEL || std::abs(pad.across) < 8 || std::abs(pad.across) < 1.5f * std::abs(pad.down)) return false;
        Node *row = swipes(under(w, w.fromScreen({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})));
        if (!row || scrollWays(scrollAround(row)).first) return false;
        pad.swipes = true;
        swipeBegin(row);
    }
    if (msg == WM_MOUSEHWHEEL) swipeBy(-points);
    result = msg == WM_MOUSEHWHEEL;
    return true;
}

static bool heard(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    static int down = -1;
    if (msg == WM_MOUSEHWHEEL || msg == WM_MOUSEWHEEL) return !(GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) && rolled(w, msg, wp, lp, result);
    if (!swipe.row.id || drag::standsIn() || (msg != WM_LBUTTONDOWN && msg != WM_LBUTTONUP && msg != WM_MOUSEMOVE && msg != WM_RBUTTONDOWN)) return false;
    if (!swipe.row.get()) { swipeClose(false); return false; }
    const Point p{GET_X_LPARAM(lp) / w.scale(), GET_Y_LPARAM(lp) / w.scale()};
    result = 0;
    if (msg == WM_MOUSEMOVE) { if (down >= 0) press(actionAt(w, p) == down ? down : -1); return down >= 0; }
    if (msg == WM_LBUTTONUP) {
        if (down < 0) return false;
        const int was = std::exchange(down, -1);
        press(-1);
        if (actionAt(w, p) == was) use(size_t(was));
        return true;
    }
    if (swipe.busy || swipe.closes || menu::isOpen()) return false;
    down = msg == WM_LBUTTONDOWN ? actionAt(w, p) : -1;
    if (down >= 0) { press(down); return true; }
    // Elsewhere it closes the row, and does nothing else in the same list. A finger on the row itself may go on swiping.
    Node *at = under(w, p);
    if (touching() && opened(at)) return false;
    const bool same = isIn(at, swipe.scroll.get());
    swipeClose(true);
    return same;
}

VEIN_LOAD {
    onFacet(212, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (swipe.row.get() && isIn(n, swipe.row.get())) swipeClose(false);
        if (!r.has()) { n->drop<Actions>(); return; }
        auto &a = n->ensure<Actions>();
        n->heeds = true;
        std::vector<Action> trail;
        a.all.clear();
        for (uint32_t left = r.u32(); left && r.at < r.end; left--) {
            const bool last = r.u32() == 1;
            Action one;
            one.color = r.color();
            one.full = r.flag();
            one.title = r.str();
            if (const size_t cut = one.title.find('|'); cut != one.title.npos) { one.symbol = one.title.substr(0, cut); one.title.erase(0, one.title.rfind('|') + 1); }
            (last ? trail : a.all).push_back(std::move(one));
        }
        a.lead = a.all.size();
        for (Action &one : trail) a.all.push_back(std::move(one));
    });
    hooks().message = heard;
    // A scroll closes it.
    hooks().scrolled = [](Node &n) {
        if (swipe.busy || swipe.scroll.id != n.id || !swipe.row.id) return;
        if (const Point at = scrolled(&n).at; at.x != swipe.at.x || at.y != swipe.at.y) { swipe.at = at; swipeClose(true); }
    };
}
}
