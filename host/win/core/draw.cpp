// The devices, and drawing a tree of nodes with them.
#include "core.h"
#include <d2d1_1helper.h>
#include <d2d1effects.h>
#include <d3d10.h>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

namespace vein {

// ---- Devices

static struct {
    Com<ID3D11Device> d3d;
    Com<IDXGIDevice> dxgi;
    Com<ID2D1Factory1> d2dFactory;
    Com<ID2D1Device> d2d;
    Com<ID2D1DeviceContext> dc;
    Com<IDCompositionDevice> dcomp;
    Com<IDWriteFactory> dwrite;
    Com<IWICImagingFactory> wic;
    Com<ID2D1SolidColorBrush> brush;
    Gfx all;
} held;
const Gfx &gfx() { return held.all; }

static HRESULT makeDevices(bool software) {
    Com<ID3D11Device> d3d;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    // Video is decoded by the same device where it can.
    HRESULT hr = E_FAIL;
    for (const UINT more : {UINT(D3D11_CREATE_DEVICE_VIDEO_SUPPORT), 0u}) if (FAILED(hr) && !software) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags | more, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    if (FAILED(hr)) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    if (FAILED(hr)) return hr;
    // Video decodes with it on threads of its own.
    if (Com<ID3D10Multithread> many; SUCCEEDED(d3d.As(&many))) many->SetMultithreadProtected(TRUE);
    Com<IDXGIDevice> dxgi;
    Com<ID2D1Device> d2d;
    Com<ID2D1DeviceContext> dc;
    Com<IDCompositionDevice> dcomp;
    Com<ID2D1SolidColorBrush> brush;
    if (FAILED(hr = d3d.As(&dxgi))) return hr;
    if (FAILED(hr = held.d2dFactory->CreateDevice(dxgi.Get(), &d2d))) return hr;
    if (FAILED(hr = d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) return hr;
    if (FAILED(hr = DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&dcomp)))) return hr;
    if (FAILED(hr = dc->CreateSolidColorBrush(D2D1::ColorF(0), &brush))) return hr;
    held.d3d = d3d; held.dxgi = dxgi; held.d2d = d2d; held.dc = dc; held.dcomp = dcomp; held.brush = brush;
    held.all = {d3d.Get(), dxgi.Get(), held.d2dFactory.Get(), d2d.Get(), dc.Get(), dcomp.Get(), held.dwrite.Get(), held.wic.Get(), held.all.generation + 1};
    return S_OK;
}
void startDevices() {
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, held.d2dFactory.GetAddressOf());
    if (SUCCEEDED(hr)) hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(held.dwrite.GetAddressOf()));
    if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&held.wic));
    if (SUCCEEDED(hr)) hr = makeDevices(false);
    if (FAILED(hr)) die("no graphics: 0x%08lx", hr);
}
/// `lost`: the generation of the devices that went.
static void again(int tries, uint32_t lost) {
    if (gfx().generation != lost) return; // others were made meanwhile
    // While a driver starts anew there may be no device for a moment. One that keeps going is given up for software.
    static double firstLoss;
    static int losses;
    if (tries == 0) {
        if (now() - firstLoss > 60000) { firstLoss = now(); losses = 0; }
        losses++;
    }
    HRESULT hr = makeDevices(losses > 5);
    if (SUCCEEDED(hr)) { redrawAll(); return; }
    static const uint32_t WAITS[] = {50, 100, 250, 500, 1000, 1000};
    if (tries >= int(std::size(WAITS))) die("the graphics device is gone: 0x%08lx", hr);
    after(WAITS[tries], [=] { again(tries + 1, lost); });
}
void lostDevice(HRESULT why) {
    static bool asked;
    if (asked) return;
    asked = true;
    HRESULT reason = held.d3d ? held.d3d->GetDeviceRemovedReason() : S_OK;
    log("the graphics device is gone (0x%08lx, 0x%08lx); making another", why, reason);
    // Not in the middle of a frame.
    post([] { asked = false; again(0, gfx().generation); });
}
ID2D1SolidColorBrush *brush(D2D1_COLOR_F c) { held.brush->SetColor(c); held.brush->SetOpacity(1); return held.brush.Get(); }

// ---- One node

Rect boxOf(const Matrix &m, Rect r) {
    Point p[4] = {through(m, {r.x, r.y}), through(m, {r.x + r.w, r.y}), through(m, {r.x, r.y + r.h}), through(m, {r.x + r.w, r.y + r.h})};
    float l = p[0].x, t = p[0].y, x = l, y = t;
    for (Point q : p) { l = std::min(l, q.x); t = std::min(t, q.y); x = std::max(x, q.x); y = std::max(y, q.y); }
    return {l, t, x - l, y - t};
}
Rect overlap(Rect a, Rect b) {
    float l = std::max(a.x, b.x), t = std::max(a.y, b.y), r = std::min(a.x + a.w, b.x + b.w), u = std::min(a.y + a.h, b.y + b.h);
    return {l, t, std::max(r - l, 0.f), std::max(u - t, 0.f)};
}

static Com<ID2D1StrokeStyle> dashes(uint32_t line, float dash, float gap, float width) {
    // In widths of the line. A dot is a dash of nothing with round ends.
    float parts[2] = {line == 2 ? 0.001f : dash > 0 ? dash / width : 3, gap > 0 ? gap / width : line == 2 ? 2.f : 3.f};
    auto cap = line == 2 ? D2D1_CAP_STYLE_ROUND : D2D1_CAP_STYLE_FLAT;
    Com<ID2D1StrokeStyle> s;
    gfx().d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(cap, cap, cap, D2D1_LINE_JOIN_MITER, 10, D2D1_DASH_STYLE_CUSTOM), parts, 2, &s);
    return s;
}
static void drawBorder(Draw &d, Node &n, const Shown &s) {
    const float w = n.drawn.w, h = n.drawn.h;
    float wide[4];
    bool given = n.sided && (n.widths[0] > 0 || n.widths[1] > 0 || n.widths[2] > 0 || n.widths[3] > 0);
    for (int i = 0; i < 4; i++) wide[i] = given ? n.widths[i] : s.width;
    if (wide[0] <= 0 && wide[1] <= 0 && wide[2] <= 0 && wide[3] <= 0) return;
    D2D1_COLOR_F ink[4];
    for (int i = 0; i < 4; i++) ink[i] = n.sided && !clear(n.sides[i]) ? color(n.sides[i]) : s.border;
    bool evenly = wide[0] == wide[1] && wide[1] == wide[2] && wide[2] == wide[3];
    bool same = !memcmp(&ink[0], &ink[1], sizeof ink[0]) && !memcmp(&ink[1], &ink[2], sizeof ink[0]) && !memcmp(&ink[2], &ink[3], sizeof ink[0]);
    if (same && ink[0].a == 0) return;
    if (evenly && same) {
        auto g = n.outline(wide[0] / 2);
        auto style = n.line ? dashes(n.line, n.dash, n.gap, wide[0]) : nullptr;
        if (g) d.dc->DrawGeometry(g.Get(), brush(ink[0]), wide[0], style.Get());
        return;
    }
    const float l = wide[0], t = wide[1], r = wide[2], b = wide[3];
    if (n.line) {
        // Each side is a line of its own.
        struct { D2D1_POINT_2F a, b; } line[4] = {{{l / 2, 0}, {l / 2, h}}, {{0, t / 2}, {w, t / 2}}, {{w - r / 2, 0}, {w - r / 2, h}}, {{0, h - b / 2}, {w, h - b / 2}}};
        for (int i = 0; i < 4; i++) if (wide[i] > 0) d.dc->DrawLine(line[i].a, line[i].b, brush(ink[i]), wide[i], dashes(n.line, n.dash, n.gap, wide[i]).Get());
        return;
    }
    if (!n.rounded() && same) {
        auto *in = brush(ink[0]);
        d.dc->FillRectangle({0, 0, w, t}, in);
        d.dc->FillRectangle({0, h - b, w, h}, in);
        d.dc->FillRectangle({0, t, l, h - b}, in);
        d.dc->FillRectangle({w - r, t, w, h - b}, in);
        return;
    }
    // What lies between the shape and the one left inside, side by side cut at the corners' diagonals.
    float c[4] = {std::max(n.corners[0] - std::max(l, t), 0.f), std::max(n.corners[1] - std::max(r, t), 0.f), std::max(n.corners[2] - std::max(r, b), 0.f), std::max(n.corners[3] - std::max(l, b), 0.f)};
    auto outer = n.outline(), inner = shape({l, t, w - l - r, h - t - b}, c, n.smooth);
    if (!outer || !inner) return;
    ID2D1Factory1 *f = gfx().d2dFactory;
    ID2D1Geometry *two[2] = {outer.Get(), inner.Get()};
    Com<ID2D1GeometryGroup> ring;
    f->CreateGeometryGroup(D2D1_FILL_MODE_ALTERNATE, two, 2, &ring);
    if (!ring) return;
    if (same) { d.dc->FillGeometry(ring.Get(), brush(ink[0])); return; }
    float m = std::min(w, h) / 2;
    auto corner = [&](float x, float y, float dx, float dy) {
        // Along the line from the corner through where the inner corner is.
        float k = std::max(dx, dy) > 0 ? m / std::max(dx, dy) : 0;
        return D2D1::Point2F(x + (x > 0 ? -dx : dx) * k, y + (y > 0 ? -dy : dy) * k);
    };
    D2D1_POINT_2F tl = corner(0, 0, l, t), tr = corner(w, 0, r, t), br = corner(w, h, r, b), bl = corner(0, h, l, b);
    D2D1_POINT_2F quads[4][4] = {{{0, 0}, tl, bl, {0, h}}, {{0, 0}, {w, 0}, tr, tl}, {{w, 0}, {w, h}, br, tr}, {{0, h}, bl, br, {w, h}}};
    for (int i = 0; i < 4; i++) {
        if (wide[i] <= 0 || ink[i].a == 0) continue;
        Com<ID2D1PathGeometry> cut, part;
        Com<ID2D1GeometrySink> s1, s2;
        if (FAILED(f->CreatePathGeometry(&cut)) || FAILED(cut->Open(&s1))) return;
        s1->BeginFigure(quads[i][0], D2D1_FIGURE_BEGIN_FILLED);
        s1->AddLines(&quads[i][1], 3);
        s1->EndFigure(D2D1_FIGURE_END_CLOSED);
        s1->Close();
        if (FAILED(f->CreatePathGeometry(&part)) || FAILED(part->Open(&s2))) return;
        ring->CombineWithGeometry(cut.Get(), D2D1_COMBINE_MODE_INTERSECT, nullptr, s2.Get());
        s2->Close();
        d.dc->FillGeometry(part.Get(), brush(ink[i]));
    }
}
static void drawRing(Draw &d, Node &n, const Ring &r) {
    if (r.width <= 0) return;
    float out = r.gap + r.width / 2, c[4];
    for (int i = 0; i < 4; i++) c[i] = n.corners[i] > 0 ? n.corners[i] + out : 0;
    auto g = shape({-out, -out, n.drawn.w + 2 * out, n.drawn.h + 2 * out}, c, n.smooth);
    auto style = r.line ? dashes(r.line, 0, 0, r.width) : nullptr;
    VeinColor ink = r.color.light || r.color.dark ? r.color : VeinColor{1, 1};
    if (g) d.dc->DrawGeometry(g.Get(), brush(ink), r.width, style.Get());
}

/// The soft shadow of F_SHADOW, kept while the shape stays.
struct Shadow : Extra {
    uint32_t generation = 0;
    float w = 0, h = 0, corners[4] = {};
    Com<ID2D1Effect> blur;
};
static void drawShadow(Draw &d, Node &n) {
    auto &s = n.ensure<Shadow>();
    if (!s.blur || s.generation != gfx().generation || s.w != n.drawn.w || s.h != n.drawn.h || memcmp(s.corners, n.corners, sizeof s.corners)) {
        s.blur.Reset();
        s.generation = gfx().generation; s.w = n.drawn.w; s.h = n.drawn.h;
        memcpy(s.corners, n.corners, sizeof s.corners);
        // Recorded by a context of its own: the shared one is in the middle of a frame.
        Com<ID2D1DeviceContext> dc;
        Com<ID2D1CommandList> list;
        Com<ID2D1SolidColorBrush> black;
        Com<ID2D1Effect> blur;
        auto g = n.outline();
        if (!g || FAILED(gfx().d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc)) || FAILED(dc->CreateCommandList(&list))) return;
        dc->SetTarget(list.Get());
        dc->CreateSolidColorBrush(D2D1::ColorF(0), &black);
        dc->BeginDraw();
        dc->FillGeometry(g.Get(), black.Get());
        dc->EndDraw();
        dc->SetTarget(nullptr);
        if (FAILED(list->Close()) || FAILED(d.dc->CreateEffect(CLSID_D2D1Shadow, &blur))) return;
        blur->SetInput(0, list.Get());
        blur->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, 10.f);
        blur->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(0, 0, 0, 0.18f));
        s.blur = blur;
    }
    d.dc->DrawImage(s.blur.Get(), D2D1::Point2F(0, 3));
}

// ---- The tree

/// How far a node draws around itself, in points.
static float reachOf(Node &n, const Shown &s) {
    float reach = std::max(n.reach(), s.ring.width > 0 ? s.ring.width + s.ring.gap + 1 : 0);
    if (n.paint.flags & F_SHADOW) reach = std::max(reach, 34.f);
    for (Decor *one : n.decors) reach = std::max(reach, one->reach(n));
    return reach;
}
bool stand(Node &n, const Matrix &around, bool alone, Stand &s) {
    if (n.hidden || (!alone && turnedAway(n, true))) return false;
    s.shown = shown(n);
    s.own = alone ? 1 : std::clamp(s.shown.opacity * n.fade, 0.f, 1.f);
    if (s.own <= 0) return false;
    s.at = alone ? around : times(drawnAt(n), around);
    if (s.shown.scale != 1) s.at = times(D2D1::Matrix3x2F::Scale(s.shown.scale, s.shown.scale, {n.drawn.w / 2, n.drawn.h / 2}), s.at);
    s.reach = reachOf(n, s.shown);
    return true;
}
bool punch(Draw &d, Node &n) {
    if (d.picture || !d.window) return false;
    Win &w = *static_cast<Win *>(d.window);
    // In a layer it would be a hole in that alone, and above another device's visual one to see that through.
    if (d.sheet > 0 || d.layers > 0) return false;
    w.painter.wantsGlass = true;
    if (!w.glass) return false;
    d.dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
    auto *nothing = brush(D2D1::ColorF(0, 0));
    if (!n.rounded()) d.dc->FillRectangle({0, 0, n.drawn.w, n.drawn.h}, nothing);
    else if (auto g = n.outline()) d.dc->FillGeometry(g.Get(), nothing);
    d.dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    return true;
}
// ---- Layers and clips around children

namespace { struct Around {
    ID2D1DeviceContext *dc;
    Matrix at;
    bool layer;
    D2D1_RECT_F clip;
    D2D1_LAYER_PARAMETERS1 how;
    Com<ID2D1Geometry> cut;
    Com<ID2D1Brush> thin;
    void open() const {
        dc->SetTransform(at);
        if (layer) dc->PushLayer(how, nullptr); else dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }
    void close() const { if (layer) dc->PopLayer(); else dc->PopAxisAlignedClip(); }
}; }
static auto &around() { static auto &all = *new std::vector<Around>; return all; }
void enter(Draw &d, const D2D1_LAYER_PARAMETERS1 &how) {
    around().push_back({d.dc, {}, true, {}, how, how.geometricMask, how.opacityBrush});
    d.dc->GetTransform(&around().back().at);
    around().back().open();
    d.layers++;
}
void enter(Draw &d, const D2D1_RECT_F &clip) {
    around().push_back({d.dc, {}, false, clip, {}, nullptr, nullptr});
    d.dc->GetTransform(&around().back().at);
    around().back().open();
}
void leave(Draw &d) {
    if (around().empty()) return;
    const Around last = std::move(around().back());
    around().pop_back();
    last.close();
    if (last.layer) d.layers--;
}
void outside(Draw &d, const std::function<void()> &fn) {
    auto &all = around();
    size_t from = all.size();
    while (from && all[from - 1].dc == d.dc) from--;
    // What is drawn in a layer is in the window's picture once that is closed; a clip alone is in nobody's way.
    bool layers = false;
    for (size_t i = from; i < all.size(); i++) layers = layers || all[i].layer;
    if (!layers) { fn(); return; }
    Matrix was;
    d.dc->GetTransform(&was);
    for (size_t i = all.size(); i-- > from;) all[i].close();
    fn();
    for (size_t i = from; i < all.size(); i++) all[i].open();
    d.dc->SetTransform(was);
}

/// `alone`: at the place and with the opacity that `around` says, instead of its own.
static void draw(const Draw &around, Node &n, Rect visible, bool alone = false) {
    // Its content is on the sheet it begins on, with the children on theirs, and what comes after them on the one it ends on.
    if (around.sheet >= 0 && (around.sheet < n.last.from || around.sheet > n.last.to)) return;
    const bool begins = around.sheet < 0 || around.sheet == n.last.from, ends = around.sheet < 0 || around.sheet == n.last.to;
    Stand stands;
    if (!stand(n, around.at, alone, stands)) return;
    Shown &s = stands.shown;
    const float own = stands.own, reach = stands.reach;
    Draw d = around;
    d.opacity *= own;
    d.at = stands.at;
    const Rect bounds{0, 0, n.drawn.w, n.drawn.h};
    Rect seen = overlap(visible, boxOf(d.at, {-reach, -reach, bounds.w + 2 * reach, bounds.h + 2 * reach}));
    const bool there = seen.w > 0 && seen.h > 0, clipped = clips(n);
    // Nothing of it shows, and nothing in it can.
    if (!there && (clipped || (n.children.empty() && n.inside() == &n))) return;

    // A decoration may have the rest drawn with another one, from its push to its pop.
    ID2D1DeviceContext *&dc = d.dc;
    dc->SetTransform(d.at);
    const bool plain = n.children.empty() && n.decors.empty() && n.kind == K_BOX && n.inside() == &n && s.width <= 0 && !n.sided && s.ring.width <= 0 && !(n.paint.flags & F_SHADOW);
    const bool layered = own < 1 && !plain;
    if (own < 1 && plain) s.bg.a *= own;
    if (layered) enter(d, D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), own));

    auto decors = n.decors;
    auto here = [&] { dc->SetTransform(d.at); };
    for (Decor *one : decors) { one->push(d, n); here(); }
    if (there && begins) {
        if (n.paint.flags & F_SHADOW && !d.paper) drawShadow(d, n);
        for (Decor *one : decors) { one->under(d, n); here(); }
        bool filled = false;
        for (Decor *one : decors) { filled = one->fill(d, n) || filled; here(); }
        if (!filled && n.kind == K_MATERIAL && !d.paper && !punch(d, n) && s.bg.a == 0) s.bg = color({5, 5});
        if (!filled && s.bg.a > 0) {
            if (n.rounded()) { if (auto g = n.outline()) dc->FillGeometry(g.Get(), brush(s.bg)); }
            else dc->FillRectangle(bounds.d2d(), brush(s.bg));
        }
        for (Decor *one : decors) { one->filled(d, n); here(); }
    }
    Rect within = visible;
    if (clipped) {
        within = overlap(visible, boxOf(d.at, bounds));
        if (!n.rounded() && straight(d.at)) enter(d, bounds.d2d());
        else enter(d, D2D1::LayerParameters1(bounds.d2d(), n.outline().Get()));
    }
    if (there && begins) { if (n.kind == K_CANVAS) canvasDrawn(); n.draw(d); here(); }
    if (Node *in = n.inside(); in && in != &n) draw(d, *in, within);
    else for (bool pinned : {false, true})
        for (size_t i = 0; i < n.children.size(); i++) if (sticks(*n.children[i]) == pinned) draw(d, *n.children[i], within);
    here();
    if (clipped) leave(d);
    if (there && ends) {
        for (Decor *one : decors) { one->over(d, n); here(); }
        bool edged = false;
        for (Decor *one : decors) { edged = one->edge(d, n) || edged; here(); }
        if (!edged) drawBorder(d, n, s);
    }
    for (size_t i = decors.size(); i-- > 0;) { decors[i]->pop(d, n); here(); }
    if (there && ends && !d.paper) drawRing(d, n, s.ring);
    if (layered) leave(d);
}
static int underWay;
bool drawing() { return underWay > 0; }
Drawing::Drawing() { underWay++; }
Drawing::~Drawing() { underWay--; }
void drawTree(Draw &d, Node &root, Rect visible) { Drawing busy; draw(d, root, visible); }

Com<ID2D1Image> picture(Node &n) {
    Window *w = n.window();
    // With a context of its own: the shared one may be in the middle of a frame.
    static Com<ID2D1DeviceContext> dc;
    static uint32_t generation;
    static bool taken;
    Com<ID2D1DeviceContext> own;
    if (taken) { if (FAILED(gfx().d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &own))) return nullptr; }
    else {
        if (!dc || generation != gfx().generation) {
            dc.Reset();
            if (FAILED(gfx().d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) return nullptr;
            generation = gfx().generation;
        }
        own = dc;
    }
    Com<ID2D1CommandList> list;
    if (FAILED(own->CreateCommandList(&list))) return nullptr;
    const float dots = w ? w->scale() : 1;
    own->SetTarget(list.Get());
    own->SetDpi(96 * dots, 96 * dots);
    own->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    own->BeginDraw();
    Draw d{own.Get(), w, dots, 1, D2D1::Matrix3x2F::Identity(), true};
    const float all = 1e6f;
    { Drawing busy; const bool was = std::exchange(taken, true); draw(d, n, {-all, -all, 2 * all, 2 * all}, true); taken = was; }
    HRESULT hr = own->EndDraw();
    own->SetTarget(nullptr);
    if (SUCCEEDED(hr)) hr = list->Close();
    if (FAILED(hr)) { if (isLost(hr)) lostDevice(hr); return nullptr; }
    return list;
}
void drawForPaper(ID2D1DeviceContext *dc, Window &w) {
    if (!w.root()) return;
    Draw d{dc, &w, 1, 1, D2D1::Matrix3x2F::Identity(), true, true};
    dc->GetTransform(&d.at);
    paperColors(true);
    drawTree(d, *w.root(), boxOf(d.at, {0, 0, w.size().w, w.size().h}));
    paperColors(false);
    // What keeps colors drew light ones.
    w.redraw();
}

// ---- A picture of a window

std::string picture(Win &w) {
    const Gfx &g = gfx();
    const D2D1_SIZE_U size{UINT32(std::max(w.pixels.cx, 1l)), UINT32(std::max(w.pixels.cy, 1l))};
    const float dpi = 96 * w.dots;
    const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    Com<ID2D1Bitmap1> drawn, read;
    D2D1_BITMAP_PROPERTIES1 target = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format, dpi, dpi), copy = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, dpi, dpi);
    if (FAILED(g.dc->CreateBitmap(size, nullptr, 0, target, &drawn)) || FAILED(g.dc->CreateBitmap(size, nullptr, 0, copy, &read))) return {};
    g.dc->SetTarget(drawn.Get());
    g.dc->SetDpi(dpi, dpi);
    g.dc->BeginDraw();
    g.dc->SetTransform(D2D1::IdentityMatrix());
    g.dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    g.dc->Clear(color({5, 5}));
    Draw d{g.dc, &w, w.dots, 1, D2D1::Matrix3x2F::Identity(), true};
    drawTree(d, *w.content, {0, 0, w.size().w, w.size().h});
    HRESULT hr = g.dc->EndDraw();
    g.dc->SetTarget(nullptr);
    D2D1_MAPPED_RECT m{};
    if (FAILED(hr) || FAILED(read->CopyFromBitmap(nullptr, drawn.Get(), nullptr)) || FAILED(read->Map(D2D1_MAP_OPTIONS_READ, &m))) return {};
    Com<IStream> out;
    Com<IWICBitmapEncoder> encoder;
    Com<IWICBitmapFrameEncode> frame;
    Com<IWICBitmap> bits;
    std::string png;
    WICPixelFormatGUID as = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &out)) && SUCCEEDED(g.wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(out.Get(), WICBitmapEncoderNoCache))
        && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(size.width, size.height)) && SUCCEEDED(frame->SetPixelFormat(&as))
        && SUCCEEDED(g.wic->CreateBitmapFromMemory(size.width, size.height, GUID_WICPixelFormat32bppPBGRA, m.pitch, m.pitch * size.height, m.bits, &bits))
        && SUCCEEDED(frame->WriteSource(bits.Get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit())) {
        HGLOBAL h = nullptr;
        STATSTG s{};
        if (SUCCEEDED(GetHGlobalFromStream(out.Get(), &h)) && SUCCEEDED(out->Stat(&s, STATFLAG_NONAME))) {
            png.assign(static_cast<const char *>(GlobalLock(h)), size_t(s.cbSize.QuadPart));
            GlobalUnlock(h);
        }
    }
    read->Unmap();
    return png;
}
}
