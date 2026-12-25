// Fingers and pens: what each of them is for. A press, a drag of what it is on, a scroll, a swiped or lifted row, a menu
// after a moment, something carried out of the window; and two of them for a pinch.
#include "touch.h"
#include "../drop/drag.h"
#include "../overlay/menu.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#pragma comment(lib, "user32.lib")

namespace vein::touch {

/// What is left out of a press: it moves this far without being a drag, a pen, which is steadier, less.
static const float SLOP = 6, PEN_SLOP = 4, STEADY = 10;

enum Phase { DOWN, MOVE, UP, LOST };
/// What the finger does. PASSED: something that asked for the mouse's messages has it, a menu. SPENT: nothing any more.
enum Does { NOTHING, PRESSES, DRAGS, SCROLLS, ROLLS, SWIPES, LIFTS, HOLDS, TWISTS, PASSED, SPENT };
struct Finger { uint32_t id, kind; Point start, at; Speed speed; };
static struct {
    Window *window = nullptr;
    std::vector<Finger> fingers;
    Does does = NOTHING;
    Ref under;
    uint32_t button = 0;
    bool pressed = false;      // the core was told of the press
    Pan pan;
    Ref twists;
    Timer rests = 0, settles = 0;
    Point rested;              // where it was when it lifted a row, or what it holds
    bool selects = false;      // it rested on a text
    bool leads = false;        // what the core tells of the pointer comes from here
} hand;

bool touching() { return !hand.fingers.empty(); }

static bool passed(UINT msg, WPARAM keys, Point p) {
    Window &w = *hand.window;
    const LPARAM at = MAKELPARAM(int(std::lround(p.x * w.scale())), int(std::lround(p.y * w.scale())));
    LRESULT result = 0;
    return hooks().message(w, msg, keys, at, result);
}
static void restless() { cancel(hand.rests); cancel(hand.settles); hand.rests = hand.settles = 0; }
static void dropPress() {
    hand.leads = true;
    if (hand.pressed) cancelPress();
    hand.pressed = hand.leads = false;
}
/// What scrolls under it goes on by itself.
static void release(Point speed) {
    panEnd(hand.pan, speed);
    if (Node *n = hand.under.get()) { Pan all = panFrom(n, 3); panEnd(all, {}); }
}
/// All of it ends without having done anything.
static void giveUp() {
    restless();
    const Does was = std::exchange(hand.does, hand.fingers.empty() ? NOTHING : SPENT);
    dropPress();
    if (was == SWIPES) swipeEnd(0);
    if (was == ROLLS) rollEnd({});
    if (was == LIFTS) liftEnd(false);
    if (was == TWISTS && hand.fingers.size() > 1) if (Node *n = hand.twists.get()) twist(n, P_CANCEL, hand.fingers[0].at, hand.fingers[1].at);
    release({});
}

// ---- After a moment

static bool isText(Node &n, Point at) { return n.types() || n.cursor(at) == 2; }
static bool hasMenu(Node *n) { for (; n; n = n->outward()) if (n->paint.flags & F_MENU) return true; return false; }
static void rested() {
    hand.rests = 0;
    if (hand.does != PRESSES || !hand.pressed) return;
    Window &w = *hand.window;
    const Point p = hand.fingers[0].at;
    Node *under = hand.under.get();
    for (Node *n = under; n; n = n->outward()) {
        if (hearsHold(*n)) return;
        const Point at = n->local(p);
        if (isText(*n, at)) {
            if (handSelects()) { hand.does = DRAGS; hand.selects = true; hand.rested = p; return; }
            if (hand.does != PRESSES) return;
        }
        if (n->carries) {
            hand.rested = p;
            // With a menu it is not said yet which of the two: it is carried once it moves.
            if (hasMenu(n)) { hand.does = HOLDS; return; }
            if (drag::lifted(w, p)) { hand.does = SPENT; hand.pressed = false; return; }
            hand.does = DRAGS;
            handDrags();
            return;
        }
        if (n == lifts(n) && lift(n, p, true)) {
            hand.rested = p;
            hand.does = LIFTS;
            pressTaken();
            return;
        }
        if (n->paint.flags & F_MENU) {
            dropPress();
            hand.does = SPENT;
            askMenu(n);
            return;
        }
    }
}

/// Whether it is a control that draws itself, which has to hear of the press to look pressed: nothing else is meant there.
static bool alone(Node *n, Point p) {
    for (; n && !isScroll(n); n = n->parent) if (n->carries || n->paint.flags & (F_TAP | F_DOUBLE | F_DRAG | F_PRESS) || isText(*n, n->local(p))) return false;
    return true;
}

// ---- What a drag is

/// Whether the press waits: something scrolls there, or it is a text, where a tap, a rest and a drag are three things.
static bool mayWait(Node *n, Point p) {
    if (swipes(n)) return true;
    for (Node *one = n; one; one = one->parent) if (isText(*one, one->local(p))) return true;
    for (Node *one = n; one; one = one->parent) if (one->rolls()) return true;
    for (n = scrollAround(n); n; n = scrollAround(n->parent)) if (panWays(n)) return true;
    return false;
}
static void decide(const Finger &f) {
    const float dx = f.at.x - f.start.x, dy = f.at.y - f.start.y;
    const uint32_t way = std::abs(dx) > std::abs(dy) ? 1 : 2;
    Node *row = way == 1 && std::abs(dx) > 1.5f * std::abs(dy) ? swipes(hand.under.get()) : nullptr;
    restless();
    for (Node *n = hand.under.get(); n; n = n->parent) {
        if (hand.pressed && !(isScroll(n) && f.kind == HAND_FINGER) && dragWays(*n, n->local(f.start)) & way) break;
        if (n == row) {
            const Ref on(row);
            hand.does = SWIPES;
            pressTaken();
            if (Node *still = on.get(); still && hand.does == SWIPES) { swipeBegin(still); swipeBy(dx); }
            return;
        }
        if (!isScroll(n) && n->rolls() & way) {
            const Ref on(n);
            hand.does = ROLLS;
            pressTaken();
            if (Node *still = on.get(); still && hand.does == ROLLS) { rollBegin(still, still->local(f.at)); rollBy({dx, dy}); }
            return;
        }
        if (!isScroll(n) || !(panWays(n) & way)) continue;
        // One that goes both ways goes where the finger does.
        const auto [x, y] = scrollWays(n);
        hand.does = SCROLLS;
        hand.pan = panFrom(n, x && y ? 3 : way);
        pressTaken();
        if (Node *typing = hand.window->focused(); typing && typing->types() && scrolls(n).dismiss) hand.window->focus(nullptr);
        if (hand.does == SCROLLS) panBy(hand.pan, {dx, dy});
        return;
    }
    if (!hand.pressed) { hand.does = SPENT; return; }
    hand.does = DRAGS;
    handDrags();
}

// ---- One finger

static void begins(const Finger &f, uint32_t button) {
    Window &w = *hand.window;
    hand.does = PRESSES;
    hand.pressed = hand.selects = false;
    hand.button = button;
    hand.pan = {};
    // Menus, overlays that close and open rows hear of it as of the mouse.
    if (passed(button ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, button ? MK_RBUTTON : MK_LBUTTON, f.at)) { hand.does = PASSED; return; }
    if (hand.fingers.empty()) return;
    Node *under = f.kind == HAND_FINGER ? underFinger(w, f.at) : vein::under(w, f.at);
    hand.under = Ref(under);
    if (!under) under = w.root();
    if (!button) {
        // One that stops a scroll view, or is on an open row, presses nothing.
        const bool rolled = rollHalt(under), stopped = halt(under) || rolled;
        if (stopped || opened(under)) return;
    }
    bool waits = !button && mayWait(under, f.at);
    for (Node *n = under; waits && n && !isScroll(n); n = n->parent) if (n->drags(n->local(f.at)) == 3) waits = false;
    hand.pressed = true;
    if (!button) hand.rests = after(lifts(under) ? 400 : 500, rested);
    if (waits && alone(under, f.at)) hand.settles = after(130, [] { hand.settles = 0; if (hand.does == PRESSES && hand.pressed) handDrags(); });
    handDown(w, f.at, under, f.kind, button, waits);
}
static void moves(Finger &f) {
    const float far_ = std::hypot(f.at.x - f.start.x, f.at.y - f.start.y);
    Window &w = *hand.window;
    switch (hand.does) {
        case PASSED: passed(WM_MOUSEMOVE, hand.button ? MK_RBUTTON : MK_LBUTTON, f.at); return;
        case PRESSES:
            if (hand.button) break;
            if (far_ > (f.kind == HAND_PEN ? PEN_SLOP : SLOP)) decide(f);
            break;
        case HOLDS:
            if (std::hypot(f.at.x - hand.rested.x, f.at.y - hand.rested.y) <= STEADY) return;
            if (drag::lifted(w, hand.rested)) { hand.does = SPENT; hand.pressed = false; return; }
            hand.does = DRAGS;
            handDrags();
            break;
        default: break;
    }
    if (hand.pressed) handMoved(w, f.at, false);
}
static void ends(Finger &f, const double ms) {
    Window &w = *hand.window;
    restless();
    const Does was = std::exchange(hand.does, NOTHING);
    const bool pressed = std::exchange(hand.pressed, false);
    const Point fast = f.speed.now(ms);
    const Ref under = hand.under;
    const uint32_t button = hand.button;
    const bool selects = std::exchange(hand.selects, false);
    const Point at = f.at;
    const bool steady = std::hypot(at.x - hand.rested.x, at.y - hand.rested.y) <= STEADY, touched = !pressed && was == PRESSES;
    if (was == PASSED) { passed(button ? WM_RBUTTONUP : WM_LBUTTONUP, 0, at); return; }
    if (was == HOLDS || (was == LIFTS && steady && hasMenu(under.get()))) {
        hand.leads = true;
        cancelPress(); // which puts the row back
        hand.leads = false;
        release({});
        if (Node *n = under.get(); n && steady) askMenu(n);
        return;
    }
    if (pressed) {
        hand.leads = true;
        handMoved(w, at, true);
        hand.leads = false;
    }
    if (was == SWIPES) swipeEnd(fast.x);
    else if (was == ROLLS) rollEnd(fast);
    else if (touched && opened(under.get())) swipeClose(true);
    // What it only stopped comes to rest.
    release(was == SCROLLS ? fast : Point{});
    // The menu of what was selected, as the right button asks for it.
    if (Node *n = under.get(); n && selects && steady) {
        handDown(w, at, n, f.kind, 1, false);
        handMoved(w, at, true);
        penHovers(nullptr, {});
    }
}

// ---- Two

static void second() {
    Node *n = twisted(hand.under.get());
    const Finger &a = hand.fingers[0], &b = hand.fingers[1];
    if (hand.does == PASSED || hand.does == LIFTS || hand.does == HOLDS || hand.button || !n) return;
    if (Node *other = underFinger(*hand.window, b.at); !other || !isIn(other, n)) return;
    restless();
    const Does was = std::exchange(hand.does, TWISTS);
    dropPress();
    if (was == SWIPES) swipeEnd(0);
    if (was == ROLLS) rollEnd({});
    release({});
    if (!(n = twisted(hand.under.get()))) { hand.does = SPENT; return; }
    hand.twists = Ref(n);
    twist(n, P_DOWN, a.at, b.at);
}
/// One of the two is lifted: the other goes on moving what zoomed.
static void oneLeft(size_t gone, double ms) {
    Node *n = hand.twists.get();
    if (n) twist(n, P_UP, hand.fingers[0].at, hand.fingers[1].at);
    if (hand.fingers.size() < 2) return; // its window closed with that
    hand.fingers.erase(hand.fingers.begin() + gone);
    hand.does = SPENT;
    n = hand.twists.get();
    hand.twists = {};
    if (!n || !isScroll(n) || !panWays(n)) return;
    Finger &f = hand.fingers[0];
    f.start = f.at;
    f.speed = {};
    f.speed.add(ms, f.at);
    hand.under = Ref(n);
    hand.does = SCROLLS;
    hand.pan = panFrom(n, 3);
}

// ---- All of them

static void contact(Window &w, uint32_t id, uint32_t kind, Phase phase, Point p, double ms, uint32_t button) {
    auto &all = hand.fingers;
    // What a finger carries out of the window goes along with it, whatever else goes on.
    if (phase == LOST) for (const Finger &f : all) if (f.id == id) p = f.at;
    if (all.empty() ? phase == DOWN : all[0].id == id) drag::finger(w, p, phase != UP && phase != LOST, phase == LOST);
    if (phase == DOWN) {
        if (!all.empty() && hand.window != &w) return;
        if (std::any_of(all.begin(), all.end(), [&](const Finger &f) { return f.id == id; })) return;
        if (all.size() > 1) return;
        hand.window = &w;
        all.push_back({id, kind, p, p, {}});
        all.back().speed.add(ms, p);
        if (all.size() == 1) { const Finger f = all[0]; begins(f, button); } else second();
        return;
    }
    size_t i = 0;
    while (i < all.size() && all[i].id != id) i++;
    if (i == all.size() || hand.window != &w) return;
    if (phase == LOST) { giveUp(); std::erase_if(all, [&](const Finger &f) { return f.id == id; }); if (all.empty()) hand.does = NOTHING; return; }
    const Point was = all[i].at;
    const bool still = was.x == p.x && was.y == p.y;
    all[i].at = p;
    if (!still || phase == MOVE) all[i].speed.add(ms, p);
    if (hand.does == TWISTS) {
        if (phase == UP) { oneLeft(i, ms); return; }
        if (Node *n = hand.twists.get()) twist(n, P_MOVE, all[0].at, all[1].at); else hand.does = SPENT;
        return;
    }
    if (i > 0) { if (phase == UP) all.erase(all.begin() + i); return; }
    if (!still) {
        Finger f = all[0];
        const Does before = hand.does;
        moves(f);
        if (hand.fingers.empty() || hand.fingers[0].id != id) return;
        if (before == SCROLLS && hand.does == SCROLLS) panBy(hand.pan, {p.x - was.x, p.y - was.y});
        else if (before == ROLLS && hand.does == ROLLS) rollBy({p.x - was.x, p.y - was.y});
        else if (before == SWIPES && hand.does == SWIPES) swipeBy(p.x - was.x);
    }
    if (phase != UP) return;
    Finger f = all[0];
    all.erase(all.begin());
    ends(f, ms);
    // A second one that did nothing goes on doing so.
    if (!hand.fingers.empty() && hand.does == NOTHING) { hand.does = SPENT; }
}

// ---- What Windows says

static bool heard(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    if (msg != WM_POINTERDOWN && msg != WM_POINTERUPDATE && msg != WM_POINTERUP && msg != WM_POINTERLEAVE && msg != WM_POINTERCAPTURECHANGED) return false;
    if (hooks().hand(w, msg, wp, lp, result)) return true;
    const uint32_t id = GET_POINTERID_WPARAM(wp);
    result = 0;
    if (msg == WM_POINTERCAPTURECHANGED) {
        if (std::any_of(hand.fingers.begin(), hand.fingers.end(), [&](const Finger &f) { return f.id == id; })) contact(w, id, 0, LOST, {}, now(), 0);
        return false;
    }
    POINTER_INFO i{};
    if (!GetPointerInfo(id, &i) || (i.pointerType != PT_TOUCH && i.pointerType != PT_PEN)) return false;
    const bool pen = i.pointerType == PT_PEN;
    const Point p = w.fromScreen(i.ptPixelLocation);
    static const double ticks = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return double(f.QuadPart); }();
    const double ms = i.PerformanceCount ? double(i.PerformanceCount) * 1000 / ticks : double(i.dwTime);
    if (msg == WM_POINTERLEAVE) { if (pen && !touching()) penHovers(nullptr, {}); return true; }
    if (msg == WM_POINTERUPDATE && !(i.pointerFlags & POINTER_FLAG_INCONTACT)) {
        if (!pen || touching()) return true;
        LRESULT ignored = 0;
        const LPARAM at = MAKELPARAM(int(std::lround(p.x * w.scale())), int(std::lround(p.y * w.scale())));
        if (!hooks().message(w, WM_MOUSEMOVE, 0, at, ignored)) penHovers(&w, p);
        return true;
    }
    uint32_t button = 0;
    if (pen && msg == WM_POINTERDOWN) { POINTER_PEN_INFO more{}; if (GetPointerPenInfo(id, &more) && more.penFlags & PEN_FLAG_BARREL) button = 1; }
    const Phase phase = i.pointerFlags & POINTER_FLAG_CANCELED ? LOST : msg == WM_POINTERDOWN ? DOWN : msg == WM_POINTERUP ? UP : MOVE;
    contact(w, id, pen ? HAND_PEN : HAND_FINGER, phase, p, ms, button);
    // Not to DefWindowProc, which would make a mouse of it.
    return true;
}

VEIN_LOAD {
    hooks().message = heard;
    // Something took the press away: a menu that opened, a window that hides.
    hooks().pointer = [](Window &, uint32_t phase, Point, Node *) {
        if (phase != P_CANCEL || hand.leads || !hand.pressed) return;
        hand.pressed = false;
        restless();
        if (hand.does == PRESSES || hand.does == DRAGS || hand.does == HOLDS || hand.does == LIFTS) hand.does = SPENT;
    };
    hooks().closing = [](Window &w) {
        if (hand.window != &w || hand.fingers.empty()) return;
        giveUp();
        hand.fingers.clear();
        hand.does = NOTHING;
    };
    // `finger down 1 100 200`, `finger move 1 100 120`, `finger up 1`: in points of the app's first window. `pen` for a pen.
    for (const char *verb : {"finger", "pen"}) onVerb(verb, [kind = *verb == 'p' ? HAND_PEN : HAND_FINGER](const std::vector<std::string> &w) {
        static Point last[10];
        if (w.size() < 3 || windows().empty()) return;
        const uint32_t n = uint32_t(std::clamp(atoi(w[2].c_str()), 0, 9));
        if (w.size() > 4) last[n] = {strtof(w[3].c_str(), nullptr), strtof(w[4].c_str(), nullptr)};
        contact(*windows()[0], 0xFFFF0000u + n, kind, w[1] == "down" ? DOWN : w[1] == "up" ? UP : MOVE, last[n], now(), 0);
    });
}
}
