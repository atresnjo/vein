// Motion for the other parts: how a change travels, a number that moves, exits, and scroll views by their id.
// Nodes that `View.motion`, `presence`, `drive` or `shared_element` speak of move by themselves: a part calls
// `Node::setFrame`, and draws. All of it is for the main thread. Times are milliseconds of `now()`.
#pragma once
#include "../host.h"
#include <algorithm>

// motion/clock.blood: the structs below go by their address, with these layouts.
extern "C" {
void VeinClockOf(const void *way, double speed, void *clock);
double VeinClockAt(const void *clock, double secs);
double VeinShare(const void *way, double secs);
double VeinNumberAt(const void *number, double ms);
double VeinNumberSpeed(const void *number, double ms);
void VeinNumberGo(void *number, double value, const void *way, double ms);
vein::Node *VeinScrollNamed(uint64_t id); // motion/drive.blood
}

namespace vein::motion {

/// What of a node moves.
enum { FRAME = 1, COLOR = 2, OPACITY = 4, TRANSFORM = 8, ALL = 15 };
enum { LINEAR = 0, CURVE = 1, SPRING = 2 };

/// How a change travels, as `put_motion` writes it: along a curve through two points, or as a spring of `a` seconds
/// with a bounce of `b`. `secs` is the curve's alone.
struct Way {
    uint32_t what = 0, kind = LINEAR;
    double a = 0, b = 0, c = 1, d = 1, secs = 0, delay = 0;
    /// It takes time at all.
    bool lasts() const { return kind == SPRING ? a > 0 : secs > 0; }
};
inline Way readWay(Reader &r) {
    Way w;
    w.what = r.u32(); w.kind = r.u32();
    w.a = r.f32(); w.b = r.f32(); w.c = r.f32(); w.d = r.f32();
    w.secs = r.f32(); w.delay = std::max(r.f32(), 0.f);
    return w;
}
inline Way spring(double secs, double bounce = 0, double delay = 0) { return {ALL, SPRING, secs, bounce, 0, 0, 0, delay}; }
inline Way curve(double x1, double y1, double x2, double y2, double secs, double delay = 0) { return {ALL, CURVE, x1, y1, x2, y2, secs, delay}; }
/// Out fast and slowly to rest, as what Windows shows comes in; and what leaves.
inline Way comes(double secs = 0.25) { return curve(0, 0, 0, 1, secs); }
inline Way goes(double secs = 0.15) { return curve(1, 0, 1, 1, secs); }

/// How far along a motion is: 0 at its start, 1 at its end, beyond for a spring that overshoots.
struct Clock {
    bool springs = false;
    double w = 0, z = 0, v = 0;          // angular speed, damping, speed at the start in ways a second
    double a = 0, b = 0, c = 1, d = 1;   // the points of a curve
    double secs = 0;                     // until it rests
    double at(double secs) const { return VeinClockAt(this, secs); }
};
/// `speed` is what it starts with, in ways a second.
inline Clock clockOf(const Way &w, double speed = 0) { Clock k; VeinClockOf(&w, speed, &k); return k; }
/// The share of `w` that is done `secs` after it was asked for, its delay included.
inline double share(const Way &w, double secs) { return VeinShare(&w, secs); }

/// A number on its way. Sent elsewhere it goes on from where it is, with the speed it has. Draw `at(now())`, and ask
/// for frames while `moves(now())`. It does not ask for Reduce Motion: `set` it then.
class Number {
public:
    explicit Number(double value = 0) : from(value), to(value) {}
    void set(double value) { from = to = value; on = false; }
    void go(double value, const Way &way, double ms = now()) { VeinNumberGo(this, value, &way, ms); }
    double at(double ms) const { return VeinNumberAt(this, ms); }
    double goal() const { return to; }
    /// In units a second.
    double speed(double ms) const { return VeinNumberSpeed(this, ms); }
    bool moves(double ms) const { return on && ms < ends(); }
    double ends() const { return on ? began + clock.secs * 1000 : 0; }
private:
    double from, to, began = 0;
    bool on = false;
    Clock clock;
};
static_assert(sizeof(Way) == 56 && sizeof(Clock) == 72 && sizeof(Number) == 104, "motion/clock.blood reads these by their layout");

/// The exit of `n` by its presence, once Blood removed it: it moves itself, not a picture of it, takes no press, and
/// hides when it is done. Then `done` is called, once, on a frame; never when it is destroyed before. False when it has
/// no exit, and then `done` is not called. Every node does this by itself in `Node::leaves`; a kind that overrides
/// `leaves` calls this or `leaveWithin`:
///     bool leaves() override { return motion::leaveWithin(*this, [this] { release(*this); }); }
bool leave(Node &n, std::function<void()> done);
/// The same for what holds others, as an overlay does: its own exit, or else those of the nodes in it, together.
/// `done` comes after the last.
bool leaveWithin(Node &n, std::function<void()> done);
/// How many milliseconds the exit that runs in `n` or in the nodes in it still takes: to fade a shadow or a backdrop
/// along with it.
double exitLeft(Node &n);

/// Told how much of the backdrop of the overlay `n` is in should show, 0 to 1, as a drive of `n` goes (facet 412). Set
/// by the overlays.
void onBackdrop(std::function<void(Node &n, float share)> fn);
/// Whether a node comes and goes through a shader now, and so without its presence. Set by the effects.
void onPasses(std::function<bool(Node &n)> fn);

/// The scroll view or list with this id (`View.scroll_id`), or null while there is none.
inline Node *scrollNamed(uint64_t id) { return VeinScrollNamed(id); }
/// Follows a drag of `n` along x or y without taking it from who has it, as facet 15 does: how far the pointer is from
/// where the drag began, then `released`.
Stop onDragged(Node &n, bool across, std::function<void(float by, bool released)> fn);
/// The pointer as drags follow it. The core tells the mouse's; fingers and pens tell theirs. `under` is the node a
/// press meets, for P_DOWN alone.
void pointer(Window &w, uint32_t phase, Point at, Node *under);

/// Whether a point of its window is on the node where it is drawn right now, not only where it belongs.
bool shownAt(const Node &n, Point inWindow);
/// The motion the frame of `n` travels with, for what a part draws in it by its size. False when it is there at once.
bool frameWay(Node &n, Way &out);

}
