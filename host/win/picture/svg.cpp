// Draws an SVG file with Direct2D, after host/ios/svg.blood. It may come from the web, so how much it may draw is bounded.
//
// Clips, masks and opacities are layers of Direct2D. Where something in the file says how it mixes with what is behind it,
// they are bitmaps of their own instead, for what is behind can only be read where no layer is open.
#include "svg.h"
#include <d2d1effects_2.h>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dxguid.lib")

namespace vein::pics::svg {

namespace {
const D2D1_PIXEL_FORMAT FORMAT = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
D2D1_COLOR_F colorOf(const Ink &k, double o = 1) { return {float(k.r), float(k.g), float(k.b), float(std::clamp(k.a * o, 0.0, 1.0))}; }
D2D1_RECT_F rectOf(const Box &b) { return {float(b.x), float(b.y), float(b.right()), float(b.bottom())}; }

/// Where is drawn: the units of the node to pixels, and which of them can show.
struct Easy { ID2D1DeviceContext *dc = nullptr; M m; Box clip; };

/// A bitmap over a part of another, drawn into as if it were that one.
struct Aside {
    Com<ID2D1DeviceContext> dc;
    Com<ID2D1Bitmap1> bitmap;
    Box place; // in the pixels of the other
    Easy in;
    double *count = nullptr;
    double pixels = 0;
    bool drawing = false;
    Aside() = default;
    Aside(const Aside &) = delete;
    ~Aside() { done(); if (count) *count -= pixels; }
    explicit operator bool() const { return bitmap != nullptr; }
    ID2D1Bitmap1 *done() { if (drawing) { drawing = false; if (FAILED(dc->EndDraw())) bitmap = nullptr; dc->SetTarget(nullptr); } return bitmap.Get(); }
};

/// What goes around what a node draws. All of it in pixels.
struct Around {
    Com<ID2D1Geometry> clip;
    M clipAt;
    Box clipBox;                  // null without a clip
    Com<ID2D1Image> mask;
    Box maskAt;
    double opacity = 1;
    int mode = -1;                // of a Blend effect, PLUS, or -1
};
const int PLUS = 1000;

int modeOf(Text t) {
    static const std::pair<Text, int> all[] = {{"multiply", D2D1_BLEND_MODE_MULTIPLY}, {"screen", D2D1_BLEND_MODE_SCREEN}, {"overlay", D2D1_BLEND_MODE_OVERLAY}, {"darken", D2D1_BLEND_MODE_DARKEN}, {"lighten", D2D1_BLEND_MODE_LIGHTEN},
        {"color-dodge", D2D1_BLEND_MODE_COLOR_DODGE}, {"color-burn", D2D1_BLEND_MODE_COLOR_BURN}, {"hard-light", D2D1_BLEND_MODE_HARD_LIGHT}, {"soft-light", D2D1_BLEND_MODE_SOFT_LIGHT}, {"difference", D2D1_BLEND_MODE_DIFFERENCE},
        {"exclusion", D2D1_BLEND_MODE_EXCLUSION}, {"hue", D2D1_BLEND_MODE_HUE}, {"saturation", D2D1_BLEND_MODE_SATURATION}, {"color", D2D1_BLEND_MODE_COLOR}, {"luminosity", D2D1_BLEND_MODE_LUMINOSITY}, {"plus-lighter", PLUS}};
    for (auto &[name, mode] : all) if (t == name) return mode;
    return -1;
}

/// How `b` lies in `view`, by `preserveAspectRatio`.
M fitted(const Box &b, const Box &view, Text how) {
    if (b.w <= 0 || b.h <= 0) return moved(view.x, view.y);
    auto says = [&](Text t) { return how.find(t) != how.npos; };
    const double sx = view.w / b.w, sy = view.h / b.h;
    if (says("none")) return then(then(moved(-b.x, -b.y), sized(sx, sy)), moved(view.x, view.y));
    const double k = says("slice") ? std::max(sx, sy) : std::min(sx, sy), rx = view.w - b.w * k, ry = view.h - b.h * k;
    return then(then(moved(-b.x, -b.y), sized(k, k)), moved(view.x + (says("xMin") ? 0 : says("xMax") ? rx : rx / 2), view.y + (says("YMin") ? 0 : says("YMax") ? ry : ry / 2)));
}
std::optional<Box> boxOf(Text t) {
    const auto v = numbers(t, 4);
    if (v.size() != 4 || v[2] <= 0 || v[3] <= 0) return {};
    return Box{v[0], v[1], v[2], v[3]};
}

struct Words { std::vector<Set> sets; std::vector<P> places; std::vector<Look> looks; Box bounds; };

class Drawing final : public Svg {
public:
    std::unique_ptr<File> file;
    bool open();
    std::shared_ptr<Pixels> draw(uint32_t w, uint32_t h) override;
private:
    ID2D1Factory1 *factory = nullptr;
    ID2D1Device *device = nullptr;
    Size view;               // what percentages are of
    double base = 1;         // pixels a unit of the outermost picture has
    double layers = 0;
    size_t visits = 0;
    int deep = 0;
    std::set<const Node *> within; // the references being followed
    std::map<std::string, Font> fonts;
    std::map<const Node *, PixelsRef> images;

    using Fn = std::function<void(const Easy &)>;
    struct Deeper { int &n; explicit Deeper(int &n) : n(n) { n++; } ~Deeper() { n--; } };

    /// Whether `n` may be followed now: not within itself, too deep or too much. Then `leave` it afterwards.
    bool enter(const Node *n) {
        if (!n || deep >= MOST_DEEP || ++visits > MOST_VISITS || !within.insert(n).second) return false;
        deep++;
        return true;
    }
    void leave(const Node *n) { deep--; within.erase(n); }

    double x(const Node &n, Text k, const Look &s, double none = 0) const { return length(n[k], view.w, s.size, none); }
    double y(const Node &n, Text k, const Look &s, double none = 0) const { return length(n[k], view.h, s.size, none); }
    double diagonal(Size v) const { return std::sqrt((v.w * v.w + v.h * v.h) / 2); }
    Node *href(const Node &n) const { const Text h = n["href"]; return starts(h, "#") ? file->id(h.substr(1)) : nullptr; }
    /// A paint's attribute, from the one it names when it has none itself.
    Text of(const Node *n, Text k) const { for (int i = 0; n && i < 16; i++, n = href(*n)) if (auto *v = n->find(k)) return *v; return {}; }
    Box boxIn(const Node &n, const Box &b, bool user, const Look &s, const char *from, const char *across) const;

    // Shapes
    bool shape(const Node &n, const Look &s, Path &p);
    Box bounds(const Node &n, const Look &up, bool own = false);
    Box boundsOfKids(const Node &n, const Look &s);
    Words words(const Node &n, const Look &s);
    struct Pen { double x = 0, y = 0, begun = 0; size_t chunk = 0; bool gap = false; int anchor = 0; };
    void wordsIn(const Node &n, const Look &s, Words &w, Pen &pen);
    void setText(const std::wstring &t, const Look &s, Words &w, Pen &pen);

    // Paints
    Com<ID2D1Brush> brushOf(const Paint &p, double o, const Look &s, const Box &b, const Easy &c);
    Com<ID2D1Brush> solid(const Ink &k, double o, const Easy &c) { Com<ID2D1SolidColorBrush> b; c.dc->CreateSolidColorBrush(colorOf(k, o), &b); return b; }
    Com<ID2D1Brush> gradient(const Node &n, double o, const Look &s, const Box &b, const Easy &c);
    Com<ID2D1Brush> pattern(const Node &n, double o, const Look &s, const Box &b, const Easy &c);
    void fill(const Path &p, bool even, const Paint &by, double o, const Look &s, const Box &b, const Easy &c);
    void stroke(const Path &p, const Node &n, const Look &s, const Box &b, const Easy &c);

    // What lies around
    bool aside(Aside &a, const Box &area, const Easy &c);
    void through(const Easy &c, const Around &a, const Fn &what);
    void within_(const Easy &c, const Box &r, const Fn &what);
    Com<ID2D1Geometry> clip(const Node &n, const Box &b, double finest);
    bool mask(const Node &n, const Box &b, const Look &s, const Easy &c, Around &a);
    void filter(const Node &f, const Box &b, const Look &s, const Easy &c, const Fn &what);
    std::unique_ptr<File> written(Text t);

    // Drawing
    void drawKids(const Node &n, const Look &s, const Easy &c);
    void drawNode(const Node &n, const Look &s, const Easy &c, bool turns, bool soft, const Fn &what);
    void drawOne(const Node &n, const Look &up, const Easy &c);
    void body(const Node &n, const Look &s, const Easy &c);
    void nested(const Node &n, const Look &s, Text w, Text h, const Easy &c);
    void markers(const Path &p, const Look &s, const Easy &c);
    void picture(const Node &n, const Look &s, const Easy &c);
};

// ---- Shapes

bool Drawing::shape(const Node &n, const Look &s, Path &p) {
    if (n.is("path")) { p = pathOf(n["d"]); return true; }
    if (n.is("rect")) {
        const double w = x(n, "width", s), h = y(n, "height", s);
        if (w <= 0 || h <= 0) return true;
        double rx = x(n, "rx", s, -1), ry = y(n, "ry", s, -1);
        if (rx < 0) rx = ry;
        if (ry < 0) ry = rx;
        p.rect({x(n, "x", s), y(n, "y", s), w, h}, std::min(rx, w / 2), std::min(ry, h / 2));
        return true;
    }
    const bool circle = n.is("circle");
    if (circle || n.is("ellipse")) {
        double rx = circle ? length(n["r"], diagonal(view), s.size, 0) : x(n, "rx", s, -1), ry = circle ? rx : y(n, "ry", s, -1);
        if (rx < 0) rx = ry;
        if (ry < 0) ry = rx;
        if (rx > 0 && ry > 0) p.ellipse({x(n, "cx", s), y(n, "cy", s)}, rx, ry);
        return true;
    }
    if (n.is("line")) { p.move({x(n, "x1", s), y(n, "y1", s)}); p.line({x(n, "x2", s), y(n, "y2", s)}); return true; }
    if (const bool closed = n.is("polygon"); closed || n.is("polyline")) {
        const Text points = n["points"];
        Scan at{points};
        for (P q; at.number(q.x) && at.number(q.y);) if (p.empty()) p.move(q); else p.line(q);
        if (closed && !p.empty()) p.close();
        return true;
    }
    if (n.is("text")) {
        const Words w = words(n, s);
        for (size_t i = 0; i < w.sets.size(); i++) p.add(w.sets[i].path.through(moved(w.places[i].x, w.places[i].y)));
        return true;
    }
    return false;
}
/// What a node covers in the space around it, or in its `own`, without strokes; null for nothing. Paints, clips, masks and
/// filters go by its own.
Box Drawing::bounds(const Node &n, const Look &up, bool own) {
    if (n.tag.empty() || deep >= MOST_DEEP || ++visits > MOST_VISITS) return {};
    const Look s = inside(up, n);
    Box r;
    Path p;
    if (shape(n, s, p)) r = p.bounds();
    else if (n.is("image")) r = {x(n, "x", s), y(n, "y", s), x(n, "width", s), y(n, "height", s)};
    else if (n.is("use")) {
        if (const Node *to = href(n); enter(to)) {
            r = to->is("symbol") || to->is("svg") ? boundsOfKids(*to, inside(s, *to)) : bounds(*to, s);
            leave(to);
        }
        if (!r.null()) { r.x += x(n, "x", s); r.y += y(n, "y", s); }
    } else if (n.is("g") || n.is("a") || n.is("svg") || n.is("switch")) r = boundsOfKids(n, s);
    return own || !n.has("transform") ? r : transformOf(n["transform"]).box(r);
}
Box Drawing::boundsOfKids(const Node &n, const Look &s) {
    Box all;
    Deeper d(deep);
    for (auto *k : n.kids) all.cover(bounds(*k, s));
    return all;
}

// ---- Text

/// Lines up what was set since the pen was last put somewhere.
template <class Pen> static void settle(Words &w, Pen &pen) {
    const double by = pen.anchor == 1 ? (pen.begun - pen.x) / 2 : pen.anchor == 2 ? pen.begun - pen.x : 0;
    for (size_t i = pen.chunk; i < w.places.size(); i++) w.places[i].x += by;
    pen.x += by;
    pen.chunk = w.places.size();
    pen.begun = pen.x;
}
void Drawing::setText(const std::wstring &t, const Look &s, Words &w, Pen &pen) {
    if (t.empty() || w.sets.size() > 20000) return;
    if (w.sets.size() == pen.chunk) pen.anchor = s.anchor;
    char how[80];
    snprintf(how, sizeof how, "|%g|%d|%d", s.size, s.weight, s.italic);
    const std::string key = std::string(s.family) + how;
    auto it = fonts.find(key);
    if (it == fonts.end()) it = fonts.emplace(key, fontOf(s)).first;
    const Font &f = it->second;
    const double up = s.line == 1 ? (f.up - f.down) / 2 : s.line == 2 ? f.x / 2 : s.line == 3 ? f.up * 0.8 : s.line == 4 ? f.up : s.line == 5 ? -f.down : s.line == 6 ? f.up / 2 : 0;
    w.sets.push_back(setWords(t, s, f));
    w.places.push_back({pen.x, pen.y + up});
    w.looks.push_back(s);
    pen.x += w.sets.back().advance;
}
void Drawing::wordsIn(const Node &n, const Look &s, Words &w, Pen &pen) {
    if (deep >= MOST_DEEP || ++visits > MOST_VISITS) return;
    Deeper d(deep);
    // The places its letters are given.
    std::vector<Text> lists[4];
    size_t given = 0;
    static const char *const names[] = {"x", "y", "dx", "dy"};
    for (int i = 0; i < 4; i++) {
        const Text t = n[names[i]];
        for (size_t at = 0; at < t.size() && lists[i].size() < 2048;) {
            while (at < t.size() && (blank(t[at]) || t[at] == ',')) at++;
            size_t to = at;
            while (to < t.size() && !blank(t[to]) && t[to] != ',') to++;
            if (to > at) lists[i].push_back(t.substr(at, to - at));
            at = to;
        }
        given = std::max(given, lists[i].size());
    }
    size_t at = 0;
    auto move = [&] {
        if (at < lists[0].size() || at < lists[1].size()) {
            settle(w, pen);
            if (at < lists[0].size()) pen.x = length(lists[0][at], view.w, s.size, 0);
            if (at < lists[1].size()) pen.y = length(lists[1][at], view.h, s.size, 0);
            pen.begun = pen.x;
        }
        if (at < lists[2].size()) pen.x += length(lists[2][at], view.w, s.size, 0);
        if (at < lists[3].size()) pen.y += length(lists[3][at], view.h, s.size, 0);
        at++;
    };
    // The first letter's place is taken at once.
    bool fresh = given > 0;
    if (fresh) { if (!lists[0].empty()) pen.gap = false; move(); }
    for (auto *k : n.kids) {
        if (!k->tag.empty()) {
            if ((k->is("tspan") || k->is("a") || k->is("textPath")) && (*k)["display"] != "none") wordsIn(*k, inside(s, *k), w, pen);
            continue;
        }
        std::wstring t;
        for (wchar_t c : wide(k->text)) {
            const bool gap = c == ' ' || c == '\t' || c == '\n' || c == '\r';
            if (!s.keepSpace) {
                if (gap) { if (pen.gap) t += L' '; pen.gap = false; continue; }
                pen.gap = true;
            }
            t += gap ? L' ' : c;
        }
        if (given <= 1) { setText(t, s, w, pen); continue; }
        // Letters with places of their own, each with the marks on it.
        for (size_t i = 0; i < t.size();) {
            if (!fresh && at >= given) { setText(t.substr(i), s, w, pen); break; }
            size_t to = i + 1;
            auto goesOn = [&](wchar_t c) { return (c >= 0xdc00 && c < 0xe000) || (c >= 0x300 && c < 0x370) || c == 0x200d || (c >= 0xfe00 && c < 0xfe10) || (to && t[to - 1] == 0x200d); };
            while (to < t.size() && goesOn(t[to])) to++;
            if (!fresh) move();
            fresh = false;
            setText(t.substr(i, to - i), s, w, pen);
            i = to;
        }
    }
}
Words Drawing::words(const Node &n, const Look &s) {
    Words w;
    Pen pen;
    wordsIn(n, s, w, pen);
    settle(w, pen);
    for (size_t i = 0; i < w.sets.size(); i++) w.bounds.cover(moved(w.places[i].x, w.places[i].y).box(w.sets[i].path.bounds()));
    return w;
}

// ---- Paints

/// The `x`, `y`, `width` and `height` of a pattern, a mask or a filter, by its units; `from` and `across` when it has none.
Box Drawing::boxIn(const Node &n, const Box &b, bool user, const Look &s, const char *from, const char *across) const {
    const Size whole = user ? view : Size{1, 1};
    const double lo = length(from, 1, 1, 0), size = length(across, 1, 1, 0);
    Box r{length(of(&n, "x"), whole.w, s.size, lo * whole.w), length(of(&n, "y"), whole.h, s.size, lo * whole.h), length(of(&n, "width"), whole.w, s.size, size * whole.w), length(of(&n, "height"), whole.h, s.size, size * whole.h)};
    return user ? r : Box{b.x + r.x * b.w, b.y + r.y * b.h, r.w * b.w, r.h * b.h};
}

Com<ID2D1Brush> Drawing::gradient(const Node &n, double o, const Look &s, const Box &b, const Easy &c) {
    std::vector<const Node *> from;
    const Node *has = &n;
    for (int i = 0; has && i < 16 && from.empty(); i++, has = href(*has)) for (auto *k : has->kids) if (k->is("stop") && from.size() < 1000) from.push_back(k);
    std::vector<D2D1_GRADIENT_STOP> stops;
    double low = 0;
    for (auto *k : from) {
        const Text said = (*k)["stop-color"];
        const Ink v = sameWord(said, "currentColor") ? natural(k).color : ink(said).value_or(Ink());
        low = std::max(low, share((*k)["offset"], 0));
        stops.push_back({float(low), colorOf(v, share((*k)["stop-opacity"], 1) * o)});
    }
    const bool user = of(&n, "gradientUnits") == "userSpaceOnUse", round = n.is("radialGradient");
    // Nothing to go by: nothing is drawn.
    if (stops.empty() || (!user && (b.null() || b.w <= 0 || b.h <= 0))) return nullptr;
    const Size whole = user ? view : Size{1, 1};
    M m = transformOf(of(&n, "gradientTransform"));
    if (!user) m = then(m, into(b));
    if (m.area() < 1e-12) return nullptr;
    auto at = [&](Text k, double all, double none) { return length(of(&n, k), all, s.size, none * all); };
    const Text spread = of(&n, "spreadMethod");
    const auto extend = spread == "reflect" ? D2D1_EXTEND_MODE_MIRROR : spread == "repeat" ? D2D1_EXTEND_MODE_WRAP : D2D1_EXTEND_MODE_CLAMP;
    const D2D1_BRUSH_PROPERTIES how = D2D1::BrushProperties(1, m.d2d());
    auto last = [&] { Com<ID2D1SolidColorBrush> one; c.dc->CreateSolidColorBrush(stops.back().color, &one); return one; };
    P p, q;
    double r0 = 0, r1 = 0;
    if (round) {
        q = {at("cx", whole.w, 0.5), at("cy", whole.h, 0.5)};
        p = {of(&n, "fx").empty() ? q.x : at("fx", whole.w, 0), of(&n, "fy").empty() ? q.y : at("fy", whole.h, 0)};
        r1 = at("r", diagonal(whole), 0.5);
        r0 = std::max(at("fr", diagonal(whole), 0), 0.0);
        if (r1 <= 0 || r0 >= r1) return last();
        // A focus outside is drawn in to the edge.
        const double away = std::hypot(p.x - q.x, p.y - q.y), most = (r1 - r0) * 0.999;
        if (away > most && away > 0) p = {q.x + (p.x - q.x) * most / away, q.y + (p.y - q.y) * most / away};
        // The circle it begins at: its stops begin that much further out.
        if (r0 > 0) for (auto &one : stops) one.position = float((r0 + one.position * (r1 - r0)) / r1);
    } else {
        p = {at("x1", whole.w, 0), at("y1", whole.h, 0)};
        q = {at("x2", whole.w, 1), at("y2", whole.h, 0)};
        // Without a length, all of it is the last color.
        if (std::hypot(q.x - p.x, q.y - p.y) < 1e-9) return last();
    }
    Com<ID2D1GradientStopCollection1> all;
    if (FAILED(c.dc->CreateGradientStopCollection(stops.data(), UINT32(stops.size()), D2D1_COLOR_SPACE_SRGB, D2D1_COLOR_SPACE_SRGB, D2D1_BUFFER_PRECISION_8BPC_UNORM, extend, D2D1_COLOR_INTERPOLATION_MODE_STRAIGHT, &all))) return nullptr;
    if (round) {
        Com<ID2D1RadialGradientBrush> brush;
        c.dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({float(q.x), float(q.y)}, {float(p.x - q.x), float(p.y - q.y)}, float(r1), float(r1)), how, all.Get(), &brush);
        return brush;
    }
    Com<ID2D1LinearGradientBrush> brush;
    c.dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({float(p.x), float(p.y)}, {float(q.x), float(q.y)}), how, all.Get(), &brush);
    return brush;
}

/// One cell of it as a bitmap, as sharp as it shows, again and again.
Com<ID2D1Brush> Drawing::pattern(const Node &n, double o, const Look &s, const Box &b, const Easy &c) {
    const Node *has = &n;
    for (int i = 0; has && i < 16 && has->kids.empty(); i++) has = href(*has);
    const bool user = of(&n, "patternUnits") == "userSpaceOnUse", boxed = of(&n, "patternContentUnits") == "objectBoundingBox";
    if (!has || has->kids.empty() || ((!user || boxed) && (b.null() || b.w <= 0 || b.h <= 0))) return nullptr;
    const Box cell = boxIn(n, b, user, s, "0", "0");
    if (cell.w <= 0 || cell.h <= 0) return nullptr;
    const auto v = boxOf(of(&n, "viewBox"));
    const M in = v ? fitted(*v, {0, 0, cell.w, cell.h}, of(&n, "preserveAspectRatio")) : boxed ? M{b.w, 0, 0, b.h, b.x - cell.x, b.y - cell.y} : moved(-cell.x, -cell.y);
    const M place = then(moved(cell.x, cell.y), transformOf(of(&n, "patternTransform"))), m = then(place, c.m);
    if (m.area() < 1e-12) return nullptr;
    const double w = std::clamp(std::ceil(cell.w * m.sx() - 0.01), 1.0, 4096.0), h = std::clamp(std::ceil(cell.h * m.sy() - 0.01), 1.0, 4096.0);
    Aside a;
    if (!aside(a, {0, 0, w, h}, {c.dc, {}, {0, 0, w, h}})) return nullptr;
    if (enter(has)) {
        a.in.m = then(in, sized(w / cell.w, h / cell.h));
        const Size was = view;
        if (v) view = {float(v->w), float(v->h)};
        drawKids(*has, natural(has), a.in);
        view = was;
        leave(has);
    }
    Com<ID2D1BitmapBrush1> brush;
    if (auto *tile = a.done()) c.dc->CreateBitmapBrush(tile, D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_INTERPOLATION_MODE_LINEAR), D2D1::BrushProperties(float(o), then(sized(cell.w / w, cell.h / h), place).d2d()), &brush);
    return brush;
}
Com<ID2D1Brush> Drawing::brushOf(const Paint &p, double o, const Look &s, const Box &b, const Easy &c) {
    if (p.kind == NONE || o <= 0) return nullptr;
    if (p.kind == REF) {
        const Node *n = file->id(p.ref);
        if (n && n->is("pattern")) return pattern(*n, o, s, b, c);
        if (n && (n->is("linearGradient") || n->is("radialGradient"))) return gradient(*n, o, s, b, c);
        if (p.ink.a <= 0) return nullptr;
    }
    return solid(p.kind == CURRENT ? s.color : p.ink, o, c);
}
void Drawing::fill(const Path &p, bool even, const Paint &by, double o, const Look &s, const Box &b, const Easy &c) {
    if (p.empty()) return;
    const auto brush = brushOf(by, o, s, b, c);
    const auto g = brush ? p.geometry(factory, even) : nullptr;
    if (!g) return;
    c.dc->SetTransform(c.m.d2d());
    c.dc->FillGeometry(g.Get(), brush.Get());
}
void Drawing::stroke(const Path &path, const Node &n, const Look &s, const Box &b, const Easy &c0) {
    if (s.stroke.kind == NONE || s.width <= 0 || s.strokeOpacity <= 0 || path.empty()) return;
    Easy c = c0;
    std::vector<double> dash;
    double sum = 0, width = s.width, dashAt = s.dashAt;
    for (size_t at = 0; at < s.dashes.size() && dash.size() < 32;) {
        while (at < s.dashes.size() && (blank(s.dashes[at]) || s.dashes[at] == ',')) at++;
        size_t to = at;
        while (to < s.dashes.size() && !blank(s.dashes[to]) && s.dashes[to] != ',') to++;
        if (to > at) { dash.push_back(std::max(0.0, length(s.dashes.substr(at, to - at), view.w, s.size, 0))); sum += dash.back(); }
        at = to;
    }
    if (dash.size() & 1) { const auto once = dash; dash.insert(dash.end(), once.begin(), once.end()); }
    // So many dashes would never end.
    if (const Box r = path.bounds(); sum <= 0 || r.null() || (r.w + r.h) / sum > 100000) dash.clear();
    // Points a line never leaves are drawn as its ends are. Direct2D may leave them out.
    Path p, dots;
    for (size_t i = 0, at = 0; i < path.steps.size();) {
        size_t to = i, end = at;
        Box r;
        do { const size_t k = path.steps[to] == Path::CURVE ? 3 : path.steps[to] == Path::CLOSE ? 0 : 1; for (size_t j = 0; j < k; j++) r.add(path.points[end + j]); end += k; to++; } while (to < path.steps.size() && path.steps[to] != Path::MOVE);
        const bool dot = r.w < 1e-9 && r.h < 1e-9;
        if (dot && to - i > 1) {
            const double k = width / 2;
            if (s.cap == D2D1_CAP_STYLE_ROUND) dots.ellipse({r.x, r.y}, k, k); else if (s.cap == D2D1_CAP_STYLE_SQUARE) dots.rect({r.x - k, r.y - k, width, width});
        }
        if (!dot) {
            p.steps.insert(p.steps.end(), path.steps.begin() + ptrdiff_t(i), path.steps.begin() + ptrdiff_t(to));
            p.points.insert(p.points.end(), path.points.begin() + ptrdiff_t(at), path.points.begin() + ptrdiff_t(end));
        }
        i = to; at = end;
    }
    const auto brush = brushOf(s.stroke, s.strokeOpacity, s, b, c);
    if (!brush) return;
    if (n["vector-effect"] == "non-scaling-stroke" && c.m.area() > 1e-12 && s.stroke.kind != REF) {
        p = p.through(c.m);
        dots = {};
        c.m = {};
        width *= base; dashAt *= base;
        for (double &d : dash) d *= base;
    }
    c.dc->SetTransform(c.m.d2d());
    if (!dots.empty()) if (auto g = dots.geometry(factory, false)) c.dc->FillGeometry(g.Get(), brush.Get());
    const auto g = p.empty() ? nullptr : p.geometry(factory, false);
    if (!g) return;
    std::vector<float> dashes;
    for (double d : dash) dashes.push_back(float(d / width));
    Com<ID2D1StrokeStyle1> how;
    factory->CreateStrokeStyle(D2D1::StrokeStyleProperties1(s.cap, s.cap, s.cap, s.join, float(s.miter), dashes.empty() ? D2D1_DASH_STYLE_SOLID : D2D1_DASH_STYLE_CUSTOM, float(dashAt / width)), dashes.empty() ? nullptr : dashes.data(), UINT32(dashes.size()), &how);
    c.dc->DrawGeometry(g.Get(), brush.Get(), float(width), how.Get());
}

// ---- Clips and masks

/// `area` is in the units of `c`. False when there is no room for it, or nothing of it shows.
bool Drawing::aside(Aside &a, const Box &area, const Easy &c) {
    Box r = shared(c.m.box(area), c.clip);
    if (r.null()) return false;
    const double x = std::floor(r.x), y = std::floor(r.y), w = std::ceil(r.right()) - x, h = std::ceil(r.bottom()) - y;
    if (w * h + layers > MOST_LAYERS || w > 8192 || h > 8192) return false;
    if (FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &a.dc))
        || FAILED(a.dc->CreateBitmap({UINT32(w), UINT32(h)}, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, FORMAT, 96, 96), &a.bitmap))) return false;
    a.dc->SetTarget(a.bitmap.Get());
    a.dc->BeginDraw();
    a.dc->Clear(D2D1::ColorF(0, 0));
    a.drawing = true;
    a.place = {x, y, w, h};
    a.in = {a.dc.Get(), then(c.m, moved(-x, -y)), {0, 0, w, h}};
    a.count = &layers;
    layers += a.pixels = w * h;
    return true;
}
/// Draws `what` with what lies around it.
void Drawing::through(const Easy &c, const Around &a, const Fn &what) {
    Easy in = c;
    if (!a.clipBox.null()) in.clip = shared(in.clip, a.clipBox);
    if (a.mask) in.clip = shared(in.clip, a.maskAt);
    if (in.clip.null()) return;
    auto layered = [&](ID2D1DeviceContext *dc, P by, const std::function<void()> &draw) {
        int open = 0;
        if (a.clip) {
            dc->SetTransform(D2D1::IdentityMatrix());
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), a.clip.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, then(a.clipAt, moved(by.x, by.y)).d2d()), nullptr);
            open++;
        }
        if (a.mask || a.opacity < 1) {
            Com<ID2D1ImageBrush> brush;
            const Box r = moved(by.x, by.y).box(a.maskAt);
            if (a.mask) dc->CreateImageBrush(a.mask.Get(), D2D1::ImageBrushProperties({0, 0, float(a.maskAt.w), float(a.maskAt.h)}), D2D1::BrushProperties(1, D2D1::Matrix3x2F::Translation(float(r.x), float(r.y))), &brush);
            dc->SetTransform(D2D1::IdentityMatrix());
            dc->PushLayer(D2D1::LayerParameters1(a.mask ? rectOf(r) : D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), float(a.opacity), brush.Get()), nullptr);
            open++;
        }
        draw();
        while (open--) dc->PopLayer();
    };
    if (!file->blends) return layered(c.dc, {}, [&] { what(in); });
    // Apart, and then put onto what is there.
    Aside whole;
    const M back = in.m.inverse();
    if (in.m.area() < 1e-12 || !aside(whole, back.box(in.clip), in)) return;
    what(whole.in);
    auto *drawn = whole.done();
    if (!drawn) return;
    const P at{whole.place.x, whole.place.y};
    const D2D1_POINT_2F to{float(at.x), float(at.y)};
    if (a.mode < 0) return layered(c.dc, {}, [&] { c.dc->SetTransform(D2D1::IdentityMatrix()); c.dc->DrawImage(drawn, to); });
    Aside cut;
    if (!aside(cut, back.box(whole.place), in)) return;
    layered(cut.dc.Get(), {-cut.place.x, -cut.place.y}, [&] { cut.dc->SetTransform(D2D1::IdentityMatrix()); cut.dc->DrawImage(drawn, D2D1::Point2F(float(at.x - cut.place.x), float(at.y - cut.place.y))); });
    auto *top = cut.done();
    if (!top) return;
    c.dc->SetTransform(D2D1::IdentityMatrix());
    const D2D1_POINT_2F over{float(cut.place.x), float(cut.place.y)};
    if (a.mode == PLUS) { c.dc->DrawImage(top, over, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_PLUS); return; }
    Com<ID2D1Bitmap1> behind;
    Com<ID2D1Effect> mix;
    const D2D1_POINT_2U zero{0, 0};
    const D2D1_RECT_U from{UINT32(cut.place.x), UINT32(cut.place.y), UINT32(cut.place.right()), UINT32(cut.place.bottom())};
    if (FAILED(c.dc->CreateBitmap({UINT32(cut.place.w), UINT32(cut.place.h)}, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, FORMAT, 96, 96), &behind)) || FAILED(behind->CopyFromRenderTarget(&zero, c.dc, &from))
        || FAILED(c.dc->CreateEffect(CLSID_D2D1Blend, &mix))) { c.dc->DrawImage(top, over); return; }
    mix->SetInput(0, behind.Get());
    mix->SetInput(1, top);
    mix->SetValue(D2D1_BLEND_PROP_MODE, D2D1_BLEND_MODE(a.mode));
    c.dc->DrawImage(mix.Get(), over, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_BOUNDED_SOURCE_COPY);
}
/// Draws `what` as far as a rectangle goes.
void Drawing::within_(const Easy &c, const Box &r, const Fn &what) {
    Easy in = c;
    in.clip = shared(c.clip, c.m.box(r));
    if (in.clip.null()) return;
    if (!file->blends && c.m.level()) {
        c.dc->SetTransform(c.m.d2d());
        c.dc->PushAxisAlignedClip(rectOf(r), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        what(in);
        c.dc->PopAxisAlignedClip();
        return;
    }
    // All of it shows anyway.
    if (const Box all = c.m.box(r); c.m.level() && all.x <= c.clip.x + 0.01 && all.y <= c.clip.y + 0.01 && all.right() >= c.clip.right() - 0.01 && all.bottom() >= c.clip.bottom() - 0.01) return what(in);
    Around a;
    Com<ID2D1RectangleGeometry> g;
    if (FAILED(factory->CreateRectangleGeometry(rectOf(r), &g))) return;
    a.clip = g; a.clipAt = c.m; a.clipBox = c.m.box(r);
    through(c, a, what);
}

/// What a clip path leaves open, in the space of what it clips; null when it cannot be followed. `finest` is how large a
/// step of its curves may be there.
Com<ID2D1Geometry> Drawing::clip(const Node &node, const Box &b, double finest) {
    if (!enter(&node)) return nullptr;
    auto joined = [&](Com<ID2D1Geometry> p, Com<ID2D1Geometry> q, D2D1_COMBINE_MODE how) {
        Com<ID2D1PathGeometry> g;
        Com<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) return p;
        const bool done = SUCCEEDED(p->CombineWithGeometry(q.Get(), how, nullptr, float(finest), sink.Get()));
        return SUCCEEDED(sink->Close()) && done ? Com<ID2D1Geometry>(g) : p;
    };
    Com<ID2D1Geometry> all;
    const Look s = natural(&node);
    M m = transformOf(node["transform"]);
    if (node["clipPathUnits"] == "objectBoundingBox") m = b.null() ? sized(0, 0) : then(m, into(b));
    for (auto *k : node.kids) {
        if (k->tag.empty() || (*k)["display"] == "none" || ++visits > MOST_VISITS) continue;
        Look t = inside(s, *k);
        const Node *from = k;
        M at = m;
        if (k->is("use")) {
            if (!(from = href(*k))) continue;
            at = then(then(moved(x(*k, "x", t), y(*k, "y", t)), transformOf((*k)["transform"])), m);
            t = inside(t, *from);
        }
        Path p;
        if (t.hidden || !shape(*from, t, p) || p.empty()) continue;
        Com<ID2D1Geometry> g = p.through(then(transformOf((*from)["transform"]), at)).geometry(factory, t.clipEvenOdd);
        if (!g) continue;
        if (const Node *more = file->id(named((*k)["clip-path"])); more && more->is("clipPath"))
            if (auto q = clip(*more, bounds(*k, s, true), finest)) {
                // It is told in the units of the shape.
                Com<ID2D1TransformedGeometry> there;
                if (SUCCEEDED(factory->CreateTransformedGeometry(q.Get(), at.d2d(), &there))) g = joined(g, there, D2D1_COMBINE_MODE_INTERSECT);
            }
        all = all ? joined(all, g, D2D1_COMBINE_MODE_UNION) : g;
    }
    if (const Node *more = file->id(named(node["clip-path"])); all && more && more->is("clipPath")) if (auto q = clip(*more, b, finest)) all = joined(all, q, D2D1_COMBINE_MODE_INTERSECT);
    if (!all) all = Path().geometry(factory, false);
    leave(&node);
    return all;
}

/// Lets through what a mask is bright in. False when nothing is left to draw.
bool Drawing::mask(const Node &n, const Box &b, const Look &s, const Easy &c, Around &to) {
    const bool user = n["maskUnits"] == "userSpaceOnUse", boxed = n["maskContentUnits"] == "objectBoundingBox";
    if ((!user || boxed) && b.null()) return false;
    Aside a;
    if (!aside(a, boxIn(n, b, user, s, "-0.1", "1.2"), c)) return false;
    if (enter(&n)) {
        Around more;
        const Node *also = file->id(named(n["mask"]));
        if (!also || !also->is("mask") || mask(*also, b, s, a.in, more))
            through(a.in, more, [&](const Easy &in) { Easy k = in; if (boxed) k.m = then(into(b), k.m); drawKids(n, natural(&n), k); });
        leave(&n);
    }
    ID2D1Bitmap1 *drawn = a.done();
    if (!drawn) return false;
    to.maskAt = a.place;
    if (n["mask-type"] == "alpha") { to.mask = drawn; return true; }
    // How bright it is, as it stands there, becomes how much shows.
    Com<ID2D1Effect> light;
    if (FAILED(c.dc->CreateEffect(CLSID_D2D1ColorMatrix, &light))) return false;
    D2D1_MATRIX_5X4_F x{};
    x._14 = 0.2126f; x._24 = 0.7152f; x._34 = 0.0722f;
    light->SetInput(0, drawn);
    light->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, x);
    light->SetValue(D2D1_COLORMATRIX_PROP_ALPHA_MODE, D2D1_COLORMATRIX_ALPHA_MODE_STRAIGHT);
    light->GetOutput(&to.mask);
    return to.mask != nullptr;
}

// ---- Filters

/// `blur(2px)` and `drop-shadow(1px 2px 2px #0008)` as the filters they stand for; null for other functions.
std::unique_ptr<File> Drawing::written(Text t) {
    std::string xml = "<svg><filter color-interpolation-filters='sRGB' x='-50%' y='-50%' width='200%' height='200%'>";
    bool any = false;
    for (size_t at = 0;;) {
        const size_t open = t.find('(', at);
        if (open == t.npos) break;
        const Text what = trim(t.substr(at, open - at));
        size_t to = open + 1;
        for (int deep = 1; to < t.size(); to++) { deep += t[to] == '(' ? 1 : t[to] == ')' ? -1 : 0; if (!deep) break; }
        const Text in = t.substr(open + 1, to - open - 1);
        at = std::min(to + 1, t.size());
        if (what == "blur") xml += "<feGaussianBlur stdDeviation='" + std::to_string(length(in, 0, 16, 0)) + "'/>";
        else if (what == "drop-shadow") {
            // Its lengths, and its color before or after them.
            std::vector<double> lengths;
            std::string color;
            for (size_t i = 0; i < in.size();) {
                while (i < in.size() && blank(in[i])) i++;
                size_t end = i;
                for (int deep = 0; end < in.size() && (deep || !blank(in[end])); end++) deep += in[end] == '(' ? 1 : in[end] == ')' ? -1 : 0;
                const Text word = in.substr(i, end - i);
                i = end;
                if (word.empty()) continue;
                if (strchr("0123456789.-+", word[0])) lengths.push_back(length(word, 0, 16, 0)); else color = word;
            }
            if (lengths.size() < 2) return nullptr;
            xml += "<feDropShadow dx='" + std::to_string(lengths[0]) + "' dy='" + std::to_string(lengths[1]) + "' stdDeviation='" + std::to_string(lengths.size() > 2 ? lengths[2] : 0) + "'";
            if (!color.empty() && color.find_first_of("'<&") == color.npos) xml += " flood-color='" + color + "'";
            xml += "/>";
        } else return nullptr;
        any = true;
    }
    return any ? parse(xml + "</filter></svg>") : nullptr;
}

/// The steps of a filter as effects of Direct2D.
struct Steps {
    ID2D1DeviceContext *dc;
    double sx, sy;
    Box full;
    bool linear;
    Ink color;
    using I = Com<ID2D1Image>;

    I made(const Com<ID2D1Effect> &e) const { I i; if (e) e->GetOutput(&i); return i; }
    Com<ID2D1Effect> effect(REFCLSID id, std::initializer_list<I> in) const {
        Com<ID2D1Effect> e;
        if (FAILED(dc->CreateEffect(id, &e))) return nullptr;
        UINT32 n = 0;
        if (in.size() > 2) e->SetInputCount(UINT32(in.size()));
        for (auto &i : in) e->SetInput(n++, i.Get());
        return e;
    }
    I cut(const I &i) const {
        auto e = effect(CLSID_D2D1Crop, {i});
        if (e) e->SetValue(D2D1_CROP_PROP_RECT, D2D1::Vector4F(0, 0, float(full.w), float(full.h)));
        return e ? made(e) : i;
    }
    I turned(const I &i, const Matrix &m) const {
        auto e = effect(CLSID_D2D12DAffineTransform, {i});
        if (e) { e->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, m); e->SetValue(D2D1_2DAFFINETRANSFORM_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT); }
        return e ? made(e) : i;
    }
    I soft(const I &i, double x, double y) const {
        x *= sx; y *= sy;
        if (x <= 0 && y <= 0) return i;
        // Uneven: blurred evenly in a space stretched to fit. One wider than the effect goes is made smaller for it.
        const double most = std::max(x, y), k = std::min(1.0, 200 / most), kx = std::min(most / std::max(x, 0.05), 8.0) * k, ky = std::min(most / std::max(y, 0.05), 8.0) * k;
        const bool even = std::abs(kx - 1) < 0.01 && std::abs(ky - 1) < 0.01;
        auto e = effect(CLSID_D2D1GaussianBlur, {even ? i : turned(i, D2D1::Matrix3x2F::Scale(float(kx), float(ky)))});
        if (!e) return i;
        e->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, float(most * k));
        return cut(even ? made(e) : turned(made(e), D2D1::Matrix3x2F::Scale(float(1 / kx), float(1 / ky))));
    }
    I put(const I &top, const I &under, D2D1_COMPOSITE_MODE how) const {
        auto e = effect(CLSID_D2D1Composite, {under, top});
        if (e) e->SetValue(D2D1_COMPOSITE_PROP_MODE, how);
        return cut(made(e));
    }
    /// Rows are what comes out, columns red, green, blue, alpha and one, as in the file.
    I matrix(const I &i, const double (&x)[20]) const {
        D2D1_MATRIX_5X4_F m;
        for (int row = 0; row < 4; row++) for (int k = 0; k < 5; k++) m.m[k][row] = float(x[row * 5 + k]);
        auto e = effect(CLSID_D2D1ColorMatrix, {cut(i)});
        if (!e) return i;
        e->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, m);
        e->SetValue(D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, TRUE);
        return cut(made(e));
    }
    I flood(const Node &k) const {
        const Text t = k["flood-color"];
        Ink v = sameWord(t, "currentColor") ? color : ink(t).value_or(Ink());
        const double o = std::clamp(v.a * share(k["flood-opacity"], 1), 0.0, 1.0);
        if (linear) for (double *one : {&v.r, &v.g, &v.b}) *one = *one <= 0.04045 ? *one / 12.92 : std::pow((*one + 0.055) / 1.055, 2.4);
        auto e = effect(CLSID_D2D1Flood, {});
        if (e) e->SetValue(D2D1_FLOOD_PROP_COLOR, D2D1::Vector4F(float(v.r), float(v.g), float(v.b), 1));
        auto less = effect(CLSID_D2D1Opacity, {made(e)});
        if (less) less->SetValue(D2D1_OPACITY_PROP_OPACITY, float(o));
        return cut(made(less));
    }
    I grown(I i, double x, double y, bool more) const {
        // The effect goes 100 pixels at most, so it is taken several times.
        int xs = int(std::lround(x)), ys = int(std::lround(y));
        while (xs > 0 || ys > 0) {
            const int a = std::min(xs, 49), b = std::min(ys, 49);
            auto e = effect(CLSID_D2D1Morphology, {i});
            if (!e) return i;
            e->SetValue(D2D1_MORPHOLOGY_PROP_MODE, more ? D2D1_MORPHOLOGY_MODE_DILATE : D2D1_MORPHOLOGY_MODE_ERODE);
            e->SetValue(D2D1_MORPHOLOGY_PROP_WIDTH, UINT32(2 * a + 1));
            e->SetValue(D2D1_MORPHOLOGY_PROP_HEIGHT, UINT32(2 * b + 1));
            i = cut(made(e));
            xs -= a; ys -= b;
        }
        return i;
    }
    I lit(const I &i, bool toLinear) const {
        Com<ID2D1ColorContext> plain, light;
        auto e = effect(CLSID_D2D1ColorManagement, {i});
        if (!e || FAILED(dc->CreateColorContext(D2D1_COLOR_SPACE_SRGB, nullptr, 0, &plain)) || FAILED(dc->CreateColorContext(D2D1_COLOR_SPACE_SCRGB, nullptr, 0, &light))) return i;
        e->SetValue(D2D1_COLORMANAGEMENT_PROP_SOURCE_COLOR_CONTEXT, (toLinear ? plain : light).Get());
        e->SetValue(D2D1_COLORMANAGEMENT_PROP_DESTINATION_COLOR_CONTEXT, (toLinear ? light : plain).Get());
        return made(e);
    }
};

/// What an `feFunc` makes of values from 0 to 1.
static std::vector<float> table(const Node &e) {
    std::vector<float> out;
    const Text type = e["type"];
    const auto v = numbers(e["tableValues"], 256);
    auto get = [&](Text k, double none) { return length(e[k], 1, 1, none); };
    const double slope = get("slope", 1), up = get("intercept", 0), high = get("amplitude", 1), power = get("exponent", 1), offset = get("offset", 0);
    if (type == "table" && v.size() > 1) for (double one : v) out.push_back(float(one));
    else if (type == "linear" || type == "gamma" || ((type == "discrete" || type == "table") && !v.empty())) for (int i = 0; i < 256; i++) {
        const double x = i / 255.0;
        out.push_back(float(std::clamp(type == "linear" ? slope * x + up : type == "gamma" ? high * std::pow(x, power) + offset : v[std::min(size_t(x * v.size()), v.size() - 1)], 0.0, 1.0)));
    }
    return out;
}

/// Draws `what` into a bitmap and shows it as a filter leaves it. A filter with a step not known here is not used.
void Drawing::filter(const Node &f, const Box &b, const Look &s, const Easy &c, const Fn &what) {
    static const std::set<Text> known = {"feGaussianBlur", "feOffset", "feFlood", "feColorMatrix", "feComposite", "feBlend", "feMerge", "feDropShadow", "feMorphology", "feComponentTransfer"};
    bool all = !f.kids.empty() && f.kids.size() < 64 && !b.null();
    for (auto *k : f.kids) if (!k->tag.empty() && !known.count(k->tag)) all = false;
    const bool boxed = f["primitiveUnits"] == "objectBoundingBox";
    Aside a, out;
    if (!all || !aside(a, boxIn(f, b, f["filterUnits"] == "userSpaceOnUse", s, "-0.1", "1.2"), c)) return what(c);
    what(a.in);
    ID2D1Bitmap1 *drawn = a.done();
    if (!drawn || !aside(out, {0, 0, a.place.w, a.place.h}, {c.dc, {}, {0, 0, a.place.w, a.place.h}})) return;
    // Steps are taken with more than a byte a color, or dark ones would show them.
    D2D1_RENDERING_CONTROLS controls;
    out.dc->GetRenderingControls(&controls);
    controls.bufferPrecision = D2D1_BUFFER_PRECISION_16BPC_FLOAT;
    out.dc->SetRenderingControls(controls);
    const M m = c.m;
    const Text said = f["color-interpolation-filters"];
    const Steps st{out.dc.Get(), m.sx() * (boxed ? b.w : 1), m.sy() * (boxed ? b.h : 1), {0, 0, a.place.w, a.place.h}, said.empty() ? s.linear : said != "sRGB", s.color};
    using I = Steps::I;
    const I source = st.cut(st.linear ? st.lit(I(drawn), true) : I(drawn));
    static const double SHADE[20] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0};
    static const double NOTHING[20] = {};
    std::map<Text, I> made;
    made["SourceGraphic"] = source;
    made["SourceAlpha"] = st.matrix(source, SHADE);
    const I none = st.matrix(source, NOTHING);
    for (Text k : {"BackgroundImage", "BackgroundAlpha", "BackgroundImageFix", "FillPaint", "StrokePaint"}) made[k] = none;
    I last = source;
    auto input = [&](const Node &n, Text key) { auto it = n.has(key) ? made.find(n[key]) : made.end(); return it == made.end() ? last : it->second; };
    auto deviations = [&](const Node &k, double none) { auto v = numbers(k["stdDeviation"], 2); const double x = v.empty() ? none : std::max(0.0, v[0]); return P{x, v.size() > 1 ? std::max(0.0, v[1]) : x}; };
    for (auto *n : f.kids) {
        if (n->tag.empty()) continue;
        const Node &k = *n;
        const I in = input(k, "in"), back = input(k, "in2");
        I to = in;
        if (k.is("feGaussianBlur")) { const P d = deviations(k, 0); to = st.soft(in, d.x, d.y); }
        else if (k.is("feOffset") || k.is("feDropShadow")) {
            const bool shadow = k.is("feDropShadow");
            // Offsets go with the picture.
            const M turn{m.a, m.b, m.c, m.d, 0, 0};
            const P by = turn(P{length(k["dx"], 1, s.size, shadow ? 2 : 0) * (boxed ? b.w : 1), length(k["dy"], 1, s.size, shadow ? 2 : 0) * (boxed ? b.h : 1)});
            const Matrix go = D2D1::Matrix3x2F::Translation(float(by.x), float(by.y));
            if (!shadow) to = st.cut(st.turned(in, go));
            else { const P d = deviations(k, 2); to = st.put(in, st.put(st.flood(k), st.cut(st.turned(st.soft(in, d.x, d.y), go)), D2D1_COMPOSITE_MODE_SOURCE_IN), D2D1_COMPOSITE_MODE_SOURCE_OVER); }
        } else if (k.is("feFlood")) to = st.flood(k);
        else if (k.is("feMerge")) { to = none; for (auto *e : k.kids) if (!e->tag.empty()) to = st.put(input(*e, "in"), to, D2D1_COMPOSITE_MODE_SOURCE_OVER); }
        else if (k.is("feBlend")) {
            const int mode = modeOf(k["mode"]);
            if (mode < 0 || mode == PLUS) to = st.put(in, back, D2D1_COMPOSITE_MODE_SOURCE_OVER);
            else if (auto e = st.effect(CLSID_D2D1Blend, {back, in})) { e->SetValue(D2D1_BLEND_PROP_MODE, D2D1_BLEND_MODE(mode)); to = st.cut(st.made(e)); }
        } else if (k.is("feComposite")) {
            const Text op = k["operator"];
            if (op == "arithmetic") {
                auto e = st.effect(CLSID_D2D1ArithmeticComposite, {in, back});
                if (e) {
                    auto get = [&](Text name) { return float(length(k[name], 1, 1, 0)); };
                    e->SetValue(D2D1_ARITHMETICCOMPOSITE_PROP_COEFFICIENTS, D2D1::Vector4F(get("k1"), get("k2"), get("k3"), get("k4")));
                    e->SetValue(D2D1_ARITHMETICCOMPOSITE_PROP_CLAMP_OUTPUT, TRUE);
                    // No color is more than its alpha.
                    static const double SAME[20] = {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0};
                    to = st.matrix(st.made(e), SAME);
                }
            } else to = st.put(in, back, op == "in" ? D2D1_COMPOSITE_MODE_SOURCE_IN : op == "out" ? D2D1_COMPOSITE_MODE_SOURCE_OUT : op == "atop" ? D2D1_COMPOSITE_MODE_SOURCE_ATOP : op == "xor" ? D2D1_COMPOSITE_MODE_XOR : op == "lighter" ? D2D1_COMPOSITE_MODE_PLUS : D2D1_COMPOSITE_MODE_SOURCE_OVER);
        } else if (k.is("feColorMatrix")) {
            double x[20] = {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0};
            const Text type = k["type"];
            const auto v = numbers(k["values"], 20);
            auto three = [&](std::initializer_list<double> t) { int i = 0; for (double one : t) { x[i / 3 * 5 + i % 3] = one; i++; } };
            if (type.empty() || type == "matrix") { if (v.size() == 20) std::copy(v.begin(), v.end(), x); }
            else if (type == "saturate") {
                const double q = v.empty() ? 1 : v[0];
                three({0.213 + 0.787 * q, 0.715 - 0.715 * q, 0.072 - 0.072 * q, 0.213 - 0.213 * q, 0.715 + 0.285 * q, 0.072 - 0.072 * q, 0.213 - 0.213 * q, 0.715 - 0.715 * q, 0.072 + 0.928 * q});
            } else if (type == "hueRotate") {
                const double g = (v.empty() ? 0 : v[0]) * PI / 180, q = std::cos(g), z = std::sin(g);
                three({0.213 + q * 0.787 - z * 0.213, 0.715 - q * 0.715 - z * 0.715, 0.072 - q * 0.072 + z * 0.928, 0.213 - q * 0.213 + z * 0.143, 0.715 + q * 0.285 + z * 0.140, 0.072 - q * 0.072 - z * 0.283, 0.213 - q * 0.213 - z * 0.787, 0.715 - q * 0.715 + z * 0.715, 0.072 + q * 0.928 + z * 0.072});
            } else if (type == "luminanceToAlpha") { std::fill(x, x + 20, 0); x[15] = 0.2125; x[16] = 0.7154; x[17] = 0.0721; }
            to = st.matrix(in, x);
        } else if (k.is("feMorphology")) {
            const auto v = numbers(k["radius"], 2);
            const double x = v.empty() ? 0 : v[0] * st.sx, y = (v.empty() ? 0 : v.size() > 1 ? v[1] : v[0]) * st.sy;
            if (x > 0 && y > 0 && std::max(x, y) < 200) to = st.grown(in, x, y, k["operator"] == "dilate");
        } else if (k.is("feComponentTransfer")) {
            if (auto e = st.effect(CLSID_D2D1TableTransfer, {in})) {
                for (auto *one : k.kids) {
                    const int i = one->is("feFuncR") ? 0 : one->is("feFuncG") ? 1 : one->is("feFuncB") ? 2 : one->is("feFuncA") ? 3 : -1;
                    if (const auto t = i < 0 ? std::vector<float>() : table(*one); !t.empty()) e->SetValue(UINT32(i * 2), reinterpret_cast<const BYTE *>(t.data()), UINT32(t.size() * 4));
                }
                e->SetValue(D2D1_TABLETRANSFER_PROP_CLAMP_OUTPUT, TRUE);
                to = st.cut(st.made(e));
            }
        }
        if (!to) to = in;
        last = to;
        if (k.has("result")) made[k["result"]] = to;
    }
    out.dc->DrawImage((st.linear ? st.lit(last, false) : last).Get());
    if (auto *done = out.done()) { c.dc->SetTransform(D2D1::IdentityMatrix()); c.dc->DrawImage(done, D2D1::Point2F(float(a.place.x), float(a.place.y))); }
}

// ---- Drawing

void Drawing::drawKids(const Node &n, const Look &s, const Easy &c) {
    if (deep >= MOST_DEEP) return;
    Deeper d(deep);
    for (auto *k : n.kids) {
        if (visits > MOST_VISITS) break;
        if (!k->tag.empty()) drawOne(*k, s, c);
    }
}
/// What goes for every node: its place, clip, mask, opacity, blending and filter, around `what`.
void Drawing::drawNode(const Node &n, const Look &s, const Easy &c0, bool turns, bool soft, const Fn &what) {
    Easy c = c0;
    if (turns && n.has("transform")) c.m = then(transformOf(n["transform"]), c.m);
    auto wanted = [&](Text k, Text tag) { const Node *to = n.has(k) ? file->id(named(n[k])) : nullptr; return to && to->is(tag) ? to : nullptr; };
    const Node *clipBy = wanted("clip-path", "clipPath"), *maskBy = wanted("mask", "mask"), *filterBy = nullptr;
    std::unique_ptr<File> own;
    if (const Text f = trim(n["filter"]); soft && !f.empty() && f != "none") {
        if (starts(f, "url(")) filterBy = wanted("filter", "filter");
        else if ((own = written(f)) && !own->root->kids.empty()) filterBy = own->root->kids[0];
    }
    Around a;
    a.opacity = share(n["opacity"], 1);
    a.mode = modeOf(n["mix-blend-mode"]);
    if (a.opacity <= 0) return;
    if (!clipBy && !maskBy && !filterBy && a.opacity == 1 && a.mode < 0) return what(c);
    if (c.m.area() < 1e-12) return;
    const Box b = clipBy || maskBy || filterBy ? n.up ? bounds(n, natural(n.up), true) : boundsOfKids(n, s) : Box();
    if (clipBy) {
        a.clip = clip(*clipBy, b, 0.1 / std::sqrt(c.m.area()));
        if (a.clip) {
            D2D1_RECT_F r;
            // Nothing left open: nothing shows.
            if (FAILED(a.clip->GetBounds(c.m.d2d(), &r)) || !(r.right > r.left) || !(r.bottom > r.top)) return;
            a.clipAt = c.m;
            a.clipBox = {r.left, r.top, r.right - r.left, r.bottom - r.top};
        }
    }
    if (maskBy && !mask(*maskBy, b, s, c, a)) return;
    through(c, a, [&](const Easy &in) { if (filterBy) filter(*filterBy, b, s, in, what); else what(in); });
}
void Drawing::drawOne(const Node &n, const Look &up, const Easy &c) {
    static const std::set<Text> skipped = {"defs", "symbol", "clipPath", "mask", "marker", "pattern", "linearGradient", "radialGradient", "filter", "style", "title", "desc", "metadata", "script", "foreignObject", "stop"};
    if (++visits > MOST_VISITS || skipped.count(n.tag) || n["display"] == "none") return;
    const Look s = inside(up, n);
    drawNode(n, s, c, true, true, [&](const Easy &in) { body(n, s, in); });
}
void Drawing::body(const Node &n, const Look &s, const Easy &c) {
    if (n.is("g") || n.is("a")) return drawKids(n, s, c);
    if (n.is("use")) {
        Easy in = c;
        in.m = then(moved(x(n, "x", s), y(n, "y", s)), c.m);
        if (const Node *to = href(n); enter(to)) {
            if (to->is("symbol") || to->is("svg")) nested(*to, inside(s, *to), n["width"], n["height"], in); else drawOne(*to, s, in);
            leave(to);
        }
        return;
    }
    if (n.is("svg")) {
        Easy in = c;
        in.m = then(moved(x(n, "x", s), y(n, "y", s)), c.m);
        return nested(n, s, {}, {}, in);
    }
    if (n.is("switch")) {
        for (auto *k : n.kids) if (!k->tag.empty() && !k->has("requiredExtensions") && !k->is("foreignObject")) { Deeper d(deep); return drawOne(*k, s, c); }
        return;
    }
    if (n.is("image")) { if (!s.hidden) picture(n, s, c); return; }
    if (n.is("text")) {
        const Words w = words(n, s);
        for (size_t i = 0; i < w.sets.size(); i++) {
            const Look &t = w.looks[i];
            if (t.hidden) continue;
            const M at = moved(w.places[i].x, w.places[i].y);
            const Path p = w.sets[i].path.through(at);
            if (t.strokeFirst) stroke(p, n, t, w.bounds, c);
            fill(p, false, t.fill, t.fillOpacity, t, w.bounds, c);
            if (!t.strokeFirst) stroke(p, n, t, w.bounds, c);
            for (auto &l : w.sets[i].colored) fill(l.path.through(at), false, l.plain ? t.fill : Paint{FLAT, l.ink, {}}, t.fillOpacity, t, w.bounds, c);
        }
        return;
    }
    Path p;
    if (s.hidden || !shape(n, s, p)) return;
    const Box b = p.bounds();
    const bool line = n.is("line");
    if (s.strokeFirst) stroke(p, n, s, b, c);
    if (!line) fill(p, s.evenOdd, s.fill, s.fillOpacity, s, b, c);
    if (!s.strokeFirst) stroke(p, n, s, b, c);
    if ((!s.markerStart.empty() || !s.markerMid.empty() || !s.markerEnd.empty()) && (line || n.is("path") || n.is("polyline") || n.is("polygon"))) markers(p, s, c);
}

/// A nested picture, or a symbol where `use` puts it.
void Drawing::nested(const Node &n, const Look &s, Text w, Text h, const Easy &c) {
    const Size was = view;
    const Box r{0, 0, length(w.empty() ? n["width"] : w, was.w, s.size, was.w), length(h.empty() ? n["height"] : h, was.h, s.size, was.h)};
    if (r.w <= 0 || r.h <= 0) return;
    auto draw = [&](const Easy &in) {
        Easy k = in;
        view = {float(r.w), float(r.h)};
        if (auto b = boxOf(n["viewBox"])) { k.m = then(fitted(*b, r, n["preserveAspectRatio"]), k.m); view = {float(b->w), float(b->h)}; }
        drawKids(n, s, k);
    };
    const Text over = n["overflow"];
    if (over == "visible" || over == "auto") draw(c); else within_(c, r, draw);
    view = was;
}

void Drawing::markers(const Path &p, const Look &s, const Easy &c) {
    const auto all = bends(p);
    for (size_t i = 0; i < all.size(); i++) {
        const Bend &b = all[i];
        const Node *m = file->id(i == 0 ? s.markerStart : i == all.size() - 1 ? s.markerEnd : s.markerMid);
        if (all.size() == 1 && !m) m = file->id(s.markerEnd);
        if (!m || !m->is("marker")) continue;
        const Text turns = (*m)["orient"];
        double a = length(turns, 0, 1, 0) * PI / 180;
        if (starts(turns, "auto")) {
            const double in = std::hypot(b.in.x, b.in.y), out = std::hypot(b.out.x, b.out.y);
            const P d{(in > 0 ? b.in.x / in : 0) + (out > 0 ? b.out.x / out : 0), (in > 0 ? b.in.y / in : 0) + (out > 0 ? b.out.y / out : 0)};
            a = std::hypot(d.x, d.y) < 1e-9 ? std::atan2(b.in.y, b.in.x) : std::atan2(d.y, d.x);
            if (i == 0 && turns == "auto-start-reverse") a += PI;
        }
        if (!enter(m)) continue;
        Look own = natural(m);
        own.marks = true;
        own.markFill = s.fill; own.markStroke = s.stroke; own.markColor = s.color;
        const double k = (*m)["markerUnits"] == "userSpaceOnUse" ? 1 : s.width;
        const Box r{0, 0, length((*m)["markerWidth"], view.w, own.size, 3), length((*m)["markerHeight"], view.h, own.size, 3)};
        if (r.w > 0 && r.h > 0 && k > 0) {
            const auto v = boxOf((*m)["viewBox"]);
            const M in = v ? fitted(*v, r, (*m)["preserveAspectRatio"]) : M();
            const P at = in(P{length((*m)["refX"], v ? v->w : r.w, 1, 0), length((*m)["refY"], v ? v->h : r.h, 1, 0)});
            Easy to = c;
            to.m = then(then(then(then(moved(-at.x, -at.y), sized(k, k)), turned(a)), moved(b.at.x, b.at.y)), c.m);
            auto draw = [&](const Easy &c) { Easy e = c; e.m = then(in, c.m); drawKids(*m, own, e); };
            if ((*m)["overflow"] == "visible") draw(to); else within_(to, r, draw);
        }
        leave(m);
    }
}

/// A picture within the file. What lies elsewhere is not loaded.
PixelsRef within(Text h) {
    const size_t at = h.find(";base64,");
    if (!starts(h, "data:") || at == h.npos || starts(h, "data:image/svg")) return nullptr;
    const std::string bytes = unbase64(h.substr(at + 8));
    std::string why;
    const auto head = headOf(bytes, why);
    if (!head || !head->w || !head->h) return nullptr;
    return shrunk(bytes, std::min(1.0, double(LONGEST) / std::max(head->w, head->h)), why);
}
void Drawing::picture(const Node &n, const Look &s, const Easy &c) {
    PixelsRef p = n.drawn;
    if (!p) {
        auto it = images.find(&n);
        if (it == images.end()) it = images.emplace(&n, svg::within(n["href"])).first;
        p = it->second;
    }
    if (!p) return;
    Com<ID2D1Bitmap1> bitmap;
    if (FAILED(c.dc->CreateBitmap({p->w, p->h}, p->bits.get(), UINT32(p->row()), D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, FORMAT, 96, 96), &bitmap))) return;
    const Box own{0, 0, double(p->w), double(p->h)};
    Box r{x(n, "x", s), y(n, "y", s), x(n, "width", s, -1), y(n, "height", s, -1)};
    if (r.w < 0) r.w = r.h >= 0 ? r.h * own.w / own.h : own.w;
    if (r.h < 0) r.h = r.w * own.h / own.w;
    if (r.w <= 0 || r.h <= 0) return;
    const Text how = n["image-rendering"];
    const auto fine = how == "pixelated" || how == "optimizeSpeed" ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC;
    within_(c, r, [&](const Easy &in) {
        in.dc->SetTransform(then(fitted(own, r, n["preserveAspectRatio"]), in.m).d2d());
        in.dc->DrawBitmap(bitmap.Get(), rectOf(own), 1, fine);
    });
}

// ---- The picture

bool Drawing::open() {
    const Node &root = *file->root;
    auto side = [&](Text k) { const Text t = trim(root[k]); return t == "auto" || (!t.empty() && t.back() == '%') ? 0 : length(t, 0, 16, 0); };
    double w = side("width"), h = side("height");
    if (auto b = boxOf(root["viewBox"])) {
        if (w <= 0 && h <= 0) { w = b->w; h = b->h; } else if (w <= 0) w = h * b->w / b->h; else if (h <= 0) h = w * b->h / b->w;
    } else if (w <= 0 || h <= 0) {
        // As far as what it draws.
        view = {float(w > 0 ? w : 100), float(h > 0 ? h : 100)};
        const Box all = boundsOfKids(root, inside(Look(), root));
        if (w <= 0) w = all.null() ? 0 : all.right();
        if (h <= 0) h = all.null() ? 0 : all.bottom();
    }
    if (!(w > 0 && h > 0) || w > 1e6 || h > 1e6) return false;
    size = {float(w), float(h)};
    // Files in the file are drawn now, for there is only one easel. Those in one another end soon.
    static thread_local int nested;
    if (nested < 3) for (int many = 0; auto &n : file->all) if (n.is("image")) {
        const Text t = n["href"];
        const size_t at = t.find(',');
        if (!starts(t, "data:image/svg") || at == t.npos || t.substr(0, at).find(";base64") == t.npos || ++many > 64) continue;
        nested++;
        if (auto one = Svg::read(unbase64(t.substr(at + 1)))) {
            const float k = std::min(1024 / std::max(one->size.w, one->size.h), 4.f);
            n.drawn = one->draw(uint32_t(std::max(one->size.w * k, 1.f)), uint32_t(std::max(one->size.h * k, 1.f)));
        }
        nested--;
    }
    return true;
}
std::shared_ptr<Pixels> Drawing::draw(uint32_t w, uint32_t h) {
    Easel e;
    if (!e || !w || !h) return nullptr;
    factory = e.factory; device = e.device;
    auto p = e.paint(w, h, [&] {
        const Node &root = *file->root;
        visits = 0; deep = 0; layers = 0;
        within.clear();
        const Box all{0, 0, size.w, size.h};
        Easy c{e.dc, sized(double(w) / size.w, double(h) / size.h), {0, 0, double(w), double(h)}};
        base = std::sqrt(c.m.area());
        view = size;
        if (auto b = boxOf(root["viewBox"])) { c.m = then(fitted(*b, all, root["preserveAspectRatio"]), c.m); view = {float(b->w), float(b->h)}; }
        const Look s = inside(Look(), root);
        drawNode(root, s, c, false, false, [&](const Easy &in) { drawKids(root, s, in); });
        e.dc->SetTransform(D2D1::IdentityMatrix());
    });
    images.clear();
    return p;
}
}
}

namespace vein::pics {
std::unique_ptr<Svg> Svg::read(std::string_view xml) {
    auto d = std::make_unique<svg::Drawing>();
    d->file = svg::parse(xml);
    if (!d->file || !d->open()) return nullptr;
    return d;
}
}
