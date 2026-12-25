// What the files of motion share. Other parts use motion.h.
#pragma once
#include "motion.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace vein::motion {

inline double mixed(double a, double b, double t) { return a + (b - a) * t; }
inline float mixedf(float a, float b, double t) { return float(a + (b - a) * t); }
D2D1_COLOR_F blend(D2D1_COLOR_F a, D2D1_COLOR_F b, double t);
/// Every part of a pose for itself, so that a turn goes through all its angles.
Pose blend(const Pose &a, const Pose &b, double t);
float blend(float a, float b, double t);
using Six = std::array<double, 6>;
Six parts(D2D1_COLOR_F c);
Six parts(const Pose &p);
Six parts(float n);

/// Something on its way between two values.
template <class T> struct Track {
    T from{}, to{};
    Clock clock;
    double began = 0; // ms, after its delay
    bool on = false;
    double left(double ms) const { return on ? began + clock.secs * 1000 - ms : 0; }
    bool done(double ms) const { return left(ms) <= 0; }
    T at(double ms) const { return done(ms) ? to : blend(from, to, clock.at((ms - began) / 1000)); }
    /// Goes from `start` to `end`. Answers whether there was a way to go, even when it takes no time.
    bool go(const T &start, const T &end, const Way &w, double ms) {
        const Six a = parts(start), b = parts(end);
        const bool there = a == b;
        if (there || !w.lasts()) { on = false; from = to = end; return !there; }
        // What it was doing goes on along the new way, as far as that points the same way.
        double speed = 0;
        const double t = (ms - began) / 1000;
        if (on && w.delay <= 0 && t > 0 && t < clock.secs) {
            const Six u = parts(from), v = parts(to);
            double dot = 0, length = 0;
            for (int i = 0; i < 6; i++) { dot += (v[i] - u[i]) * (b[i] - a[i]); length += (b[i] - a[i]) * (b[i] - a[i]); }
            const double step = std::min(t, 0.0005);
            if (length > 1e-10) speed = dot / length * (clock.at(t) - clock.at(t - step)) / step;
        }
        clock = clockOf(w, speed);
        from = start; to = end;
        began = ms + w.delay * 1000;
        on = true;
        return true;
    }
    void stop(const T &where) { on = false; from = to = where; }
};

// ---- What a clock, a scroll view or a drag moves. drive.cpp

enum { BY_TIME = 0, BY_SCROLL_X, BY_SCROLL_Y, BY_DRAG_X, BY_DRAG_Y };

/// One place of a drive's timeline; `clock` is of the way to the next.
struct Mark { double at; Pose pose; float opacity; VeinColor bg, border; Way curve; Clock clock; };
/// A place to stop at, and how far or how fast a drag has to go to be let on to it.
struct Snap { double at, share, speed; };
/// What a drive makes of a node at a moment.
struct Driven { Pose pose; float opacity = 1; D2D1_COLOR_F bg{}, border{}; };

struct Moves;
/// Times in it are in seconds, places in points.
struct Drive {
    Moves *of = nullptr;
    uint32_t source = 0, mask = 0, passes = 1, order = 0;
    double secs = 1, delay = 0, begin = 0;
    uint64_t name = 0;           // of the scroll view it follows, 0 for the one around it
    bool mirrored = false, glides = false;
    double rest = 0, keep = 0.998, low = 0, high = 0, bounce = 0, every = 0;
    std::vector<Snap> snaps;
    std::vector<Mark> marks;
    bool bound = false, dragging = false;
    bool deaf = false;           // its node leaves: it stays where it is
    double asked = 0;            // the rest it was last sent to by the app
    double at = 0;               // the input shown, or where it is going; NaN while there is none
    double base = 0, when = 0, speed = 0; // where the finger took hold; the finger
    Ref on;                      // the scroll view it follows
    std::function<double(double)> ride; // the way it glides, by seconds
    double rideBegan = 0, rideSecs = 0;
    Stop follow;

    bool take(Reader r);
    bool drags() const { return source >= BY_DRAG_X; }
    bool shows() const;
    void bind();
    void halt();
    /// Its app heard where it rests: kept elsewhere, it goes back.
    void heard();
    void attach();
    void input(double x, bool released);
    double inputAt(double t, double *speed = nullptr) const;
    /// Seconds until it rests, 0 for what never does.
    double left(double t) const;
    /// It changes by itself at `t`.
    bool runs(double t) const;
    Driven value(double x) const;
    /// Its look at `t`, with Reduce Motion as the user has it. False for a part of it that does not apply now.
    bool look(double t, bool reduced, Driven &out, bool &moves) const;
    ~Drive() { halt(); }
private:
    void go(double to, double secs, std::function<double(double)> way);
    void spring(double to, double speed, double low, double high);
    void letGo();
    double restFor(double x, double speed, double far) const;
};

// ---- The state of a node. motion.cpp

/// What it showed before, going while the new comes.
struct Fading {
    Com<ID2D1Image> image;
    Com<ID2D1Effect> thin;
    uint32_t generation = 0;
    Matrix place{};              // where it was in the parent
    Size size;
    float opacity = 1;
    Clock clock;
    double began = 0;
    bool stays = false;          // its place is the node's
    int depth = 0;               // how many pictures lie in this one
    float along = 0;             // in the frame being drawn
    double left(double ms) const { return image ? began + clock.secs * 1000 - ms : 0; }
};

struct Moves final : Decor {
    Node *node = nullptr;
    Way move, enter, exit, resizing;
    Pose start, end;
    float initial = 0, final = 0;
    bool present = false, fresh = false, pending = false, faded = false, named = false;
    std::string name;            // a shared element's
    Pose posed;                  // the pose the node had when it was last looked at

    // Where its own look is on its way
    Track<float> x, y, w, h, opacity, coming;
    Track<Pose> pose, entering;
    Track<D2D1_COLOR_F> bg, border;
    bool framed = false;         // it has `Node::drawn` in hand
    Fading old;

    // Its paint: as it was last shown, and as the app had it when that was last looked at
    D2D1_COLOR_F seenBg{}, seenBorder{};
    float seenOpacity = 1;
    bool seen = false, painting = false;
    VeinColor paintBg{}, paintBorder{};
    float paintOpacity = 1;
    VeinColor ink{};

    std::unique_ptr<Drive> drive;
    bool veils = false;          // a drive fades the overlay's backdrop, from one input to another
    double full = 0, clear = 0;

    // Who wants to hear that it settled. Any change starts a new round, and only the last one is told.
    bool asks = false, went = false, stale = false, dragged = false;
    double rested = 0, settles = 0; // where a drag came to rest; when this round is over, 0 for never

    bool leaving = false;
    std::function<void()> done;
    bool awake = false;

    Moves();
    ~Moves() override;
    void gone(Node &) override;
    void push(Draw &d, Node &n) override;
    void pop(Draw &d, Node &n) override;
    float reach(Node &) override;

    void wake();
    /// Writes where it is at `ms` into the node. True while it goes on.
    bool step(double ms, bool reduced);
    /// Milliseconds until the last of its own motion is over.
    double left(double ms) const;
    /// The same of its exit alone.
    double exitLeft(double ms) const { return std::max({0.0, entering.left(ms), coming.left(ms)}); }
    Pose poseNow(double ms) const;
    /// Its own transform, without a drive's.
    Matrix ownPlace(double ms, Size s) const;
    /// Reports once, when the last of its motion is over.
    void watch();
    /// What it shows now goes, and what it is made to show comes: once in a batch, whatever moved.
    void dissolve();
    void takeOld(const Clock &k, double delay);
    void decorates();
};

Moves *movesOf(const Node *n);
/// Gives the node a state, and has it finish after the batch.
Moves &prepare(Node &n);
void eachMoves(const std::function<void(Moves &)> &fn);
inline double secondsNow() { return now() / 1000; }
Matrix toWindowNow(const Node &n);
bool turnBack(Matrix &m);
Matrix product(const Matrix &a, const Matrix &b);
inline Point put(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }
inline Matrix byPoints(float x, float y) { return D2D1::Matrix3x2F::Translation(x, y); }
/// What goes with the clock of a motion that has a speed already.
const Way SPRINGY = {ALL, SPRING, 0.35, 0, 0, 0, 0, 0};
const Way FADE = {ALL, CURVE, 0.42, 0, 0.58, 1, 0.16, 0};
void tellBackdrop(Node &n, float share);
/// The drives that follow a scroll view look for it again after this batch.
void lookAgain();
}
