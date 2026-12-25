// Adapted from other work and changed; see THIRD_PARTY.md.
//
// Paths, pens, gradients, recordings and words, for canvases, charts and the looks of nodes.
#include "draw.h"
#include "../text/layout.h"
#include <d2d1effects.h>
#include <list>
#include <unordered_map>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dxguid.lib")

namespace vein::art {

// ---- Numbers

Matrix times(const Matrix &a, const Matrix &b) { return *D2D1::Matrix3x2F::ReinterpretBaseType(&a) * *D2D1::Matrix3x2F::ReinterpretBaseType(&b); }
bool back(Matrix &m) { return D2D1::Matrix3x2F::ReinterpretBaseType(&m)->Invert(); }
Rect boxed(const Matrix &m, Rect r) {
    float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (Point c : {Point{r.x, r.y}, Point{r.x + r.w, r.y}, Point{r.x, r.y + r.h}, Point{r.x + r.w, r.y + r.h}}) {
        const Point p = put(m, c);
        x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}
float stretch(const Matrix &m) { return std::sqrt(std::abs(m._11 * m._22 - m._12 * m._21)); }
static D2D1_COLOR_F split(uint32_t n) { return {float(n >> 16 & 255) / 255, float(n >> 8 & 255) / 255, float(n & 255) / 255, float(n >> 24) / 255}; }
D2D1_COLOR_F Tone::of(VeinColor c) const {
    if ((on.light || on.dark) && c.light == words.light && c.dark == words.dark) c = on;
    return dark < 0 ? color(c) : split(argb(c, dark != 0));
}

// ---- Recordings

/// Contexts nobody draws with now. Nested recordings take one each.
static struct { uint32_t generation = 0; std::vector<Com<ID2D1DeviceContext>> free; } spare;

Recording::Recording(const Draw &d, bool bare) : generation(gfx().generation) {
    if (spare.generation != generation) { spare.free.clear(); spare.generation = generation; }
    if (!spare.free.empty()) { with = std::move(spare.free.back()); spare.free.pop_back(); }
    else if (FAILED(gfx().d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &with))) return;
    if (FAILED(with->CreateCommandList(&list))) return;
    Matrix m = PLAIN;
    if (!bare) d.dc->GetTransform(&m);
    with->SetTarget(list.Get());
    with->SetDpi(96 * d.scale, 96 * d.scale);
    with->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    with->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    with->BeginDraw();
    with->SetTransform(m);
}
Com<ID2D1CommandList> Recording::end() {
    if (!list) return nullptr;
    Com<ID2D1CommandList> done;
    HRESULT hr = with->EndDraw();
    with->SetTarget(nullptr);
    if (SUCCEEDED(hr)) hr = list->Close();
    if (SUCCEEDED(hr)) done = list;
    list.Reset();
    return done;
}
Recording::~Recording() {
    end();
    if (with && generation == spare.generation && spare.free.size() < 8) spare.free.push_back(std::move(with));
}
bool Taking::begin(Draw &d) {
    with = std::make_unique<Recording>(d);
    if (!*with) { with.reset(); return false; }
    before = std::exchange(d.dc, with->dc());
    picture = std::exchange(d.picture, true);
    return true;
}
Com<ID2D1Image> Taking::end(Draw &d) {
    if (!with) return nullptr;
    auto list = with->end();
    with.reset();
    d.dc = before;
    d.picture = picture;
    return list;
}
Com<ID2D1Effect> effect(ID2D1DeviceContext *dc, REFCLSID id, ID2D1Image *input) {
    Com<ID2D1Effect> e;
    if (FAILED(dc->CreateEffect(id, &e))) return nullptr;
    if (input) e->SetInput(0, input);
    return e;
}
Com<ID2D1Effect> effect(ID2D1DeviceContext *dc, REFCLSID id, ID2D1Effect *input) {
    auto e = effect(dc, id);
    if (e && input) e->SetInputEffect(0, input);
    return e;
}
Com<ID2D1Image> outputOf(ID2D1Effect *e) { Com<ID2D1Image> o; if (e) e->GetOutput(&o); return o; }

Com<ID2D1Bitmap1> below(Draw &d, Rect part, Point &corner) {
    if (d.picture || !d.window || d.sheet > 0) return nullptr;
    Com<ID2D1Image> target;
    Com<ID2D1Bitmap1> from, copy;
    d.dc->GetTarget(&target);
    if (!target || FAILED(target.As(&from))) return nullptr;
    const D2D1_SIZE_U all = from->GetPixelSize();
    auto pixel = [&](float v, uint32_t most) { return uint32_t(std::clamp(v * d.scale, 0.f, float(most))); };
    const D2D1_RECT_U r{pixel(part.x, all.width), pixel(part.y, all.height), pixel(part.x + part.w + 1, all.width), pixel(part.y + part.h + 1, all.height)};
    if (r.right <= r.left || r.bottom <= r.top) return nullptr;
    // What was drawn so far has to be in it.
    const auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, from->GetPixelFormat(), 96 * d.scale, 96 * d.scale);
    bool good = false;
    outside(d, [&] { good = SUCCEEDED(d.dc->Flush()) && SUCCEEDED(d.dc->CreateBitmap({r.right - r.left, r.bottom - r.top}, nullptr, 0, p, &copy)) && SUCCEEDED(copy->CopyFromBitmap(nullptr, from.Get(), &r)); });
    if (!good) return nullptr;
    corner = {r.left / d.scale, r.top / d.scale};
    return copy;
}

void blendIn(ID2D1DeviceContext *dc, ID2D1Image *image, uint32_t mode) {
    if (!image) return;
    static const D2D1_BLEND_MODE MIXES[16] = {D2D1_BLEND_MODE_MULTIPLY, D2D1_BLEND_MODE_MULTIPLY, D2D1_BLEND_MODE_SCREEN, D2D1_BLEND_MODE_OVERLAY, D2D1_BLEND_MODE_DARKEN, D2D1_BLEND_MODE_LIGHTEN, D2D1_BLEND_MODE_COLOR_DODGE,
        D2D1_BLEND_MODE_COLOR_BURN, D2D1_BLEND_MODE_SOFT_LIGHT, D2D1_BLEND_MODE_HARD_LIGHT, D2D1_BLEND_MODE_DIFFERENCE, D2D1_BLEND_MODE_EXCLUSION, D2D1_BLEND_MODE_HUE, D2D1_BLEND_MODE_SATURATION, D2D1_BLEND_MODE_COLOR, D2D1_BLEND_MODE_LUMINOSITY};
    // From 16 on: clear, copy, source in, out, atop, destination over, in, out, atop, xor, darker and lighter sum.
    static const D2D1_COMPOSITE_MODE LAYS[12] = {D2D1_COMPOSITE_MODE_DESTINATION_OUT, D2D1_COMPOSITE_MODE_BOUNDED_SOURCE_COPY, D2D1_COMPOSITE_MODE_SOURCE_ATOP, D2D1_COMPOSITE_MODE_XOR, D2D1_COMPOSITE_MODE_SOURCE_ATOP, D2D1_COMPOSITE_MODE_DESTINATION_OVER,
        D2D1_COMPOSITE_MODE_DESTINATION_IN, D2D1_COMPOSITE_MODE_DESTINATION_OUT, D2D1_COMPOSITE_MODE_DESTINATION_OVER, D2D1_COMPOSITE_MODE_XOR, D2D1_COMPOSITE_MODE_SOURCE_OVER, D2D1_COMPOSITE_MODE_PLUS};
    const bool mixes = (mode >= 1 && mode <= 15) || mode == 26;
    if (mixes) {
        Com<ID2D1DeviceContext6> six;
        if (SUCCEEDED(dc->QueryInterface(IID_PPV_ARGS(&six)))) { six->BlendImage(image, mode == 26 ? D2D1_BLEND_MODE_LINEAR_BURN : MIXES[mode]); return; }
    }
    dc->DrawImage(image, nullptr, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, mode >= 16 ? LAYS[std::min(mode, 27u) - 16] : D2D1_COMPOSITE_MODE_SOURCE_OVER);
}

// ---- Paths

void Trace::move(float x, float y) {
    steps.push_back(MOVE);
    points.push_back(at(put(by, {x, y})));
    last = first = {x, y};
}
void Trace::line(float x, float y) {
    if (empty()) { move(x, y); return; }
    steps.push_back(LINE);
    points.push_back(at(put(by, {x, y})));
    last = {x, y};
}
void Trace::cubic(float x1, float y1, float x2, float y2, float x, float y) {
    if (empty()) move(x1, y1);
    steps.push_back(CUBIC);
    for (Point p : {Point{x1, y1}, Point{x2, y2}, Point{x, y}}) points.push_back(at(put(by, p)));
    last = {x, y};
}
void Trace::quad(float x1, float y1, float x, float y) {
    if (empty()) move(x1, y1);
    const Point p = last;
    cubic(p.x + (x1 - p.x) * 2 / 3, p.y + (y1 - p.y) * 2 / 3, x + (x1 - x) * 2 / 3, y + (y1 - y) * 2 / 3, x, y);
}
void Trace::close() {
    if (empty() || steps.back() == CLOSE) return;
    steps.push_back(CLOSE);
    last = first;
}
void Trace::arc(float x, float y, float r, float from, float to, bool backward) {
    if (!(r > 0) || !std::isfinite(from) || !std::isfinite(to)) return;
    const float whole = 2 * PI_;
    float sweep = to - from;
    if (!backward) { if (sweep < 0) sweep = std::fmod(sweep, whole) + whole; sweep = std::min(sweep, whole); }
    else { if (sweep > 0) sweep = std::fmod(sweep, whole) - whole; sweep = std::max(sweep, -whole); }
    line(x + std::cos(from) * r, y + std::sin(from) * r);
    const int parts = std::max(1, int(std::ceil(std::abs(sweep) / (PI_ / 2) - 0.001f)));
    const float step = sweep / parts, k = 4.f / 3 * std::tan(step / 4) * r;
    for (int i = 0; i < parts; i++) {
        const float a = from + step * i, b = a + step, ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        cubic(x + ca * r - sa * k, y + sa * r + ca * k, x + cb * r + sb * k, y + sb * r - cb * k, x + cb * r, y + sb * r);
    }
}
void Trace::around(float x1, float y1, float x2, float y2, float r) {
    if (empty()) move(x1, y1);
    float ax = last.x - x1, ay = last.y - y1, bx = x2 - x1, by_ = y2 - y1;
    const float la = std::hypot(ax, ay), lb = std::hypot(bx, by_);
    if (!(r > 0) || la < 1e-4f || lb < 1e-4f) { line(x1, y1); return; }
    ax /= la; ay /= la; bx /= lb; by_ /= lb;
    const float angle = std::acos(std::clamp(ax * bx + ay * by_, -1.f, 1.f));
    if (angle < 1e-3f || angle > PI_ - 1e-3f) { line(x1, y1); return; }
    // From where the round part touches one side to where it touches the other.
    const float far_ = r / std::tan(angle / 2), k = 4.f / 3 * std::tan((PI_ - angle) / 4) * r;
    line(x1 + ax * far_, y1 + ay * far_);
    cubic(x1 + ax * (far_ - k), y1 + ay * (far_ - k), x1 + bx * (far_ - k), y1 + by_ * (far_ - k), x1 + bx * far_, y1 + by_ * far_);
}
void Trace::rect(float x, float y, float w, float h) {
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    move(x, y); line(x + w, y); line(x + w, y + h); line(x, y + h); close();
}
void Trace::round(Rect r, const float corners[4]) {
    if (r.w < 0) { r.x += r.w; r.w = -r.w; }
    if (r.h < 0) { r.y += r.h; r.h = -r.h; }
    const float most = std::min(r.w, r.h) / 2, x1 = r.x + r.w, y1 = r.y + r.h, k = 0.44771525f; // what is left of a corner beside its handles
    float c[4];
    for (int i = 0; i < 4; i++) c[i] = std::clamp(corners[i], 0.f, most);
    // With all its steps even where a corner has no radius: such a box still travels to one that is round.
    move(r.x + c[0], r.y);
    line(x1 - c[1], r.y);
    cubic(x1 - c[1] * k, r.y, x1, r.y + c[1] * k, x1, r.y + c[1]);
    line(x1, y1 - c[2]);
    cubic(x1, y1 - c[2] * k, x1 - c[2] * k, y1, x1 - c[2], y1);
    line(r.x + c[3], y1);
    cubic(r.x + c[3] * k, y1, r.x, y1 - c[3] * k, r.x, y1 - c[3]);
    line(r.x, r.y + c[0]);
    cubic(r.x, r.y + c[0] * k, r.x + c[0] * k, r.y, r.x + c[0], r.y);
    close();
}
void Trace::ellipse(float x, float y, float rx, float ry) {
    const float kx = rx * 0.55228475f, ky = ry * 0.55228475f;
    move(x + rx, y);
    cubic(x + rx, y + ky, x + kx, y + ry, x, y + ry);
    cubic(x - kx, y + ry, x - rx, y + ky, x - rx, y);
    cubic(x - rx, y - ky, x - kx, y - ry, x, y - ry);
    cubic(x + kx, y - ry, x + rx, y - ky, x + rx, y);
    close();
}
void Trace::add(const Trace &t) {
    steps.insert(steps.end(), t.steps.begin(), t.steps.end());
    points.insert(points.end(), t.points.begin(), t.points.end());
    last = t.last; first = t.first;
}
Com<ID2D1PathGeometry> Trace::shape(bool evenly, const Matrix *through) const {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> s;
    if (FAILED(gfx().d2dFactory->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return nullptr;
    s->SetFillMode(evenly ? D2D1_FILL_MODE_ALTERNATE : D2D1_FILL_MODE_WINDING);
    auto there = [&](D2D1_POINT_2F p) { return through ? at(put(*through, {p.x, p.y})) : p; };
    size_t n = 0;
    D2D1_POINT_2F start{};
    bool open = false;
    // A figure begins with what is drawn: a move with nothing after it leaves nothing.
    auto begin = [&] { if (!open) { s->BeginFigure(start, D2D1_FIGURE_BEGIN_FILLED); open = true; } };
    for (uint8_t step : steps) switch (step) {
        case MOVE: if (open) s->EndFigure(D2D1_FIGURE_END_OPEN); open = false; start = there(points[n++]); break;
        case LINE: begin(); s->AddLine(there(points[n++])); break;
        case CUBIC: begin(); s->AddBezier({there(points[n]), there(points[n + 1]), there(points[n + 2])}); n += 3; break;
        case CLOSE: if (open) s->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; break;
    }
    if (open) s->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(s->Close())) return nullptr;
    return g;
}
Rect boundsOf(ID2D1Geometry *g) {
    D2D1_RECT_F r{};
    if (!g || FAILED(g->GetBounds(nullptr, &r)) || !(r.right >= r.left) || !(r.bottom >= r.top)) return {};
    return {r.left, r.top, r.right - r.left, r.bottom - r.top};
}

Com<ID2D1StrokeStyle> styleOf(const Line &l) {
    static const D2D1_CAP_STYLE CAPS[] = {D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_SQUARE};
    static const D2D1_LINE_JOIN JOINS[] = {D2D1_LINE_JOIN_MITER_OR_BEVEL, D2D1_LINE_JOIN_ROUND, D2D1_LINE_JOIN_BEVEL};
    const auto cap = CAPS[std::min(l.cap, 2u)];
    const uint32_t join = std::min(l.join, 2u);
    std::vector<float> dash;
    float all = 0;
    for (float n : l.dash) { dash.push_back(std::max(n, 0.f) / std::max(l.width, 0.001f)); all += dash.back(); }
    if (all <= 0) dash.clear();
    if (dash.size() % 2) { const size_t n = dash.size(); for (size_t i = 0; i < n; i++) dash.push_back(dash[i]); }
    const auto p = D2D1::StrokeStyleProperties(cap, cap, cap, JOINS[join], std::max(l.miter, 1.f), dash.empty() ? D2D1_DASH_STYLE_SOLID : D2D1_DASH_STYLE_CUSTOM, dash.empty() ? 0 : l.phase / std::max(l.width, 0.001f));
    auto make = [&] { Com<ID2D1StrokeStyle> s; gfx().d2dFactory->CreateStrokeStyle(p, dash.empty() ? nullptr : dash.data(), UINT32(dash.size()), &s); return s; };
    if (!dash.empty() || l.miter != 10) return make();
    static Com<ID2D1StrokeStyle> plain[3][3];
    auto &one = plain[std::min(l.cap, 2u)][join];
    if (!one) one = make();
    return one;
}

// ---- Gradients

/// Colors along a line, by what is in them. A screen has a few dozen of them, drawn over and over.
static Com<ID2D1GradientStopCollection> collected(ID2D1DeviceContext *dc, const std::vector<Stop> &stops) {
    static struct { uint32_t generation = 0; std::unordered_map<std::string, Com<ID2D1GradientStopCollection>> all; } kept;
    if (kept.generation != gfx().generation || kept.all.size() > 256) { kept.all.clear(); kept.generation = gfx().generation; }
    std::vector<D2D1_GRADIENT_STOP> all;
    float past = 0;
    for (const Stop &s : stops) { past = std::max(past, std::clamp(s.at, 0.f, 1.f)); all.push_back({past, s.color}); }
    if (all.size() == 1) all.push_back(all[0]);
    std::string key(reinterpret_cast<const char *>(all.data()), all.size() * sizeof all[0]);
    auto &one = kept.all[key];
    if (!one) {
        Com<ID2D1GradientStopCollection1> made;
        if (FAILED(dc->CreateGradientStopCollection(all.data(), UINT32(all.size()), D2D1_COLOR_SPACE_SRGB, D2D1_COLOR_SPACE_SRGB, D2D1_BUFFER_PRECISION_8BPC_UNORM, D2D1_EXTEND_MODE_CLAMP, D2D1_COLOR_INTERPOLATION_MODE_PREMULTIPLIED, &made))) return nullptr;
        one = made;
    }
    return one;
}
Com<ID2D1Brush> linear(ID2D1DeviceContext *dc, const std::vector<Stop> &stops, Point from, Point to) {
    if (stops.empty()) return nullptr;
    auto c = collected(dc, stops);
    Com<ID2D1LinearGradientBrush> b;
    if (!c || FAILED(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(at(from), at(to)), c.Get(), &b))) return nullptr;
    return b;
}
Com<ID2D1Brush> radial(ID2D1DeviceContext *dc, const std::vector<Stop> &stops, Point middle, float radius) {
    if (stops.empty()) return nullptr;
    auto c = collected(dc, stops);
    Com<ID2D1RadialGradientBrush> b;
    radius = std::max(radius, 0.01f);
    if (!c || FAILED(dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(at(middle), {0, 0}, radius, radius), c.Get(), &b))) return nullptr;
    return b;
}

/// The share of a turn from the right, clockwise as y goes down: good to a ten thousandth.
static float turnOf(float y, float x) {
    const float ax = std::abs(x), ay = std::abs(y), most = std::max(ax, ay);
    if (most <= 0) return 0;
    const float t = std::min(ax, ay) / most, s = t * t;
    float a = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * t + t;
    if (ay > ax) a = PI_ / 2 - a;
    if (x < 0) a = PI_ - a;
    if (y < 0) a = 2 * PI_ - a;
    return a / (2 * PI_);
}
/// Direct2D has none of these: it is a picture, kept while it is drawn again.
Com<ID2D1Brush> conic(ID2D1DeviceContext *dc, const std::vector<Stop> &stops, Point middle, float start, Rect over, float scale) {
    static const uint32_t FINE = 4096, LONGEST = 1024;
    static const size_t MOST = 24;
    struct Kept { std::string key; Com<ID2D1Bitmap1> bitmap; };
    static std::list<Kept> kept;
    static uint32_t generation;
    if (stops.empty() || !(over.w > 0) || !(over.h > 0)) return nullptr;
    if (generation != gfx().generation) { kept.clear(); generation = gfx().generation; }
    const float dots = std::min({std::max(scale, 0.01f), LONGEST / over.w, LONGEST / over.h});
    const uint32_t w = std::max(1u, uint32_t(std::ceil(over.w * dots))), h = std::max(1u, uint32_t(std::ceil(over.h * dots)));
    const float numbers[] = {middle.x - over.x, middle.y - over.y, start, over.w, over.h, float(w), float(h)};
    std::string key(reinterpret_cast<const char *>(numbers), sizeof numbers);
    key.append(reinterpret_cast<const char *>(stops.data()), stops.size() * sizeof stops[0]);
    auto found = std::find_if(kept.begin(), kept.end(), [&](const Kept &k) { return k.key == key; });
    if (found != kept.end()) kept.splice(kept.begin(), kept, found);
    else {
        // All the colors around once, premultiplied, and then for each pixel the one at its angle.
        std::vector<uint32_t> ring(FINE), bits(size_t(w) * h);
        size_t next = 0;
        auto premul = [](D2D1_COLOR_F c) { return D2D1_COLOR_F{c.r * c.a, c.g * c.a, c.b * c.a, c.a}; };
        for (uint32_t i = 0; i < FINE; i++) {
            const float t = (i + 0.5f) / FINE;
            while (next < stops.size() && stops[next].at <= t) next++;
            const D2D1_COLOR_F b = premul(stops[std::min(next, stops.size() - 1)].color), a = next ? premul(stops[next - 1].color) : b;
            const float from = next ? stops[next - 1].at : 0, to = next < stops.size() ? stops[next].at : 1, k = to > from ? std::clamp((t - from) / (to - from), 0.f, 1.f) : 1;
            auto eight = [k](float x, float y) { return uint32_t(std::clamp(x + (y - x) * k, 0.f, 1.f) * 255 + 0.5f); };
            ring[i] = eight(a.a, b.a) << 24 | eight(a.r, b.r) << 16 | eight(a.g, b.g) << 8 | eight(a.b, b.b);
        }
        const float px = w / over.w, py = h / over.h, off = start / (2 * PI_) - std::floor(start / (2 * PI_));
        for (uint32_t y = 0; y < h; y++) {
            const float dy = (y + 0.5f) / py - numbers[1];
            uint32_t *row = &bits[size_t(y) * w];
            for (uint32_t x = 0; x < w; x++) {
                float t = turnOf(dy, (x + 0.5f) / px - numbers[0]) - off;
                if (t < 0) t += 1;
                row[x] = ring[std::min(uint32_t(t * FINE), FINE - 1)];
            }
        }
        Com<ID2D1Bitmap1> made;
        if (FAILED(dc->CreateBitmap({w, h}, bits.data(), w * 4, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &made))) return nullptr;
        kept.push_front({std::move(key), made});
        if (kept.size() > MOST) kept.pop_back();
    }
    Com<ID2D1BitmapBrush1> b;
    if (FAILED(dc->CreateBitmapBrush(kept.front().bitmap.Get(), D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_INTERPOLATION_MODE_LINEAR), &b))) return nullptr;
    b->SetTransform(times(D2D1::Matrix3x2F::Scale(over.w / w, over.h / h), D2D1::Matrix3x2F::Translation(over.x, over.y)));
    return b;
}

void Ramp::read(Reader &r) {
    kind = r.u32(); a = r.f32(); b = r.f32(); c = r.f32();
    stops.clear();
    for (uint32_t n = std::min(r.u32(), 16u); n && r.at < r.end; n--) { const VeinColor c = r.color(); stops.push_back({c, r.f32()}); }
}
Com<ID2D1Brush> Ramp::brush(ID2D1DeviceContext *dc, Size box, float scale, Tone tone) const {
    if (stops.empty() || !(box.w > 0) || !(box.h > 0)) return nullptr;
    std::vector<D2D1_COLOR_F> inks;
    for (auto &s : stops) inks.push_back(tone.of(s.first));
    std::vector<Stop> all;
    for (size_t i = 0; i < inks.size(); i++) {
        // A clear stop has the color of its neighbour, on each side, so that the gradient only fades there.
        const D2D1_COLOR_F *before = i ? &inks[i - 1] : nullptr, *after = i + 1 < inks.size() ? &inks[i + 1] : nullptr;
        auto faded = [&](const D2D1_COLOR_F *by) { D2D1_COLOR_F c = inks[i]; if (c.a <= 0 && by) c = {by->r, by->g, by->b, 0}; return c; };
        if (inks[i].a <= 0 && before && after) all.push_back({faded(before), stops[i].second});
        all.push_back({faded(after ? after : before), stops[i].second});
    }
    const float w = box.w, h = box.h;
    if (kind == 0) {
        const float t = a * PI_ / 180, dx = std::sin(t), dy = -std::cos(t), half = (std::abs(w * dx) + std::abs(h * dy)) / 2;
        return linear(dc, all, {w / 2 - dx * half, h / 2 - dy * half}, {w / 2 + dx * half, h / 2 + dy * half});
    }
    const float x = a * w, y = b * h;
    if (kind == 1) return radial(dc, all, {x, y}, c > 0 ? c : std::max({std::hypot(x, y), std::hypot(w - x, y), std::hypot(x, h - y), std::hypot(w - x, h - y)}));
    return conic(dc, all, {x, y}, (c - 90) * PI_ / 180, {0, 0, w, h}, scale);
}

// ---- Words

const Said &say(std::string_view words, float size, uint32_t weight, bool mono, float most) {
    // Charts say the same few words in each frame.
    static std::unordered_map<std::string, Said> kept;
    static double emptied;
    if (kept.size() > 1024 || now() - emptied > 30000) { kept.clear(); emptied = now(); }
    most = most > 0 ? most : 0;
    const float numbers[] = {size, float(weight), mono ? 1.f : 0.f, most};
    auto family = text::family({}, mono, size);
    std::string key(reinterpret_cast<const char *>(numbers), sizeof numbers);
    key.append(reinterpret_cast<const char *>(family.first.data()), family.first.size() * sizeof(wchar_t));
    key += '\0';
    key += words;
    auto [i, fresh] = kept.try_emplace(std::move(key));
    Said &s = i->second;
    if (!fresh) return s;
    text::Words w;
    w.text = wide(words);
    w.size = size; w.weight = weight; w.mono = mono; w.lines = 1;
    text::Page p = text::set(w, most > 0 ? most : 1e6f, -1);
    DWRITE_TEXT_METRICS m;
    if (!p.layout || FAILED(p.layout->GetMetrics(&m))) return s;
    // One that runs from right to left starts at the far end of its room.
    if (text::runsBack(w.text)) { if (!(most > 0)) p.layout->SetMaxWidth(std::ceil(m.widthIncludingTrailingWhitespace) + 1); p.layout->GetMetrics(&m); }
    s.layout = p.layout;
    s.width = m.widthIncludingTrailingWhitespace; s.height = m.height; s.base = p.baseline(); s.lead = m.left;
    return s;
}
void drawSaid(ID2D1DeviceContext *dc, const Said &s, Point p, D2D1_COLOR_F ink) {
    if (s.layout && ink.a > 0) dc->DrawTextLayout({p.x - s.lead, p.y}, s.layout.Get(), brush(ink), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
}
