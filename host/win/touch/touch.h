// What the files of this folder share. finger.cpp hears the fingers and finds out what each is for; the others do that.
// Points are of the window unless they say otherwise, and all of it is on the main thread.
#pragma once
#include "../host.h"
#include "../blood.h"

namespace vein::touch {

// ---- slide.cpp: scroll views that a finger moves, and that go on by themselves

/// How fast a finger is, in points a second: what it did in the last tenth of one, nothing after a rest.
class Speed {
public:
    void add(double ms, Point at);
    Point now(double ms) const;
private:
    struct { double ms = 0; Point at; } all[16];
    uint32_t count = 0;
};

/// A finger on the content. What the innermost scroll view has no room for goes to those around it.
struct Pan {
    std::vector<Ref> views; // the innermost first
    uint32_t ways = 0;      // 1 sideways, 2 up and down
    Ref last;               // the one that moved last
};
/// Which ways a finger can scroll `n`, a scroll view.
uint32_t panWays(Node *n);
/// The scroll views from `n` outward that go one of `ways`.
Pan panFrom(Node *n, uint32_t ways);
/// The finger went `by`, and the content with it.
void panBy(Pan &p, Point by);
/// It let go with that speed.
void panEnd(Pan &p, Point speed);
/// Stops the scroll views around `n` that go on by themselves. True when one did.
bool halt(Node *n);
/// Goes from where it is to within its ends, or to a stop. `first` runs once it is held, which may change where they are.
void settle(Node *scroll, const std::function<void()> &first = nullptr);
/// A scale past its limits resists.
float resisted(float scale, float low, float high);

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
