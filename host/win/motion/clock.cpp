// How motion goes over time: curves, springs, and a number that travels.
#include "motion.h"
#include <algorithm>
#include <cmath>

namespace vein::motion {

static const double TURN = 6.283185307179586;

Way readWay(Reader &r) {
    Way w;
    w.what = r.u32(); w.kind = r.u32();
    w.a = r.f32(); w.b = r.f32(); w.c = r.f32(); w.d = r.f32();
    w.secs = r.f32(); w.delay = std::max(r.f32(), 0.f);
    return w;
}

static double cubic(double a, double b, double t) { const double u = 1 - t; return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t; }
static double ease(double a, double b, double c, double d, double x) {
    double low = 0, high = 1;
    for (int i = 0; i < 24; i++) { const double mid = (low + high) / 2; (cubic(a, c, mid) < x ? low : high) = mid; }
    return cubic(b, d, (low + high) / 2);
}
/// The response of a damped spring that is let go one way from its rest, with a speed.
static double response(const Clock &k, double t) {
    const double b = k.z - k.v, f = std::sqrt(std::abs(k.w * k.w - k.z * k.z));
    if (f < 0.00001) return 1 - std::exp(-k.z * t) * (1 + b * t);
    if (k.z < k.w) return 1 - std::exp(-k.z * t) * (std::cos(f * t) + b * std::sin(f * t) / f);
    return 1 - 0.5 * ((1 + b / f) * std::exp((f - k.z) * t) + (1 - b / f) * std::exp((-f - k.z) * t));
}
/// How far from its rest it can still get after `t`.
static double strays(const Clock &k, double t) {
    const double b = k.z - k.v, f = std::sqrt(std::abs(k.w * k.w - k.z * k.z));
    if (f < 0.00001) return std::exp(-k.z * t) * (1 + std::abs(b) * t);
    if (k.z < k.w) return std::exp(-k.z * t) * std::sqrt(1 + b * b / (f * f));
    return 0.5 * (std::abs(1 + b / f) * std::exp((f - k.z) * t) + std::abs(1 - b / f) * std::exp((-f - k.z) * t));
}
double Clock::at(double t) const {
    if (t >= secs) return 1;
    if (t <= 0) return 0;
    return springs ? response(*this, t) : ease(a, b, c, d, t / secs);
}
Clock clockOf(const Way &way, double speed) {
    Clock k;
    if (way.kind == SPRING) {
        const double secs = std::max(way.a, 0.001), bounce = std::clamp(way.b, -1.0, 0.99);
        k.springs = true;
        k.w = TURN / secs;
        // No bounce is just damped enough; below 0 it is more than that.
        k.z = bounce >= 0 ? k.w * (1 - bounce) : k.w / std::max(1 + bounce, 0.01);
        k.v = speed;
        double low = 0, high = secs;
        while (strays(k, high) > 0.001 && high < 60) { low = high; high *= 2; }
        for (int i = 0; i < 20; i++) { const double mid = (low + high) / 2; (strays(k, mid) > 0.001 ? low : high) = mid; }
        k.secs = high;
        return k;
    }
    k.a = way.a; k.b = way.b; k.c = way.c; k.d = way.d; k.secs = std::max(way.secs, 0.0);
    if (speed != 0) {
        // It leaves its start in the direction it is going already.
        if (!(k.a > 0)) k.a = 0.2;
        k.b = speed * k.a * k.secs;
    }
    return k;
}
double share(const Way &w, double secs) {
    if (!w.lasts()) return secs < w.delay ? 0 : 1;
    return clockOf(w).at(secs - w.delay);
}

double Number::at(double ms) const { return moves(ms) ? from + (to - from) * clock.at((ms - began) / 1000) : to; }
double Number::speed(double ms) const {
    const double t = (ms - began) / 1000;
    if (!moves(ms) || t <= 0) return 0;
    const double step = std::min(t, 0.0005);
    return (to - from) * (clock.at(t) - clock.at(t - step)) / step;
}
void Number::go(double value, const Way &way, double ms) {
    const double here = at(ms), fast = speed(ms);
    if (here == value || !way.lasts()) { set(value); return; }
    clock = clockOf(way, way.delay > 0 ? 0 : fast / (value - here));
    from = here; to = value;
    began = ms + way.delay * 1000;
    on = true;
}
}
