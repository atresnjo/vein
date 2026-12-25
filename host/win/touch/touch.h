// What the files of this folder share. finger.cpp hears the fingers and finds out what each is for; the others do that.
// Points are of the window unless they say otherwise, and all of it is on the main thread.
#pragma once
#include "../host.h"
#include "../blood.h"

namespace vein::touch {

// ---- slide.blood: scroll views that a finger moves, and that go on by themselves

/// How fast a finger is, in points a second: what it did in the last tenth of one, nothing after a rest. Goes with finger.cpp,
/// for `Speed` of gesture.blood.
class Speed {
public:
    void add(double ms, Point at) { all[count++ % 16] = {ms, at}; }
    Point now(double ms) const {
        if (count < 2) return {};
        const auto &last = all[(count - 1) % 16];
        // It rested before it was lifted.
        if (ms - last.ms > 100) return {};
        auto first = last;
        for (uint32_t i = 2; i <= (count < 16 ? count : 16u); i++) {
            const auto &one = all[(count - i) % 16];
            if (last.ms - one.ms > 100) break;
            first = one;
        }
        const double gone = last.ms - first.ms;
        if (gone < 1) return {};
        const float k = float(1000 / gone);
        return {(last.at.x - first.at.x) * k, (last.at.y - first.at.y) * k};
    }
private:
    struct { double ms = 0; Point at; } all[16];
    uint32_t count = 0;
};

}
extern "C" {
uint32_t VeinPanWays(vein::Node *n);
void VeinPanFrom(vein::Node *n, uint32_t ways);
void VeinPanBy(vein::plain::Point by);
void VeinPanEnd(vein::plain::Point speed);
void VeinPanDrop();
void VeinPanLet(vein::Node *n);
bool VeinSlideHalt(vein::Node *n);
}
namespace vein::touch {

/// Which ways a finger can scroll `n`, a scroll view: 1 sideways, 2 up and down.
inline uint32_t panWays(Node *n) { return VeinPanWays(n); }
/// The finger of the hand is on the content from here on: the scroll views from `n` outward that go one of `ways` move with it.
/// What the innermost has no room for goes to those around it.
inline void panFrom(Node *n, uint32_t ways) { VeinPanFrom(n, ways); }
/// The finger went `by`, and the content with it.
inline void panBy(Point by) { VeinPanBy(plain::of(by)); }
/// It let go with that speed.
inline void panEnd(Point speed) { VeinPanEnd(plain::of(speed)); }
/// It pans no more, and lets go of nothing.
inline void panDrop() { VeinPanDrop(); }
/// What the finger held around `n` comes to rest.
inline void panLet(Node *n) { VeinPanLet(n); }
/// Stops the scroll views around `n` that go on by themselves. True when one did.
inline bool halt(Node *n) { return VeinSlideHalt(n); }

// ---- roll.blood

}
extern "C" {
void VeinRollBegin(vein::Node *n, vein::plain::Point at);
void VeinRollBy(vein::plain::Point by);
void VeinRollEnd(vein::plain::Point speed);
bool VeinRollHalt(vein::Node *n);
}
namespace vein::touch {

/// A node that `rolls` follows the finger, and goes on by itself.
inline void rollBegin(Node *n, Point at) { VeinRollBegin(n, plain::of(at)); }
inline void rollBy(Point by) { VeinRollBy(plain::of(by)); }
inline void rollEnd(Point speed) { VeinRollEnd(plain::of(speed)); }
/// Stops what `n` is in. True when it was on its way.
inline bool rollHalt(Node *n) { return VeinRollHalt(n); }

// ---- refresh.blood and zoom.blood

}
extern "C" {
void VeinPulled(vein::Node *scroll, float by, bool let);
vein::Node *VeinTwisted(vein::Node *n);
void VeinTwist(vein::Node *n, uint32_t phase, vein::plain::Point a, vein::plain::Point b);
}
namespace vein::touch {

/// How far it is pulled past its top, `let` once the finger is gone.
inline void pulled(Node *scroll, float by, bool let) { VeinPulled(scroll, by, let); }
/// What two fingers on `n` pinch or turn, or null.
inline Node *twisted(Node *n) { return VeinTwisted(n); }
/// The fingers are there; P_DOWN, P_MOVE, P_UP or P_CANCEL.
inline void twist(Node *n, uint32_t phase, Point a, Point b) { VeinTwist(n, phase, plain::of(a), plain::of(b)); }

// ---- swipe.blood

}
extern "C" {
vein::Node *VeinSwipes(vein::Node *n);
bool VeinSwipeOpened(vein::Node *n);
void VeinSwipeBegin(vein::Node *row);
void VeinSwipeBy(float dx);
void VeinSwipeEnd(float speed);
void VeinSwipeClose(bool animated);
}
namespace vein::touch {

/// The row of a list `n` is in, when it has actions to swipe to.
inline Node *swipes(Node *n) { return VeinSwipes(n); }
/// The row `n` is in is open.
inline bool opened(Node *n) { return VeinSwipeOpened(n); }
inline void swipeBegin(Node *row) { VeinSwipeBegin(row); }
inline void swipeBy(float dx) { VeinSwipeBy(dx); }
inline void swipeEnd(float speed) { VeinSwipeEnd(speed); }
inline void swipeClose(bool animated) { VeinSwipeClose(animated); }

// ---- lift.blood

}
extern "C" {
vein::Node *VeinLifts(vein::Node *n);
bool VeinLift(vein::Node *row, vein::plain::Point p, bool finger);
void VeinLiftEnd(bool drop);
}
namespace vein::touch {

/// The row `n` is in, when it can be dragged to another place in its list.
inline Node *lifts(Node *n) { return VeinLifts(n); }
/// It goes along with the press that is held, and is dropped when that ends.
inline bool lift(Node *row, Point p, bool finger) { return VeinLift(row, plain::of(p), finger); }
inline void liftEnd(bool drop) { VeinLiftEnd(drop); }

// ---- finger.cpp

/// A finger or pen is down.
bool touching();

}
