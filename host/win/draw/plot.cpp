// The marks of a chart (plot/pen.blood), with Direct2D. A chart sends all its marks each time one changes; this node knows
// them again by their keys and moves them from where they are drawn: marks that glide from their old numbers to the new
// ones, marks on a scale along with it, new ones in and old ones out. It asks for frames only while something moves. It also
// measures the labels of the axes, for the chart to leave them their room. host/shared/plot.blood does the same on Apple.
#include "draw.h"
#include <array>
#include <cfloat>
#include <unordered_map>

namespace vein::art {
namespace {
enum : uint32_t { MAP_X = 1, MAP_Y = 2, MAP_Z = 4, GLIDE = 8, UNCOVER = 16, INSIDE = 32, TICKS = 64, STAYS = 128, AT_LEFT = 256, AT_RIGHT = 512, AT_TOP = 1024, AT_BOTTOM = 2048 };
enum : uint32_t { BEGIN = 16, MOVE = 17, LINE = 18, CUBIC = 20, ARC = 21, CLOSE = 22, ELLIPSE = 25, FILL = 201, FADE, STROKE, BOX, SLICE, TEXT, STOPS, HATCH, STROKE_FADE };
const uint32_t ON_LABELS = 6000;
const int MOST_STOPS = 6;
const double TAU = 6.283185307179586;

struct Move { uint32_t kind = 0; float a = 0, b = 0, c = 0, d = 0, secs = 0, delay = 0; };
struct Scale {
    uint32_t on = 0; // 1 for numbers, 2 for places in order
    double lo = 0, hi = 0;
    float a = 0, b = 0;
    bool operator==(const Scale &o) const { return on == o.on && lo == o.lo && hi == o.hi && a == o.a && b == o.b; }
};
/// Where a number is drawn: k * x + t.
struct Along {
    double k = 1, t = 0;
    bool same() const { return k == 1 && t == 0; }
    float operator()(float n) const { return float(k * n + t); }
};
/// Something on its way: how, since when, and the part of the time it takes, for marks that start one after another.
struct Way { bool on = false; Move how; double since = 0; float start = 0, run = 1; };
struct Bits { const uint8_t *at = nullptr; size_t n = 0; Reader reader() const { return {at, at + n}; } };
struct Item {
    uint64_t key = 0;
    uint32_t flags = 0;
    size_t in = 0, inLength = 0, ops = 0, length = 0; // in the arguments: how it comes in, how it looks
    Way come, go;                                     // it is fading in or being uncovered; its look is changing
    size_t from = 0, fromLength = 0;                  // in `Plot::from`: the look it changes from, unless `grows`
    bool grows = false, appears = false;
};

// ---- Time

float bezier(float x, const Move &m) {
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 24; i++) {
        const float u = 1 - t, at = 3 * u * u * t * m.a + 3 * u * t * t * m.c + t * t * t;
        if (std::abs(at - x) < 0.00001f) break;
        (at < x ? lo : hi) = t;
        t = (lo + hi) / 2;
    }
    const float u = 1 - t;
    return 3 * u * u * t * m.b + 3 * u * t * t * m.d + t * t * t;
}
/// How far a spring of a duration and a bounce has come after `s` seconds.
double spring(double s, const Move &m) {
    const double w = TAU / std::max<double>(m.a, 0.01), z = std::max(1.0 - m.b, 0.05);
    if (z >= 1) return 1 - std::exp(-w * s) * (1 + w * s);
    const double d = w * std::sqrt(1 - z * z);
    return 1 - std::exp(-z * w * s) * (std::cos(d * s) + z * w / d * std::sin(d * s));
}
double lasts(const Move &m) { return m.kind == 2 ? std::max<double>(m.a, 0.01) * 1.6 / std::max(1.0 - m.b, 0.2) : m.secs; }
/// How far along it is, 1 once it is there.
float progress(const Way &w, double now) {
    if (!w.on) return 1;
    const double all = lasts(w.how), s = now - w.since - w.how.delay;
    if (!(all > 0)) return 1;
    const double part = (s / all - w.start) / std::max<double>(w.run, 0.01);
    if (!(part > 0)) return 0;
    if (part >= 1) return 1;
    return w.how.kind == 2 ? float(spring(part * all, w.how)) : w.how.kind == 1 ? bezier(float(part), w.how) : float(part);
}
bool over(const Way &w, double now) { return !w.on || now - w.since - w.how.delay >= lasts(w.how) * (double(w.start) + w.run); }
Way begun(const Move &how, double now) { return {true, how, now, 0, 1}; }

// ---- Operations

/// The fields of an operation: x y w h are places and sizes on the scales, f other numbers, c a color, u a whole number, s
/// words. Null for no operation of these.
const char *fields(uint32_t op) {
    switch (op) {
        case BEGIN: case CLOSE: return "";
        case MOVE: case LINE: return "xy";
        case CUBIC: return "xyxyxy";
        case ARC: return "xyfffu";
        case ELLIPSE: return "xyff";
        case FILL: return "cf";
        case FADE: return "cfcfxyxy";
        case STROKE: return "cffuff";
        case BOX: return "xywhffff";
        case SLICE: return "xyffffff";
        case TEXT: return "cfxyffffffffufuucffffs";
        case STOPS: return "ufxyxyfcffcffcffcffcffcf"; // the way, its angle, two points, and `MOST_STOPS` times where, color, alpha
        case HATCH: return "cffff";                    // alpha, from line to line, width, angle
        case STROKE_FADE: return "cfcffffffuff";       // two colors and alphas, the way across the plot, width, round, dash, gap
        default: return nullptr;
    }
}
uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int s = 0; s < 32; s += 8) {
        const float x = float(a >> s & 255), y = float(b >> s & 255);
        out |= uint32_t(std::clamp(x + (y - x) * t, 0.f, 255.f) + 0.5f) << s;
    }
    return out;
}
/// The system's, or mixed with one.
bool named(VeinColor c) { return c.light >> 24 == 0 && c.dark >> 24 == 0; }
/// A color between two, as things look now where one of them is the system's.
VeinColor between(VeinColor a, VeinColor b, float t) {
    if (a.light == b.light && a.dark == b.dark) return b;
    if (named(a)) a.light = a.dark = argb(a);
    if (named(b)) b.light = b.dark = argb(b);
    const VeinColor c{mix(a.light, b.light, t), mix(a.dark, b.dark, t)};
    return named(c) ? VeinColor{0, 0} : c; // what is left of a color without its alpha would be a name
}
float num(Reader &r) { const float f = r.f32(); return std::isfinite(f) ? f : 0; }
double wide64(Reader &r) { double d; uint64_t n = r.u32(); n |= uint64_t(r.u32()) << 32; memcpy(&d, &n, 8); return d; }
uint64_t long64(Reader &r) { const uint64_t n = r.u32(); return n | uint64_t(r.u32()) << 32; }

/// The look `t` of the way from `a` to `b`; false when they are not of the same shape.
bool blend(Bits a, Bits b, float t, std::string &out) {
    Reader p = a.reader(), q = b.reader();
    Bytes to;
    to.b.reserve(b.n);
    while (q.at < q.end) {
        const uint32_t op = q.u32();
        if (p.at >= p.end || p.u32() != op) return false;
        const char *spec = fields(op);
        if (!spec) return false;
        to.u32(op);
        for (const char *f = spec; *f; f++) switch (*f) {
            case 'c': { const VeinColor x = p.color(), y = q.color(), c = between(x, y, t); to.u32(c.light); to.u32(c.dark); break; }
            case 'u': p.u32(); to.u32(q.u32()); break;
            case 's': p.str(); to.str(q.str()); break;
            default: { const float x = p.f32(), y = q.f32(); to.f32(x + (y - x) * t); }
        }
    }
    if (p.at < p.end) return false;
    out = std::move(to.b);
    return true;
}
/// Appends a look with its places moved: those that `x` and `y` would draw where these are. Answers how much it added.
size_t moved(Bits a, const Along &x, const Along &y, std::string &out) {
    const size_t before = out.size();
    if (x.same() && y.same()) { out.append(reinterpret_cast<const char *>(a.at), a.n); return a.n; }
    Reader r = a.reader();
    Bytes to;
    to.b.reserve(a.n);
    while (r.at < r.end) {
        const uint32_t op = r.u32();
        const char *spec = fields(op);
        if (!spec) break;
        to.u32(op);
        for (const char *f = spec; *f; f++) switch (*f) {
            case 'x': to.f32(float((r.f32() - x.t) / x.k)); break;
            case 'y': to.f32(float((r.f32() - y.t) / y.k)); break;
            case 'w': to.f32(float(r.f32() / x.k)); break;
            case 'h': to.f32(float(r.f32() / y.k)); break;
            case 'c': to.u32(r.u32()); to.u32(r.u32()); break;
            case 's': to.str(r.str()); break;
            default: to.u32(r.u32());
        }
    }
    out += to.b;
    return out.size() - before;
}

// ---- Shapes

/// An arc around a point `far` out at `at` from the middle; angles are from 12 o'clock, clockwise.
void corner(Trace &p, double cx, double cy, double out, double at, double r, double from, double sweep) {
    const double x = cx + std::sin(at) * out, y = cy - std::cos(at) * out;
    if (r > 0) p.arc(float(x), float(y), float(r), float(from - TAU / 4), float(from + sweep - TAU / 4), sweep < 0);
    else p.line(float(x), float(y));
}
/// A slice as d3's `arc` has it: gaps as wide at the hole as at the rim, and corners that fit.
void slice(Trace &p, const float *f) {
    const double cx = f[0], cy = f[1], quarter = TAU / 4;
    const double r0 = std::max(std::min(f[2], f[3]), 0.f), r1 = std::max(f[2], f[3]), lo = std::min(f[4], f[5]), hi = std::max(f[4], f[5]), span = hi - lo;
    if (r1 <= 0.001 || span < 0.0001) return;
    if (span >= TAU - 0.0001) {
        p.move(float(cx + r1), float(cy));
        p.arc(float(cx), float(cy), float(r1), 0, float(TAU), false);
        p.close();
        if (r0 > 0) {
            p.move(float(cx + r0), float(cy));
            p.arc(float(cx), float(cy), float(r0), 0, float(-TAU), true);
            p.close();
        }
        return;
    }
    const double half = std::sin(span / 2), h = r1 * std::sin(std::clamp<double>(f[6], 0, TAU / 2) / 2);
    const bool narrow = span < TAU / 2;
    if (narrow && r1 * half <= h) return;
    const double rc = std::max(std::min({double(f[7]), (r1 - r0) / 2, (r1 - h) / 2}), 0.0);
    const double rc1 = narrow ? std::max(std::min(rc, (r1 * half - h) / (1 + half)), 0.0) : rc, d1 = r1 - rc1;
    const double oa = d1 > 0 ? std::min(std::asin(std::min((h + rc1) / d1, 1.0)), span / 2) : 0;
    double r = r0, ia = 0, rc0 = 0;
    if (h > 0) {
        const double meet = narrow ? h / half : 0;
        if (meet >= r1) { r = r1; ia = span / 2; }
        else if (narrow && meet > r0) { r = meet; ia = span / 2; }
        else { r = std::max(r0, h); ia = std::asin(std::min(h / r, 1.0)); }
    }
    double d0 = r;
    if (rc > 0 && r0 > h && r == r0) {
        rc0 = narrow && half < 1 ? std::max(std::min(rc, (r0 * half - h) / (1 - half)), 0.0) : rc;
        d0 = r0 + rc0;
        ia = std::min(std::asin(std::min((h + rc0) / d0, 1.0)), span / 2);
    }
    Trace one;
    corner(one, cx, cy, d1, lo + oa, rc1, lo - quarter, quarter + oa);
    if (span > 2 * oa) one.arc(float(cx), float(cy), float(r1), float(lo + oa - quarter), float(hi - oa - quarter), false);
    corner(one, cx, cy, d1, hi - oa, rc1, hi - oa, quarter + oa);
    corner(one, cx, cy, d0, hi - ia, rc0, hi + quarter, quarter - ia);
    if (d0 - rc0 > 0 && span > 2 * ia) one.arc(float(cx), float(cy), float(d0 - rc0), float(hi - ia - quarter), float(lo + ia - quarter), true);
    corner(one, cx, cy, d0, lo + ia, rc0, lo + ia + TAU / 2, quarter - ia);
    one.close();
    p.add(one);
}

// ---- Drawing

/// How marks are drawn now.
struct Posed { Along x, y; uint32_t flags = 0; Rect plot; float alpha = 1; };

/// The fields of words, in their order.
struct Words {
    VeinColor color, back;
    float alpha, x, y, ax, ay, xLow, xHigh, yLow, yHigh, maxW, maxH, size, backAlpha, radius, padX, padY;
    uint32_t fits, weight, mono;
    std::string_view text;
    explicit Words(Reader &r) {
        color = r.color(); alpha = num(r);
        for (float *f : {&x, &y, &ax, &ay, &xLow, &xHigh, &yLow, &yHigh, &maxW, &maxH}) *f = num(r);
        fits = r.u32(); size = num(r); weight = r.u32(); mono = r.u32();
        back = r.color();
        for (float *f : {&backAlpha, &radius, &padX, &padY}) *f = num(r);
        text = r.str();
    }
    /// Where they are, for a point on the scales; false when they have no room.
    bool place(const Along &mx, const Along &my, Said &said, Rect &to) const {
        if (text.empty() || !(size > 0)) return false;
        said = say(text, size, weight, mono != 0);
        if (!said.layout || (maxH > 0 && said.height > maxH + 0.5f) || (fits && maxW > 0 && said.width > maxW + 0.5f)) return false;
        if (maxW > 0 && said.width > maxW) said = say(text, size, weight, mono != 0, maxW);
        if (!said.layout) return false;
        to.w = said.width + 2 * padX; to.h = said.height + 2 * padY;
        to.x = mx(x) - ax * to.w; to.y = my(y) - ay * to.h;
        if (xHigh > xLow) to.x = std::max(std::min(to.x, xHigh - to.w), xLow);
        if (yHigh > yLow) to.y = std::max(std::min(to.y, yHigh - to.h), yLow);
        return true;
    }
};

/// Keeps what follows inside a rectangle, however the node is turned.
class Within {
public:
    Within(ID2D1DeviceContext *dc, Rect r) : dc(dc) {
        Matrix m;
        dc->GetTransform(&m);
        layer = (m._12 != 0 || m._21 != 0) && (m._11 != 0 || m._22 != 0);
        Com<ID2D1RectangleGeometry> g;
        if (layer && FAILED(gfx().d2dFactory->CreateRectangleGeometry(r.d2d(), &g))) layer = false;
        if (layer) dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), g.Get()), nullptr);
        else dc->PushAxisAlignedClip(r.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }
    ~Within() { if (layer) dc->PopLayer(); else dc->PopAxisAlignedClip(); }
    Within(const Within &) = delete;
private:
    ID2D1DeviceContext *dc;
    bool layer;
};

/// Shapes in the order they are drawn in, kept while no mark moves.
struct Shapes {
    std::vector<Com<ID2D1Geometry>> all;
    size_t next = 0;
    bool keeps = false;
};

class Hand {
public:
    Hand(ID2D1DeviceContext *dc, Shapes &kept) : dc(dc), kept(kept) {}
    void draw(Bits ops, const Posed &pose, Rect bounds);
private:
    ID2D1DeviceContext *dc;
    Shapes &kept;
    Trace path;
    Com<ID2D1Geometry> now; // of `path`, once it was asked for

    static D2D1_COLOR_F ink(VeinColor c, float alpha) { D2D1_COLOR_F out = color(c); out.a *= std::clamp(alpha, 0.f, 1.f); return out; }
    /// Whoever may need it asks for it, whether or not its color shows now: they are kept by their order.
    ID2D1Geometry *shape() {
        if (now) return now.Get();
        if (kept.keeps && kept.next < kept.all.size()) now = kept.all[kept.next++];
        else { now = path.shape(); if (kept.keeps) { kept.all.push_back(now); kept.next++; } }
        return now.Get();
    }
    static Line lineOf(float width, bool round, float dash, float gap) {
        Line l;
        l.width = width;
        l.cap = l.join = round ? 1 : 0;
        if (dash > 0) l.dash = {dash, gap > 0 ? gap : dash};
        return l;
    }
    /// Colors along a way: 0 from the point f[1], f[2] to f[3], f[4], 1 at the angle f[0] across the shape as CSS has it, 2
    /// out from the point halfway between the two to them, 3 out from the shape's middle to its corners.
    Com<ID2D1Brush> shade(uint32_t how, const float *f, const std::vector<Stop> &stops, ID2D1Geometry *g) {
        const Point a{f[1], f[2]}, b{f[3], f[4]};
        if (how == 0) return linear(dc, stops, a, b);
        if (how == 2) return radial(dc, stops, {(a.x + b.x) / 2, (a.y + b.y) / 2}, std::hypot(b.x - a.x, b.y - a.y) / 2);
        const Rect in = boundsOf(g);
        const Point mid{in.x + in.w / 2, in.y + in.h / 2};
        if (how >= 3) return radial(dc, stops, mid, std::hypot(in.w, in.h) / 2);
        const float turn = f[0] * PI_ / 180, dx = std::sin(turn), dy = -std::cos(turn), out = (std::abs(in.w * dx) + std::abs(in.h * dy)) / 2;
        return linear(dc, stops, {mid.x - dx * out, mid.y - dy * out}, {mid.x + dx * out, mid.y + dy * out});
    }
    /// Lines across, on a page that is turned; they lie the same way under every mark.
    void hatch(D2D1_COLOR_F c, float step, float width, float angle, Rect bounds) {
        if (step < 0.5f || !(width > 0)) return;
        ID2D1Geometry *g = shape();
        if (!g || c.a <= 0) return;
        if (width >= step) { dc->FillGeometry(g, brush(c)); return; }
        Rect in = boundsOf(g);
        const float right = std::min(in.x + in.w, bounds.x + bounds.w), bottom = std::min(in.y + in.h, bounds.y + bounds.h);
        in.x = std::max(in.x, bounds.x); in.y = std::max(in.y, bounds.y);
        in.w = right - in.x; in.h = bottom - in.y;
        if (!(in.w > 0) || !(in.h > 0)) return;
        const float a = angle * PI_ / 180, cs = std::cos(a), sn = std::sin(a);
        const Matrix turn = D2D1::Matrix3x2F(cs, sn, -sn, cs, 0, 0);
        const Rect page = boxed(D2D1::Matrix3x2F(cs, -sn, sn, cs, 0, 0), in);
        Matrix was;
        dc->GetTransform(&was);
        dc->PushLayer(D2D1::LayerParameters1(in.d2d(), g), nullptr);
        dc->SetTransform(times(turn, was));
        for (double y = std::floor(page.y / step) * double(step); y <= page.y + page.h + step; y += step)
            dc->DrawLine({page.x - 1, float(y)}, {page.x + page.w + 1, float(y)}, brush(c), width);
        dc->SetTransform(was);
        dc->PopLayer();
    }
    void words(const Words &w, const Posed &pose) {
        const float alpha = w.alpha * pose.alpha, back = w.backAlpha * pose.alpha;
        if (!(alpha > 0.003f)) return;
        Said said;
        Rect to;
        if (!w.place(pose.x, pose.y, said, to)) return;
        if (back > 0) {
            const float r = std::clamp(w.radius, 0.f, std::min(to.w, to.h) / 2);
            dc->FillRoundedRectangle({to.d2d(), r, r}, brush(ink(w.back, back)));
        }
        drawSaid(dc, said, {to.x + w.padX, to.y + w.padY}, ink(w.color, alpha));
    }
};
/// Whether a tick is outside the plot.
bool outside(const Posed &pose, float x, float y) {
    const Rect &p = pose.plot;
    return pose.flags & TICKS && ((pose.flags & MAP_X && (x < p.x - 3 || x > p.x + p.w + 3)) || (pose.flags & (MAP_Y | MAP_Z) && (y < p.y - 3 || y > p.y + p.h + 3)));
}
void Hand::draw(Bits ops, const Posed &pose, Rect bounds) {
    Reader r = ops.reader();
    bool hidden = false;
    path.clear(); now.Reset();
    while (r.at + 4 <= r.end) {
        const uint32_t op = r.u32();
        if (op == TEXT) { const Words w(r); if (!outside(pose, pose.x(w.x), pose.y(w.y))) words(w, pose); continue; }
        const char *spec = fields(op);
        if (!spec) break;
        float f[20] = {};
        VeinColor c[MOST_STOPS] = {};
        uint32_t u = 0;
        int n = 0, m = 0;
        for (const char *k = spec; *k; k++) {
            if (*k == 'c') { c[m++] = r.color(); continue; }
            if (*k == 'u') { u = r.u32(); continue; }
            const float v = num(r);
            f[n++] = *k == 'x' ? pose.x(v) : *k == 'y' ? pose.y(v) : *k == 'w' ? float(pose.x.k * v) : *k == 'h' ? float(pose.y.k * v) : v;
        }
        if (op < FILL || op == BOX || op == SLICE) now.Reset();
        switch (op) {
            case BEGIN: path.clear(); continue;
            case MOVE: hidden = outside(pose, f[0], f[1]); if (!hidden) path.move(f[0], f[1]); continue;
            case LINE: if (!hidden) path.line(f[0], f[1]); continue;
            case CUBIC: path.cubic(f[0], f[1], f[2], f[3], f[4], f[5]); continue;
            case ARC: path.arc(f[0], f[1], f[2], f[3], f[4], u != 0); continue;
            case CLOSE: path.close(); continue;
            case ELLIPSE: if (f[2] > 0 && f[3] > 0) path.ellipse(f[0], f[1], f[2], f[3]); continue;
            case BOX: if (std::abs(f[2]) > 0.01f && std::abs(f[3]) > 0.01f) path.round({f[0], f[1], f[2], f[3]}, f + 4); continue;
            case SLICE: slice(path, f); continue;
        }
        if (path.empty()) continue;
        if (op == FILL) {
            const D2D1_COLOR_F one = ink(c[0], f[0] * pose.alpha);
            if (ID2D1Geometry *g = shape(); g && one.a > 0) dc->FillGeometry(g, brush(one));
        } else if (op == STROKE) {
            const D2D1_COLOR_F one = ink(c[0], f[0] * pose.alpha);
            if (f[1] > 0) if (ID2D1Geometry *g = shape(); g && one.a > 0) dc->DrawGeometry(g, brush(one), f[1], styleOf(lineOf(f[1], u != 0, f[2], f[3])).Get());
        } else if (op == HATCH) hatch(ink(c[0], f[0] * pose.alpha), f[1], f[2], f[3], bounds);
        else {
            if (op == STROKE_FADE && !(f[6] > 0)) continue;
            std::vector<Stop> stops;
            float along[5] = {f[0], f[1], f[2], f[3], f[4]};
            if (op == STOPS) for (int i = 0; i < MOST_STOPS; i++) stops.push_back({ink(c[i], f[6 + 2 * i] * pose.alpha), std::clamp(f[5 + 2 * i], 0.f, 1.f)});
            else {
                stops = {{ink(c[0], f[0] * pose.alpha), 0}, {ink(c[1], f[1] * pose.alpha), 1}};
                for (int i = 1; i < 5; i++) along[i] = f[i + 1];
            }
            ID2D1Geometry *g = shape();
            auto b = g ? shade(op == STOPS ? u : 0, along, stops, g) : nullptr;
            if (!b) continue;
            if (op == STROKE_FADE) dc->DrawGeometry(g, b.Get(), f[6], styleOf(lineOf(f[6], u != 0, f[7], f[8])).Get());
            else dc->FillGeometry(g, b.Get());
        }
    }
}

/// Around things; nothing at first.
struct Around {
    float left = FLT_MAX, top = FLT_MAX, right = -FLT_MAX, bottom = -FLT_MAX;
    void add(Rect r) { left = std::min(left, r.x); top = std::min(top, r.y); right = std::max(right, r.x + r.w); bottom = std::max(bottom, r.y + r.h); }
    bool none() const { return right < left; }
};
/// Around the words and lines of a look, and how tall the tallest word is.
Around reached(Bits ops, float &tall) {
    Around all;
    Reader r = ops.reader();
    while (r.at + 4 <= r.end) {
        const uint32_t op = r.u32();
        const char *spec = fields(op);
        if (!spec) break;
        if (op == TEXT) {
            Said said;
            Rect to;
            if (Words(r).place({}, {}, said, to)) { tall = std::max(tall, to.h); all.add(to); }
        } else if (op == MOVE || op == LINE) { const float x = num(r), y = num(r); all.add({x, y, 0, 0}); } // its tick
        else for (const char *f = spec; *f; f++) r.at += *f == 'c' ? 8 : 4;
    }
    return all;
}

// ---- The node

Move moveOf(Reader &r) { Move m; m.kind = r.u32(); for (float *f : {&m.a, &m.b, &m.c, &m.d, &m.secs, &m.delay}) *f = num(r); return m; }
Scale scaleOf(Reader &r) { Scale s; s.on = r.u32(); s.lo = wide64(r); s.hi = wide64(r); s.a = num(r); s.b = num(r); return s; }
/// Which charts came in before, and at which turn, for those that do it once.
std::unordered_map<uint64_t, uint32_t> &came() { static auto &all = *new std::unordered_map<uint64_t, uint32_t>; return all; }

class Plot final : public Node {
public:
    ~Plot() override { stop(); }
    void gone() override { stop(); }
    bool hits(Point) override { return false; }
    void args(Reader r) override { take(std::string(reinterpret_cast<const char *>(r.at), r.at ? size_t(r.end - r.at) : 0)); }

    /// The marks as they are at `time`.
    void draw(Draw &d) override {
        if (!shown) return;
        const Rect bounds{0, 0, drawn.w, drawn.h};
        // On paper everything has arrived.
        const double at = d.paper ? DBL_MAX : time;
        kept.keeps = !ticket;
        kept.next = 0;
        const Along x = map(0, at), y = map(1, at), z = map(2, at);
        Within all(d.dc, bounds);
        Hand hand(d.dc, kept);
        if (!d.paper) for (const Item &i : leaving) one(d, hand, i, left, left, false, at, x, y, z);
        for (const Item &i : items) one(d, hand, i, given, from, true, at, x, y, z);
    }

private:
    std::string given, left;          // what came last, and the bytes marks that leave are drawn from
    std::string from, scratch;        // looks that marks move from; one that is on its way
    std::vector<Item> items, leaving; // the bytes of the second are in `left`
    Size size;
    Rect plot;
    uint64_t chart = 0;
    uint32_t turn = 0, hovered = 0, asked = 0;
    bool shown = false;
    std::array<Scale, 3> scale;
    double lo[3] = {}, hi[3] = {};    // the ends the scales glide from
    Way glide;
    double time = 0;                  // of what is drawn, in seconds: the same for all parts of a window
    Ticket ticket = 0;
    Shapes kept;

    void stop() { if (ticket) stopFrames(std::exchange(ticket, 0)); }
    static Bits bits(const std::string &s, size_t at, size_t n) { return {reinterpret_cast<const uint8_t *>(s.data()) + at, n}; }

    /// The ends a scale shows now: a glide moves them, as d3 does, so ticks and marks go to their places along it.
    std::pair<double, double> ends(int i, double now) const {
        const Scale &s = scale[i];
        const double rest = glide.on && s.on == 1 ? 1.0 - progress(glide, now) : 0;
        return {s.lo + (lo[i] - s.lo) * rest, s.hi + (hi[i] - s.hi) * rest};
    }
    /// From where the marks were sent for to where they show.
    Along map(int i, double now) const {
        const Scale &s = scale[i];
        const auto [low, high] = ends(i, now);
        if (s.on != 1 || (low == s.lo && high == s.hi) || !(high > low)) return {};
        const double k = (s.hi - s.lo) / (high - low);
        return {k, s.a + (s.lo - low) / (high - low) * (double(s.b) - s.a) - s.a * k};
    }
    /// How an item looks now, in `scratch` when it is on its way.
    Bits look(const Item &i, const std::string &args, const std::string &from, double now) {
        const Bits to = bits(args, i.ops, i.length);
        if (!i.go.on) return to;
        const float t = progress(i.go, now);
        return blend(i.grows ? bits(args, i.in, i.inLength) : bits(from, i.from, i.fromLength), to, t, scratch) ? bits(scratch, 0, scratch.size()) : to;
    }
    void one(Draw &d, Hand &hand, const Item &i, const std::string &args, const std::string &from, bool stays, double at, const Along &x, const Along &y, const Along &z) {
        const float come = progress(i.come, at);
        const bool uncovers = stays && i.flags & UNCOVER && i.appears;
        const float alpha = !stays && i.come.on ? 1 - come : uncovers ? 1 : come;
        if (!(alpha > 0.003f) || (uncovers && come <= 0)) return;
        std::optional<Within> part, inside;
        // Room for what a line's ends and dots reach past the plot.
        if (uncovers && come < 1) {
            const float wide = (plot.w + 16) * come;
            part.emplace(d.dc, Rect{scale[0].a > scale[0].b ? plot.x + plot.w + 8 - wide : plot.x - 8, -1000, wide, size.h + 2000});
        }
        if (i.flags & INSIDE) inside.emplace(d.dc, Rect{plot.x - 6, plot.y - 6, plot.w + 12, plot.h + 12});
        Posed pose;
        if (i.flags & MAP_X) pose.x = x;
        if (i.flags & MAP_Y) pose.y = y; else if (i.flags & MAP_Z) pose.y = z;
        pose.flags = i.flags; pose.plot = plot; pose.alpha = std::min(alpha, 1.f);
        hand.draw(look(i, args, from, at), pose, {0, 0, drawn.w, drawn.h});
    }

    /// Tells the chart how far the labels of its axes reach past the plot, and how tall they are; not while Blood waits.
    void measure(uint32_t ask) {
        float most[4] = {}, tall = 0;
        for (const Item &i : items) {
            if (!(i.flags & (AT_LEFT | AT_TOP | AT_RIGHT | AT_BOTTOM))) continue;
            const Around r = reached(bits(given, i.ops, i.length), tall);
            if (r.none()) continue;
            if (i.flags & AT_LEFT) most[0] = std::max(most[0], plot.x - r.left);
            if (i.flags & AT_TOP) most[1] = std::max(most[1], plot.y - r.top);
            if (i.flags & AT_RIGHT) most[2] = std::max(most[2], r.right - plot.x - plot.w);
            if (i.flags & AT_BOTTOM) most[3] = std::max(most[3], r.bottom - plot.y - plot.h);
        }
        Bytes b;
        b.u32(ask);
        for (float m : most) b.f32(m);
        b.f32(tall);
        post([ref = Ref(this), chart = chart, body = std::move(b.b)] {
            auto *p = static_cast<Plot *>(ref.get());
            if (p && p->chart == chart) emit(p->slot, ON_LABELS, 0, body);
        });
    }

    bool moving() const {
        if (!over(glide, time)) return true;
        for (auto *list : {&items, &leaving}) for (const Item &i : *list) if (!over(i.go, time) || !over(i.come, time)) return true;
        return false;
    }
    /// Forgets the ways that came to their end, so that nothing is mixed any more.
    void rest() {
        for (Item &i : items) i.go.on = i.come.on = false;
        leaving.clear(); left.clear(); from.clear();
        glide.on = false;
    }
    void pace() {
        kept.all.clear();
        if (!moving()) { stop(); rest(); return; }
        if (!ticket) ticket = frames([this](double ms) {
            time = ms / 1000;
            const bool on = moving();
            if (!on) { ticket = 0; rest(); kept.all.clear(); }
            // One that is not seen, as far down a page, is drawn once its marks are at rest.
            const Rect r = seenOf(*this);
            if (!on || (r.w > 0 && r.h > 0)) redraw();
            return on;
        });
    }

    void take(std::string next) {
        Reader in = bits(next, 0, next.size()).reader();
        const uint8_t *begin = in.at;
        const double now = vein::now() / 1000;
        const bool still = reduceMotion();
        const uint64_t chart = long64(in);
        const uint32_t turn = in.u32(), how = in.u32();
        Size size;
        Rect plot;
        for (float *f : {&size.w, &size.h, &plot.x, &plot.y, &plot.w, &plot.h}) *f = num(in);
        const uint32_t hovered = in.u32();
        const Move appear = moveOf(in), update = moveOf(in), hover = moveOf(in);
        std::array<Scale, 3> scale;
        for (Scale &s : scale) s = scaleOf(in);
        const uint32_t ask = in.u32();
        if (!(size.w > 0) || !(size.h > 0)) return;

        // Another chart in the same place is not new numbers of this one.
        const bool first = !shown || chart != this->chart || turn != this->turn;
        const bool resized = shown && (size.w != this->size.w || size.h != this->size.h);
        bool comes = first && how & 2 && !still;
        if (comes && how & 1) {
            const auto [at, fresh] = came().try_emplace(chart, turn);
            comes = fresh || at->second != turn;
            at->second = turn;
        }
        const bool moves = !first && !resized && !still;

        // The scales: what they show now is what they glide from, and `back` has where a point of the new ones was on the old
        // ones, which looks to move from are put in the place of.
        bool glides = false;
        double low[3], high[3];
        Along back[3];
        for (int i = 0; i < 3; i++) {
            const Scale &s = scale[i], &o = this->scale[i];
            std::tie(low[i], high[i]) = ends(i, now);
            if (moves && s == o) continue; // on its way still, or at rest
            if (!moves || s.on == 0 || s.on != o.on || s.hi == s.lo || o.hi == o.lo || s.a == s.b || o.a == o.b) { low[i] = s.lo; high[i] = s.hi; continue; }
            const double sa = s.a, sb = s.b, oa = o.a, ob = o.b, k = (s.hi - s.lo) / (sb - sa) * (ob - oa) / (o.hi - o.lo);
            back[i] = {k, oa + (s.lo - o.lo) / (o.hi - o.lo) * (ob - oa) - sa * k};
            if (s.on != 1 || !(s.hi > s.lo) || !(high[i] > low[i])) { low[i] = s.lo; high[i] = s.hi; }
            else if (s.lo != o.lo || s.hi != o.hi) glides = true;
        }
        const Along none;
        auto backX = [&](uint32_t flags) -> const Along & { return flags & MAP_X ? back[0] : none; };
        auto backY = [&](uint32_t flags) -> const Along & { return flags & MAP_Y ? back[1] : flags & MAP_Z ? back[2] : none; };

        const std::vector<Item> old = std::move(items);
        std::vector<Item> items, leaving;
        std::string from, left;
        std::vector<bool> stays(old.size(), false);
        std::unordered_map<uint64_t, size_t> places;
        for (size_t at = 0; in.at + 28 <= in.end; at++) {
            Item m;
            m.key = long64(in);
            m.flags = in.u32();
            const float start = num(in), run = num(in);
            m.inLength = in.u32();
            m.length = in.u32();
            m.in = size_t(in.at - begin);
            m.ops = m.in + m.inLength;
            if (m.inLength + m.length > size_t(in.end - in.at)) break;
            in.at += m.inLength + m.length;
            // Mostly the marks are in the order they were in.
            size_t k = old.size();
            if (!first && at < old.size() && old[at].key == m.key) k = at;
            else if (!first && !old.empty()) {
                if (places.empty()) for (size_t j = 0; j < old.size(); j++) places[old[j].key] = j;
                if (auto j = places.find(m.key); j != places.end()) k = j->second;
            }
            if (k < old.size()) {
                const Item &was = old[k];
                stays[k] = true;
                m.come = was.come;
                m.appears = was.appears;
                // The same points on another scale are other numbers.
                const Along &x = backX(was.flags), &y = backY(was.flags);
                const bool same = was.length == m.length && x.same() && y.same() && memcmp(given.data() + was.ops, next.data() + m.ops, m.length) == 0;
                const bool going = !over(was.go, now) && !still;
                if (going && was.grows && was.appears && m.inLength > 0) { m.go = was.go; m.grows = true; } // still coming in, to another look
                else if (same && going && !resized) {
                    m.go = was.go;
                    m.grows = was.grows && m.inLength > 0;
                    if (!m.grows && was.fromLength > 0) { m.from = from.size(); m.fromLength = was.fromLength; from.append(this->from, was.from, was.fromLength); }
                    else if (!m.grows) m.go.on = false;
                } else if (!same && moves && m.flags & GLIDE) {
                    m.from = from.size();
                    m.fromLength = moved(look(was, given, this->from, now), x, y, from);
                    m.go = begun(hovered != this->hovered ? hover : update, now);
                }
            } else if ((comes || moves) && !(m.flags & STAYS)) {
                Way w = begun(comes ? appear : update, now);
                if (comes) { w.start = start; w.run = run; }
                m.appears = comes;
                if (m.inLength > 0) { m.go = w; m.grows = true; } else m.come = w;
            }
            if (still) m.come.on = m.go.on = false;
            items.push_back(m);
        }
        if (moves) {
            // Marks that are gone go out the way they came in; those that already did go on.
            for (size_t j = 0; j < old.size(); j++) {
                const Item &m = old[j];
                if (stays[j] || m.flags & STAYS) continue;
                const Along &x = backX(m.flags), &y = backY(m.flags);
                const Bits seen = look(m, given, this->from, now);
                const bool grown = m.inLength > 0;
                Item out = m;
                out.from = left.size();
                out.fromLength = moved(seen, x, y, left);
                out.ops = left.size();
                out.length = moved(grown ? bits(given, m.in, m.inLength) : seen, x, y, left);
                out.grows = false;
                out.go = grown ? begun(update, now) : Way();
                out.come = grown ? Way() : begun(update, now);
                leaving.push_back(out);
            }
            for (const Item &m : this->leaving) {
                if (over(m.go, now) && over(m.come, now)) continue;
                const Along &x = backX(m.flags), &y = backY(m.flags);
                Item out = m;
                out.from = left.size();
                out.fromLength = moved(bits(this->left, m.from, m.fromLength), x, y, left);
                out.ops = left.size();
                out.length = moved(bits(this->left, m.ops, m.length), x, y, left);
                leaving.push_back(out);
            }
        }
        const bool asks = ask && (ask != asked || chart != this->chart);
        given = std::move(next); this->left = std::move(left); this->from = std::move(from);
        this->items = std::move(items); this->leaving = std::move(leaving);
        if (glides || !moves) {
            std::copy(low, low + 3, lo);
            std::copy(high, high + 3, hi);
            glide = glides ? begun(update, now) : Way();
        }
        this->scale = scale; this->size = size; this->plot = plot;
        this->chart = chart; this->turn = turn; this->hovered = hovered;
        asked = ask;
        shown = true;
        time = now;
        if (asks) measure(ask);
        pace();
        redraw();
    }
};
}

VEIN_LOAD { onNative("plot", [] { return new Plot; }); }
}
