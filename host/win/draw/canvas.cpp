// Canvases: the operations of vein/canvas.blood, with Direct2D; and those whose shapes travel to the next ones (facet 208).
#include "draw.h"
#include "../motion/motion.h"
#include <d2d1effects.h>

namespace vein::art {

// ---- Operations

enum : uint32_t {
    LINE = 1, DOT, CURVE, ARC_LINE, BOX, ELBOW,
    BEGIN = 16, MOVE, LINE_TO, QUAD, CUBIC, ARC, CLOSE, RECT, ROUND, ELLIPSE,
    FILL = 30, STROKE, CLIP, GRADIENT, ERASE,
    WIDTH = 40, CAP, JOIN, MITER, DASH,
    SAVE = 50, RESTORE, TRANSLATE, SCALE, ROTATE, TRANSFORM, ALPHA, SHADOW, BLEND,
    TEXT = 60, IMAGE, GLYPH,
};
enum : uint32_t { CLEAR = 16, COPY, SOURCE_IN, SOURCE_OUT, SOURCE_ATOP, OVER_BELOW, BELOW_IN, BELOW_OUT, BELOW_ATOP, XOR, DARKER, LIGHTER };

static float num(Reader &r) { const float f = r.f32(); return std::isfinite(f) ? f : 0; }
static void nums(Reader &r, float *f, int n) { for (int i = 0; i < n; i++) f[i] = num(r); }
static int numbersOf(uint32_t one) { return one == ARC_LINE ? 6 : 5; }
/// Whether a shape drawn in one call is filled rather than stroked.
static bool filled(uint32_t op) { return op == DOT || op == BOX; }

static void addOne(Trace &p, uint32_t op, const float *f) {
    switch (op) {
        case LINE: p.move(f[1], f[2]); p.line(f[3], f[4]); break;
        case DOT: p.ellipse(f[1], f[2], f[0], f[0]); break;
        case CURVE: { const float mid = (f[2] + f[4]) / 2; p.move(f[1], f[2]); p.cubic(f[1], mid, f[3], mid, f[3], f[4]); break; }
        case ARC_LINE: if (f[4] > f[3]) p.arc(f[1], f[2], f[5], (f[3] - 0.25f) * 2 * PI_, (f[4] - 0.25f) * 2 * PI_, false); break;
        case BOX: p.round({f[1], f[2], std::max(f[3], 0.f), std::max(f[4], 0.f)}, f[0]); break;
        case ELBOW:
            p.move(f[1], f[2]);
            p.around(f[3], f[2], f[3], f[4], std::min({std::abs(f[3] - f[1]), std::abs(f[4] - f[2]), 6.f}));
            p.line(f[3], f[4]);
            break;
    }
}
/// Adds an operation of a path; false when `op` is not one.
static bool pathOp(Trace &p, uint32_t op, Reader &r) {
    float f[6];
    switch (op) {
        case MOVE: nums(r, f, 2); p.move(f[0], f[1]); return true;
        case LINE_TO: nums(r, f, 2); p.line(f[0], f[1]); return true;
        case QUAD: nums(r, f, 4); p.quad(f[0], f[1], f[2], f[3]); return true;
        case CUBIC: nums(r, f, 6); p.cubic(f[0], f[1], f[2], f[3], f[4], f[5]); return true;
        case ARC: { nums(r, f, 5); const bool backward = r.flag(); p.arc(f[0], f[1], f[2], f[3], f[4], backward); return true; }
        case CLOSE: p.close(); return true;
        case RECT: nums(r, f, 4); p.rect(f[0], f[1], f[2], f[3]); return true;
        case ROUND: nums(r, f, 5); p.round({f[0], f[1], f[2], f[3]}, f[4]); return true;
        case ELLIPSE: nums(r, f, 4); p.ellipse(f[0], f[1], f[2], f[3]); return true;
    }
    return false;
}
static void readDash(Reader &r, Line &l) {
    l.phase = num(r);
    l.dash.clear();
    for (uint32_t n = r.u32(), i = 0; i < n && r.at < r.end; i++) { const float f = num(r); if (i < 32) l.dash.push_back(f); }
}
/// Goes past an operation; false for one there is not.
static bool pass(uint32_t op, Reader &r) {
    auto on = [&r](size_t words) { r.at += words * 4; return true; };
    if (op >= LINE && op <= ELBOW) return on(2 + numbersOf(op));
    switch (op) {
        case BEGIN: case CLOSE: case SAVE: case RESTORE: return true;
        case CLIP: case WIDTH: case CAP: case JOIN: case MITER: case ROTATE: case ALPHA: case BLEND: return on(1);
        case MOVE: case LINE_TO: case STROKE: case TRANSLATE: case SCALE: return on(2);
        case FILL: return on(3);
        case QUAD: case RECT: case ELLIPSE: case ERASE: return on(4);
        case ROUND: case SHADOW: return on(5);
        case CUBIC: case ARC: case TRANSFORM: return on(6);
        case GRADIENT: on(6); return on(size_t(r.u32()) * 3);
        case DASH: on(1); return on(r.u32());
        case TEXT: on(9); r.str(); return true;
        case IMAGE: on(4); r.str(); return true;
        case GLYPH: on(5); r.str(); r.str(); return true;
    }
    return false;
}
/// Whether something in it takes away from what was drawn before it, or mixes with that: the canvas's own, not what is below it.
static bool takesAway(Reader r) {
    while (r.at + 4 <= r.end) {
        const uint32_t op = r.u32();
        if (op == ERASE) return true;
        if (op == BLEND && Reader(r).u32() != 0) return true;
        if (!pass(op, r)) return false;
    }
    return false;
}

// ---- Drawing

namespace {
class Hand {
public:
    Hand(Draw &d, Size size, Tone tone, Kept *kept) : d(d), dc(d.dc), size(size), tone(tone), kept(kept) { dc->GetTransform(&base); }
    void run(Reader r);
private:
    struct State {
        Matrix m = PLAIN;
        Line line;
        float alpha = 1;
        VeinColor shade{};
        float x = 0, y = 0, blur = 0;
        uint32_t blend = 0;
        std::vector<bool> clips; // of this state alone: a layer, or a plain rectangle
    };
    /// How a thing is drawn for a blend: as it is, as if it were opaque, or what it lacks of that.
    enum As { ITSELF, SOLID, REST };
    Draw &d;
    ID2D1DeviceContext *dc;
    Size size;
    Tone tone;
    Kept *kept;
    Matrix base;
    State s;
    Trace path;
    size_t shapes = 0;

    D2D1_COLOR_F ink(VeinColor c) const { auto k = tone.of(c); k.a *= s.alpha; return k; }
    static D2D1_COLOR_F as(D2D1_COLOR_F c, As how) { if (how == SOLID && c.a > 0) c.a = 1; else if (how == REST) c.a = c.a > 0 ? 1 - c.a : 0; return c; }
    /// The next shape: one from the last time, or made now.
    template <class F> ID2D1Geometry *shape(F make) {
        if (kept && shapes < kept->shapes.size()) return kept->shapes[shapes++].Get();
        Com<ID2D1Geometry> g = make();
        if (!kept) { loose = g; return loose.Get(); }
        shapes++;
        kept->shapes.push_back(std::move(g));
        return kept->shapes.back().Get();
    }
    Com<ID2D1Geometry> loose;
    void with(const Matrix &m) { dc->SetTransform(times(m, base)); }

    /// Draws a thing with the shadow and the blend of the state. `each` draws it with the context that is current.
    template <class F> void thing(F each, bool rectangle = false, Rect r = {}) {
        const D2D1_COLOR_F shadow = tone.of(s.shade);
        if (!s.blend && shadow.a <= 0) { each(ITSELF); return; }
        ID2D1DeviceContext *to = dc;
        Matrix was;
        to->GetTransform(&was);
        auto taken = [&](As how) {
            Draw around = d;
            Recording rec(around);
            if (!rec) return Com<ID2D1CommandList>();
            dc = d.dc = rec.dc();
            each(how);
            dc = d.dc = to;
            return rec.end();
        };
        auto lay = [&](ID2D1Image *image, uint32_t mode) { to->SetTransform(D2D1::IdentityMatrix()); blendIn(to, image, mode); to->SetTransform(was); };
        if (shadow.a > 0) if (auto shape = taken(ITSELF)) if (auto soft = effect(to, CLSID_D2D1Shadow, shape.Get())) {
            // Offsets are the canvas's own points, whatever the drawing turns or scales.
            const Point o = put(base, {0, 0}), by = put(base, {s.x, s.y});
            soft->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, std::max(s.blur / 2 * stretch(base), 0.f));
            soft->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(shadow.r, shadow.g, shadow.b, shadow.a));
            if (auto moved = effect(to, CLSID_D2D12DAffineTransform, soft.Get())) {
                moved->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, D2D1::Matrix3x2F::Translation(by.x - o.x, by.y - o.y));
                lay(outputOf(moved.Get()).Get(), s.blend);
            }
        }
        if (!s.blend) { each(ITSELF); return; }
        // What these leave outside of the thing stays as it was, as in Core Graphics: Direct2D's own would clear it. A
        // rectangle is cut out for them; other shapes are put together from those that keep to the shape.
        static const D2D1_COMPOSITE_MODE WHOLE[] = {D2D1_COMPOSITE_MODE_SOURCE_COPY, D2D1_COMPOSITE_MODE_SOURCE_IN, D2D1_COMPOSITE_MODE_SOURCE_OUT, D2D1_COMPOSITE_MODE_DESTINATION_IN, D2D1_COMPOSITE_MODE_DESTINATION_ATOP};
        const int whole = s.blend == COPY ? 0 : s.blend == SOURCE_IN ? 1 : s.blend == SOURCE_OUT ? 2 : s.blend == BELOW_IN ? 3 : s.blend == BELOW_ATOP ? 4 : -1;
        if (whole >= 0 && rectangle) {
            if (auto image = taken(ITSELF)) {
                to->PushAxisAlignedClip(r.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                to->SetTransform(D2D1::IdentityMatrix());
                to->DrawImage(image.Get(), nullptr, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, WHOLE[whole]);
                to->SetTransform(was);
                to->PopAxisAlignedClip();
            }
            return;
        }
        switch (s.blend) {
            case CLEAR: lay(taken(SOLID).Get(), BELOW_OUT); break;
            case COPY: lay(taken(SOLID).Get(), BELOW_OUT); lay(taken(ITSELF).Get(), LIGHTER); break;
            case SOURCE_IN: lay(taken(SOLID).Get(), SOURCE_ATOP); lay(taken(REST).Get(), BELOW_OUT); break;
            case SOURCE_OUT: lay(taken(SOLID).Get(), XOR); lay(taken(REST).Get(), BELOW_OUT); break;
            case BELOW_IN: lay(taken(REST).Get(), BELOW_OUT); break;
            case BELOW_ATOP: lay(taken(SOLID).Get(), OVER_BELOW); lay(taken(REST).Get(), BELOW_OUT); break;
            default: lay(taken(ITSELF).Get(), s.blend);
        }
    }

    void one(uint32_t op, VeinColor c, const float *f) {
        const D2D1_COLOR_F color = ink(c);
        const float w = f[0];
        Line round;
        round.width = w; round.cap = 1;
        with(s.m);
        if (op == LINE) { auto style = styleOf(round); if (w > 0) thing([&](As how) { dc->DrawLine({f[1], f[2]}, {f[3], f[4]}, brush(as(color, how)), w, style.Get()); }); return; }
        if (op == DOT) { thing([&](As how) { dc->FillEllipse({{f[1], f[2]}, w, w}, brush(as(color, how))); }); return; }
        if (op == BOX) {
            const Rect r{f[1], f[2], std::max(f[3], 0.f), std::max(f[4], 0.f)};
            const float round = std::clamp(w, 0.f, std::min(r.w, r.h) / 2);
            if (round <= 0) thing([&](As how) { dc->FillRectangle(r.d2d(), brush(as(color, how))); }, true, r);
            else thing([&](As how) { dc->FillRoundedRectangle({r.d2d(), round, round}, brush(as(color, how))); });
            return;
        }
        ID2D1Geometry *g = shape([&] { Trace t; addOne(t, op, f); return t.shape(); });
        if (g && w > 0) { auto style = styleOf(round); thing([&](As how) { dc->DrawGeometry(g, brush(as(color, how)), w, style.Get()); }); }
    }
    void fill(D2D1_COLOR_F color, bool evenly) {
        if (path.empty()) return;
        // The path was put in its place as it was made.
        ID2D1Geometry *g = shape([&] { return path.shape(evenly); });
        with(PLAIN);
        if (g) thing([&](As how) { dc->FillGeometry(g, brush(as(color, how))); });
    }
    /// The path as the pen sees it, which the transform of now bends.
    ID2D1Geometry *stroked() {
        Matrix m = s.m;
        if (path.empty() || !(s.line.width > 0) || !back(m)) return nullptr;
        return shape([&] { return path.shape(false, &m); });
    }
    void gradient(Reader &r) {
        const bool strokes = r.flag();
        const uint32_t kind = r.u32();
        float f[4];
        nums(r, f, 4);
        std::vector<Stop> stops;
        for (uint32_t n = r.u32(), i = 0; i < n && r.at < r.end; i++) { const VeinColor c = r.color(); const float at = num(r); if (i < 64) stops.push_back({ink(c), at}); }
        ID2D1Geometry *g = strokes ? stroked() : path.empty() ? nullptr : shape([&] { return path.shape(); });
        if (!g || stops.empty()) return;
        Com<ID2D1Brush> b;
        if (kind == 0) b = linear(dc, stops, {f[0], f[1]}, {f[2], f[3]});
        else if (kind == 1) b = radial(dc, stops, {f[0], f[1]}, f[2]);
        else {
            Rect over = boundsOf(g);
            if (strokes) { const float w = s.line.width * std::max(s.line.join ? 1.f : 2.f, 1.f); over = {over.x - w, over.y - w, over.w + 2 * w, over.h + 2 * w}; }
            else { Matrix m = s.m; if (!back(m)) return; over = boxed(m, over); }
            b = conic(dc, stops, {f[0], f[1]}, f[2], over, d.scale * stretch(times(s.m, base)));
        }
        if (!b) return;
        auto style = strokes ? styleOf(s.line) : nullptr;
        if (strokes) with(s.m);
        else {
            // The gradient lies in the points of now, the shape in the canvas's.
            Matrix own;
            b->GetTransform(&own);
            b->SetTransform(times(own, s.m));
            with(PLAIN);
        }
        thing([&](As how) { if (how == REST) return; if (strokes) dc->DrawGeometry(g, b.Get(), s.line.width, style.Get()); else dc->FillGeometry(g, b.Get()); });
    }
    void clip(bool evenly) {
        ID2D1Geometry *g = shape([&] { return path.shape(evenly); });
        if (!g) return;
        with(PLAIN);
        const auto &p = path.points;
        const bool straight = base._12 == 0 && base._21 == 0;
        const bool rectangle = straight && path.steps.size() == 5 && p.size() == 4 && path.steps[1] == Trace::LINE && path.steps[2] == Trace::LINE && path.steps[3] == Trace::LINE
            && ((p[0].y == p[1].y && p[1].x == p[2].x && p[2].y == p[3].y && p[3].x == p[0].x) || (p[0].x == p[1].x && p[1].y == p[2].y && p[2].x == p[3].x && p[3].y == p[0].y));
        if (rectangle) dc->PushAxisAlignedClip(boundsOf(g).d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        else dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), g), nullptr);
        s.clips.push_back(!rectangle);
    }
    void unclip() { while (!s.clips.empty()) { if (s.clips.back()) dc->PopLayer(); else dc->PopAxisAlignedClip(); s.clips.pop_back(); } }
    void words(Reader &r) {
        const VeinColor c = r.color();
        float x = num(r);
        const float y = num(r), size = num(r);
        const uint32_t weight = r.u32(), mono = r.u32(), align = r.u32();
        const float most = num(r);
        const std::string_view text = r.str();
        if (text.empty() || !(size > 0)) return;
        const Said said = say(text, size, weight, mono != 0, most);
        if (align == 1) x -= said.width / 2; else if (align == 2) x -= said.width;
        const D2D1_COLOR_F color = ink(c);
        with(s.m);
        thing([&](As how) { drawSaid(dc, said, {x, y}, as(color, how)); });
    }
};
void Hand::run(Reader r) {
    std::vector<State> saved;
    while (r.at + 4 <= r.end) {
        const uint32_t op = r.u32();
        float f[6];
        if (op >= LINE && op <= ELBOW) { const VeinColor c = r.color(); nums(r, f, numbersOf(op)); one(op, c, f); continue; }
        path.by = s.m;
        if (pathOp(path, op, r)) continue;
        switch (op) {
            case BEGIN: path.clear(); break;
            case FILL: { const VeinColor c = r.color(); fill(ink(c), r.flag()); break; }
            case STROKE: {
                const D2D1_COLOR_F color = ink(r.color());
                auto style = styleOf(s.line);
                if (ID2D1Geometry *g = stroked()) { with(s.m); thing([&](As how) { dc->DrawGeometry(g, brush(as(color, how)), s.line.width, style.Get()); }); }
                break;
            }
            case CLIP: clip(r.flag()); break;
            case GRADIENT: gradient(r); break;
            case ERASE: {
                nums(r, f, 4);
                with(s.m);
                dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
                dc->FillRectangle(D2D1::RectF(std::min(f[0], f[0] + f[2]), std::min(f[1], f[1] + f[3]), std::max(f[0], f[0] + f[2]), std::max(f[1], f[1] + f[3])), brush(D2D1::ColorF(0, 0)));
                dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
                break;
            }
            case WIDTH: s.line.width = num(r); break;
            case CAP: s.line.cap = std::min(r.u32(), 2u); break;
            case JOIN: s.line.join = std::min(r.u32(), 2u); break;
            case MITER: s.line.miter = num(r); break;
            case DASH: readDash(r, s.line); break;
            case SAVE: saved.push_back(s); s.clips.clear(); break;
            case RESTORE: if (!saved.empty()) { unclip(); s = std::move(saved.back()); saved.pop_back(); } break;
            case TRANSLATE: nums(r, f, 2); s.m = times(D2D1::Matrix3x2F::Translation(f[0], f[1]), s.m); break;
            case SCALE: nums(r, f, 2); s.m = times(D2D1::Matrix3x2F(f[0], 0, 0, f[1], 0, 0), s.m); break;
            case ROTATE: { const float a = num(r), c = std::cos(a), n = std::sin(a); s.m = times(D2D1::Matrix3x2F(c, n, -n, c, 0, 0), s.m); break; }
            case TRANSFORM: nums(r, f, 6); s.m = times(D2D1::Matrix3x2F(f[0], f[1], f[2], f[3], f[4], f[5]), s.m); break;
            case ALPHA: s.alpha = std::clamp(num(r), 0.f, 1.f); break;
            case SHADOW: s.shade = r.color(); s.x = num(r); s.y = num(r); s.blur = num(r); break;
            case BLEND: s.blend = std::min(r.u32(), uint32_t(LIGHTER)); break;
            case TEXT: words(r); break;
            case IMAGE: {
                nums(r, f, 4);
                const std::string_view name = r.str();
                const Rect to{f[0], f[1], f[2], f[3]};
                const D2D1_COLOR_F label = ink({1, 1}); // `LABEL` in vein/types.blood
                with(s.m);
                if (to.w > 0 && to.h > 0) thing([&](As how) {
                    if (how == REST) return;
                    if (s.alpha < 1) dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), s.alpha), nullptr);
                    D2D1_COLOR_F whole = label;
                    if (s.alpha > 0 && s.alpha < 1) whole.a /= s.alpha;
                    Draw here = d;
                    here.dc = dc;
                    dc->GetTransform(&here.at);
                    art::picture(here, name, to, whole, kept);
                    if (s.alpha < 1) dc->PopLayer();
                }, true, to);
                break;
            }
            case GLYPH: {
                const VeinColor c = r.color();
                nums(r, f, 3);
                const std::string_view family = r.str(), name = r.str();
                const D2D1_COLOR_F color = ink(c);
                with(s.m);
                thing([&](As how) { drawGlyph(dc, family, name, f[2], {f[0], f[1]}, as(color, how)); });
                break;
            }
            default: r.at = r.end; // unknown: stop rather than misread the rest
        }
    }
    unclip();
    while (!saved.empty()) { s = std::move(saved.back()); saved.pop_back(); unclip(); }
    dc->SetTransform(base);
}
}
void canvas(Draw &d, Reader ops, Size size, Tone tone, Kept *kept) {
    const bool own = takesAway(ops);
    if (own) d.dc->PushLayer(D2D1::LayerParameters1(D2D1::RectF(0, 0, size.w, size.h)), nullptr);
    Hand(d, size, tone, kept).run(ops);
    if (own) d.dc->PopLayer();
}

// ---- Shapes that travel

/// A shape of a canvas that has nothing but paths, filled or stroked in plain colors.
struct Shape { Trace path; bool fill, evenly; VeinColor color; Line line; };
static bool simple(Reader r, std::vector<Shape> &out) {
    Trace path;
    Line line;
    while (r.at + 4 <= r.end) {
        const uint32_t op = r.u32();
        if (op >= LINE && op <= ELBOW) {
            Shape s{{}, filled(op), false, r.color(), {}};
            float f[6];
            nums(r, f, numbersOf(op));
            addOne(s.path, op, f);
            s.line.width = f[0]; s.line.cap = 1;
            out.push_back(std::move(s));
            continue;
        }
        if (pathOp(path, op, r)) continue;
        switch (op) {
            case BEGIN: path.clear(); break;
            case FILL: { const VeinColor c = r.color(); const bool evenly = r.flag(); out.push_back({path, true, evenly, c, line}); break; }
            case STROKE: out.push_back({path, false, false, r.color(), line}); break;
            case WIDTH: line.width = num(r); break;
            case CAP: line.cap = std::min(r.u32(), 2u); break;
            case JOIN: line.join = std::min(r.u32(), 2u); break;
            case MITER: line.miter = num(r); break;
            case DASH: readDash(r, line); break;
            default: return false;
        }
    }
    return true;
}

namespace {
class CanvasNode final : public Node {
public:
    void setText(const VeinText &t) override {
        std::string next(reinterpret_cast<const char *>(t.data), t.dataLen);
        if (next == ops) return;
        ops = std::move(next);
        kept.shapes.clear();
        if (morphs) keep();
        redraw();
    }
    void morph(float secs, bool on) {
        this->secs = secs;
        if (on == morphs) return;
        morphs = on;
        if (on) keep(); else { shapes.clear(); from.clear(); plain = false; stop(); }
        redraw();
    }
    void draw(Draw &d) override {
        if (ops.empty() || drawn.w <= 0 || drawn.h <= 0) return;
        d.dc->PushAxisAlignedClip(D2D1::RectF(0, 0, drawn.w, drawn.h), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (plain) drawShapes(d);
        else {
            if (!kept.again) kept.again = [r = Ref(this)] { if (Node *n = r.get()) n->redraw(); };
            Tone tone;
            for (Node *n = parent; n; n = n->parent) if (auto *lit = n->get<Lit>()) { tone.words = lit->words; tone.on = lit->on; break; }
            canvas(d, reader(), {drawn.w, drawn.h}, tone, &kept);
        }
        d.dc->PopAxisAlignedClip();
    }
    float reach() override { return 0; }
    void gone() override { stop(); }
private:
    std::string ops;
    Kept kept;
    bool morphs = false, plain = false;
    float secs = 0;
    std::vector<Shape> shapes;
    std::vector<Trace> from; // where they travel from; empty for one that does not
    double began = 0;
    Ticket ticket = 0;

    Reader reader() const { auto *p = reinterpret_cast<const uint8_t *>(ops.data()); return {p, p + ops.size()}; }
    void stop() { if (ticket) stopFrames(std::exchange(ticket, 0)); }
    float along() const { static const motion::Clock way = motion::clockOf(motion::curve(0.42, 0, 0.58, 1, 1)); return secs > 0 ? float(way.at(std::clamp((now() - began) / 1000 / secs, 0.0, 1.0))) : 1; }
    Trace shown(size_t i, float t) const {
        Trace p = shapes[i].path;
        if (t < 1 && i < from.size() && !from[i].empty()) for (size_t k = 0; k < p.points.size(); k++) {
            const auto a = from[i].points[k];
            auto &b = p.points[k];
            b = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        }
        return p;
    }
    void keep() {
        std::vector<Shape> next;
        plain = !ops.empty() && simple(reader(), next);
        if (!plain) { shapes.clear(); from.clear(); stop(); return; }
        std::vector<Trace> start;
        if (secs > 0 && shapes.size() == next.size() && !reduceMotion() && window()) {
            const float t = along();
            bool any = false;
            for (size_t i = 0; i < next.size(); i++) { const bool goes = shapes[i].path.like(next[i].path); start.push_back(goes ? shown(i, t) : Trace()); any = any || goes; }
            if (!any) start.clear();
        }
        shapes = std::move(next);
        from = std::move(start);
        if (from.empty()) { stop(); return; }
        began = now();
        if (!ticket) ticket = frames([this](double ms) {
            redraw();
            if (ms - began < secs * 1000) return true;
            from.clear();
            ticket = 0;
            return false;
        });
    }
    void drawShapes(Draw &d) {
        const float t = along();
        for (size_t i = 0; i < shapes.size(); i++) {
            const Shape &s = shapes[i];
            const D2D1_COLOR_F ink = color(s.color);
            if (ink.a <= 0 || (!s.fill && !(s.line.width > 0))) continue;
            auto g = shown(i, t).shape(s.evenly);
            if (!g) continue;
            if (s.fill) d.dc->FillGeometry(g.Get(), brush(ink)); else d.dc->DrawGeometry(g.Get(), brush(ink), s.line.width, styleOf(s.line).Get());
        }
    }
};
}

VEIN_LOAD {
    onKind(K_CANVAS, [](uint32_t, uint32_t) -> Node * { return new CanvasNode; });
    onFacet(208, [](uint32_t, Node *n, Reader r) {
        auto *c = dynamic_cast<CanvasNode *>(n);
        if (!c) return;
        const bool on = r.has();
        const float secs = on ? r.f32() : 0;
        c->morph(std::max(secs, 0.f), on && secs >= 0);
    });
}
}
