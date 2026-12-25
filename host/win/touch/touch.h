// What the files of this folder share. finger.cpp hears the fingers and finds out what each is for; the others do that.
// Points are of the window unless they say otherwise, and all of it is on the main thread.
#pragma once
#include "../host.h"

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

// ---- roll.cpp

/// A node that `rolls` follows the finger, and goes on by itself.
void rollBegin(Node *n, Point at);
void rollBy(Point by);
void rollEnd(Point speed);
/// Stops what `n` is in. True when it was on its way.
bool rollHalt(Node *n);

// ---- refresh.cpp

/// How far it is pulled past its top, `let` once the finger is gone.
void pulled(Node *scroll, float by, bool let);

// ---- zoom.cpp

/// What two fingers on `n` pinch or turn, or null.
Node *twisted(Node *n);
/// The fingers are there; P_DOWN, P_MOVE, P_UP or P_CANCEL.
void twist(Node *n, uint32_t phase, Point a, Point b);

// ---- swipe.cpp

/// The row of a list `n` is in, when it has actions to swipe to.
Node *swipes(Node *n);
/// The row `n` is in is open.
bool opened(Node *n);
void swipeBegin(Node *row);
void swipeBy(float dx);
void swipeEnd(float speed);
void swipeClose(bool animated);

// ---- lift.cpp

/// The row `n` is in, when it can be dragged to another place in its list.
Node *lifts(Node *n);
/// It goes along with the press that is held, and is dropped when that ends.
bool lift(Node *row, Point p, bool finger);
void liftEnd(bool drop);

// ---- finger.cpp

/// A finger or pen is down.
bool touching();

}
