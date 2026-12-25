// Gradients, shadows, masks and cuts of nodes, and the order all that a node has beyond its paint is drawn in.
#include "looks.h"
#include <d2d1effects.h>

namespace vein::art {

Looks &Looks::of(Node &n) {
    if (Looks *have = n.get<Looks>()) return *have;
    Looks &l = n.ensure<Looks>();
    n.decorate(&l);
    return l;
}
void Looks::changed(Node &n) {
    if (Looks *l = n.get<Looks>(); l && l->empty()) n.drop<Looks>();
    n.redraw();
}

// ---- Shadows

static bool begins(const Draw &d, const Node &n) { return d.sheet < 0 || d.sheet == n.last.from; }
/// The shape of the node, larger by `by` all around. Corners that are not round stay so.
static Com<ID2D1Geometry> grown(const Node &n, float by, Point off = {}) {
    float c[4];
    for (int i = 0; i < 4; i++) c[i] = n.corners[i] > 0 ? std::max(n.corners[i] + by, 0.f) : 0;
    return shape({off.x - by, off.y - by, std::max(n.drawn.w + 2 * by, 0.f), std::max(n.drawn.h + 2 * by, 0.f)}, c, n.smooth);
}
/// A box with `hole` left out.
static Com<ID2D1Geometry> around(Rect all, ID2D1Geometry *hole) {
    Com<ID2D1RectangleGeometry> box;
    Com<ID2D1GeometryGroup> both;
    if (!hole || FAILED(gfx().d2dFactory->CreateRectangleGeometry(all.d2d(), &box))) return nullptr;
    ID2D1Geometry *two[2] = {box.Get(), hole};
    gfx().d2dFactory->CreateGeometryGroup(D2D1_FILL_MODE_ALTERNATE, two, 2, &both);
    return both;
}
static float reachOf(const Looks::Shade &s) { return s.blur * 1.5f + std::max(std::abs(s.x), std::abs(s.y)) + std::max(s.spread, 0.f); }

void Looks::shadows(Draw &d, Node &n, bool inset) {
    const float w = n.drawn.w, h = n.drawn.h;
    if (w <= 0 || h <= 0) return;
    if (made.generation != gfx().generation || made.w != w || made.h != h || made.smooth != n.smooth || memcmp(made.corners, n.corners, sizeof made.corners)) {
        for (Shade &s : shades) s.soft.Reset();
        made.generation = gfx().generation; made.w = w; made.h = h; made.smooth = n.smooth;
        memcpy(made.corners, n.corners, sizeof made.corners);
    }
    // An outer one is only around the node. Where the fill hides what is under it there is nothing to cut.
    bool cuts = inset;
    if (!inset) {
        cuts = color(n.paint.bg).a < 1 || n.fade < 1;
        if (cuts && ramp) { cuts = false; for (auto &s : ramp->stops) cuts = cuts || color(s.first).a < 1; }
    }
    bool open = false;
    // The first one lies on top.
    for (size_t i = shades.size(); i-- > 0;) {
        Shade &s = shades[i];
        const D2D1_COLOR_F ink = color(s.color);
        if (s.inset != inset || ink.a <= 0) continue;
        if (cuts && !open) {
            float reach = 0;
            for (const Shade &one : shades) if (!one.inset) reach = std::max(reach, reachOf(one) + 1);
            auto own = n.outline(), area = inset ? own : around({-reach, -reach, w + 2 * reach, h + 2 * reach}, own.Get());
            if (!area) return;
            d.dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), area.Get()), nullptr);
            open = true;
        }
        const float far_ = s.blur * 1.5f + std::abs(s.spread) + std::abs(s.x) + std::abs(s.y) + 1;
        auto caster = [&]() -> Com<ID2D1Geometry> {
            if (!inset) return grown(n, s.spread, {s.x, s.y});
            // What falls in from outside: all but the hole that is left.
            auto hole = grown(n, -s.spread, {s.x, s.y});
            return around({-far_, -far_, w + 2 * far_, h + 2 * far_}, hole.Get());
        };
        if (s.blur <= 0) {
            if (auto g = caster()) d.dc->FillGeometry(g.Get(), brush(ink));
            continue;
        }
        if (!s.soft) {
            auto g = caster();
            Recording r(d, true);
            if (!g || !r) continue;
            r.dc()->FillGeometry(g.Get(), brush(D2D1::ColorF(0)));
            auto list = r.end();
            if (!list || !(s.soft = effect(d.dc, CLSID_D2D1Shadow, list.Get()))) continue;
            s.soft->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, s.blur / 2);
            s.ink = {-1, 0, 0, 0};
        }
        if (memcmp(&s.ink, &ink, sizeof ink)) { s.soft->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(ink.r, ink.g, ink.b, ink.a)); s.ink = ink; }
        d.dc->DrawImage(s.soft.Get());
    }
    if (open) d.dc->PopLayer();
}

// ---- Cuts

void Looks::Cut::at(float out[9]) const {
    const float k = float(way.at(now()));
    for (int i = 0; i < 9; i++) out[i] = from[i] + (to[i] - from[i]) * k;
}
Rect Looks::Cut::in(Size b, float &radius) const {
    float n[9];
    at(n);
    const float x0 = n[0] + n[4] * b.w, y0 = n[1] + n[5] * b.h, x1 = std::max(b.w - n[2] - n[6] * b.w, x0), y1 = std::max(b.h - n[3] - n[7] * b.h, y0);
    radius = std::min(std::max(n[8], 0.f), std::min(x1 - x0, y1 - y0) / 2);
    return {x0, y0, x1 - x0, y1 - y0};
}

// ---- In the order of drawing

void Looks::push(Draw &d, Node &n) {
    const bool first = begins(d, n);
    // Before anything of the node is there: what is behind it.
    if (backdrop) {
        Backdrop &b = *backdrop;
        b.behind.Reset();
        const float soft = b.softness(), more = 2 * soft;
        if (first && soft > 0 && !(b.flags & 1) && !d.paper && seesThrough()) {
            Rect part = boxed(d.at, {0, 0, n.drawn.w, n.drawn.h});
            b.behind = below(d, {part.x - more, part.y - more, part.w + 2 * more, part.h + 2 * more}, b.corner);
        }
    }
    if (first && !d.paper) shadows(d, n, false);

    layered = false;
    cutting = cut != nullptr;
    if ((filter && filter->any()) || (mask && mask->kind != 0)) taken.begin(d);
    const Rect box{0, 0, n.drawn.w, n.drawn.h};
    if (mask && mask->kind == 0) {
        if (auto b = mask->ramp.brush(d.dc, {box.w, box.h}, d.scale * stretch(d.at))) {
            enter(d, D2D1::LayerParameters1(box.d2d(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1, b.Get()));
            layered = true;
        }
    }
    if (cut) {
        float radius;
        const Rect in = cut->in({box.w, box.h}, radius);
        if (radius <= 0 && d.at._12 == 0 && d.at._21 == 0) enter(d, in.d2d());
        else {
            const float c[4] = {radius, radius, radius, radius};
            enter(d, D2D1::LayerParameters1(in.d2d(), shape(in, c, false).Get()));
        }
    }
}
void Looks::under(Draw &d, Node &n) { if (backdrop) drawBehind(d, n, *backdrop); }
void Looks::filled(Draw &d, Node &n) {
    if (ramp) if (auto b = ramp->brush(d.dc, {n.drawn.w, n.drawn.h}, d.scale * stretch(d.at))) {
        if (!n.rounded()) d.dc->FillRectangle({0, 0, n.drawn.w, n.drawn.h}, b.Get());
        else if (auto g = n.outline()) d.dc->FillGeometry(g.Get(), b.Get());
    }
    if (shading) shading->draw(d, n);
}
void Looks::over(Draw &d, Node &n) { if (!d.paper) shadows(d, n, true); }
bool Looks::edge(Draw &d, Node &n) {
    if (!rim) return false;
    float wide[4];
    const bool given = n.sided && (n.widths[0] > 0 || n.widths[1] > 0 || n.widths[2] > 0 || n.widths[3] > 0);
    for (int i = 0; i < 4; i++) wide[i] = std::max(given ? n.widths[i] : n.paint.borderWidth, 0.f);
    const float l = wide[0], t = wide[1], r = wide[2], b = wide[3], w = n.drawn.w, h = n.drawn.h;
    if (l + t + r + b <= 0) return false;
    auto ink = rim->brush(d.dc, {w, h}, d.scale * stretch(d.at));
    auto own = n.outline();
    if (!ink || !own) return false;
    if (w - l - r <= 0 || h - t - b <= 0) { d.dc->FillGeometry(own.Get(), ink.Get()); return true; }
    const float c[4] = {n.corners[0] - std::max(l, t), n.corners[1] - std::max(r, t), n.corners[2] - std::max(r, b), n.corners[3] - std::max(l, b)};
    auto hole = shape({l, t, w - l - r, h - t - b}, c, n.smooth);
    ID2D1Geometry *two[2] = {own.Get(), hole.Get()};
    Com<ID2D1GeometryGroup> ring;
    if (!hole || FAILED(gfx().d2dFactory->CreateGeometryGroup(D2D1_FILL_MODE_ALTERNATE, two, 2, &ring))) return false;
    d.dc->FillGeometry(ring.Get(), ink.Get());
    return true;
}
void Looks::pop(Draw &d, Node &n) {
    if (cutting) leave(d);
    if (layered) leave(d);
    cutting = false;
    layered = false;
    if (backdrop) backdrop->behind.Reset();
    Com<ID2D1Image> image = taken.end(d);
    if (!image) return;
    if (filter) image = filter->through(d.dc, image.Get(), d.at);
    if (mask && mask->kind != 0) {
        d.dc->SetTransform(d.at);
        Recording r(d);
        if (!r) return;
        Draw m = d;
        m.dc = r.dc();
        m.picture = true;
        const Rect box{0, 0, n.drawn.w, n.drawn.h};
        if (!mask->kept.again) mask->kept.again = [ref = Ref(&n)] { if (Node *n = ref.get()) n->redraw(); };
        m.dc->PushAxisAlignedClip(box.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const auto *at = reinterpret_cast<const uint8_t *>(mask->what.data());
        if (mask->kind == 1) picture(m, mask->what, box, D2D1::ColorF(0), &mask->kept);
        else canvas(m, Reader{at, at + mask->what.size()}, {box.w, box.h}, {}, &mask->kept);
        m.dc->PopAxisAlignedClip();
        auto by = r.end();
        auto cutOut = effect(d.dc, CLSID_D2D1AlphaMask, image.Get());
        if (!by || !cutOut) return;
        cutOut->SetInput(1, by.Get());
        image = outputOf(cutOut.Get());
    }
    d.dc->SetTransform(PLAIN);
    if (filter) blendIn(d.dc, image.Get(), filter->blend); else d.dc->DrawImage(image.Get());
}
bool Looks::reaches(Node &n, Point p) {
    if (!cut) return true;
    float radius;
    const Rect in = cut->in({n.drawn.w, n.drawn.h}, radius);
    if (!in.contains(p)) return false;
    const float x = std::max({in.x + radius - p.x, p.x - (in.x + in.w - radius), 0.f}), y = std::max({in.y + radius - p.y, p.y - (in.y + in.h - radius), 0.f});
    return x * x + y * y <= radius * radius;
}
float Looks::reach(Node &) {
    float most = 0;
    for (const Shade &s : shades) if (!s.inset) most = std::max(most, reachOf(s) + 1);
    return filter ? std::max(most, filter->reach()) : most;
}
float Looks::reads(Node &) {
    float most = -1;
    if (backdrop && !(backdrop->flags & 1)) most = 2 * backdrop->softness();
    // A blur of what is drawn needs all of it, whichever part of it changed.
    if (filter && (filter->blur > 0 || filter->drops())) most = std::max(most, filter->reach());
    return most;
}

bool Looks::tops(Node &n, Rect part) {
    // A shadow that falls in lies along the edges, over what is there.
    float most = 0;
    for (const Shade &s : shades) if (s.inset && color(s.color).a > 0) most = std::max(most, reachOf(s));
    return most > 0 && (part.x < most || part.y < most || part.x + part.w > n.drawn.w - most || part.y + part.h > n.drawn.h - most);
}

// ---- Facets

static void cutTo(Node &n, Reader r) {
    if (!r.has()) {
        if (Looks *l = n.get<Looks>()) { l->cut.reset(); Looks::changed(n); }
        return;
    }
    Looks &l = Looks::of(n);
    if (!l.cut) l.cut = std::make_unique<Looks::Cut>();
    Looks::Cut &c = *l.cut;
    c.at(c.from);
    for (float &one : c.to) { one = r.f32(); if (!std::isfinite(one)) one = 0; }
    c.way.set(1);
    n.redraw();
    // It goes there as the node goes to its place.
    if (n.last.known && !reduceMotion()) afterCommit([ref = Ref(&n)] {
        Node *n = ref.get();
        Looks *l = n ? n->get<Looks>() : nullptr;
        motion::Way way;
        if (!l || !l->cut || !motion::frameWay(*n, way) || !way.lasts()) return;
        Looks::Cut &c = *l->cut;
        c.way.set(0);
        c.way.go(1, way);
        if (!c.ticket) c.ticket = frames([ref](double ms) {
            Node *n = ref.get();
            Looks *l = n ? n->get<Looks>() : nullptr;
            if (!l || !l->cut) return false;
            n->redraw();
            if (l->cut->way.moves(ms)) return true;
            l->cut->way.set(1);
            l->cut->ticket = 0;
            return false;
        });
    });
}

VEIN_LOAD {
    onFacet(200, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) Looks::of(*n).ramp.emplace().read(r); else if (Looks *l = n->get<Looks>()) l->ramp.reset();
        Looks::changed(*n);
    });
    onFacet(201, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) Looks::of(*n).rim.emplace().read(r); else if (Looks *l = n->get<Looks>()) l->rim.reset();
        Looks::changed(*n);
    });
    onFacet(202, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        Looks &l = Looks::of(*n);
        l.shades.clear();
        for (uint32_t left = std::min(r.has() ? r.u32() : 0u, 16u); left && r.at < r.end; left--) {
            Looks::Shade s;
            s.x = r.f32(); s.y = r.f32(); s.blur = std::max(r.f32(), 0.f); s.spread = r.f32();
            s.color = r.color();
            s.inset = r.flag();
            l.shades.push_back(std::move(s));
        }
        Looks::changed(*n);
    });
    onFacet(205, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        Looks &l = Looks::of(*n);
        l.mask.reset();
        if (r.has()) {
            l.mask = std::make_unique<Looks::Mask>();
            l.mask->kind = std::min(r.u32(), 2u);
            if (l.mask->kind == 0) l.mask->ramp.read(r);
            else if (l.mask->kind == 1) l.mask->what = r.str();
            else if (r.at < r.end) l.mask->what.assign(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at));
        }
        Looks::changed(*n);
    });
    onFacet(612, [](uint32_t, Node *n, Reader r) { if (n) cutTo(*n, r); });
}
}
