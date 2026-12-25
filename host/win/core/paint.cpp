// Adapted from other work and changed; see THIRD_PARTY.md.
//
// What a window shows. Only what changed is drawn: each node knows what it covered, and one that says `redraw` has that and
// what it covers now drawn again, with everything else that lies there. What other devices draw lies between sheets of ours.
#include "core.h"
#include <d2d1_1helper.h>

namespace vein {

/// The visual of a node, in its window.
struct Composed : Extra {
    Com<IDCompositionVisual> visual, frame; // the node's; ours around it, which cuts it to round corners
    Painter *of = nullptr;
    Placement last{};
    Rect covers;                            // of the window, in points
    float cut[4] = {};
    D2D1_RECT_F cutTo{};
    int above = 0;                          // the sheet it lies on
    bool placed = false;
    void gone(Node &n) override { if (of) of->forget(n); }
};

static Rect join(Rect a, Rect b) {
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    const float x = std::min(a.x, b.x), y = std::min(a.y, b.y);
    return {x, y, std::max(a.x + a.w, b.x + b.w) - x, std::max(a.y + a.h, b.y + b.h) - y};
}
static bool empty(Rect r) { return !(r.w > 0 && r.h > 0); }
static bool meet(Rect a, Rect b) { return !empty(overlap(a, b)); }
static Rect grown(Rect r, float by) { return {r.x - by, r.y - by, r.w + 2 * by, r.h + 2 * by}; }

// ---- What asks to be drawn

static auto &painters() { static auto &all = *new std::vector<Painter *>; return all; }
Painter::Painter(Win &w) : win(w) { painters().push_back(this); }
Painter::~Painter() {
    for (Node *n : visuals) if (auto *c = n->get<Composed>()) { c->of = nullptr; c->visual.Reset(); c->frame.Reset(); }
    for (Node *n : touched) n->last.touched = false;
    painters().erase(std::find(painters().begin(), painters().end(), this));
}
Node::~Node() {
    if (last.known) for (Painter *p : painters()) p->forget(*this);
    forgotten(*this);
}

void Painter::all() { whole = true; }
void Painter::stain(Rect r) { if (!whole && !empty(r)) stains.push_back(r); }
void Painter::touch(Node &n) {
    if (whole || n.last.touched) return;
    n.last.touched = n.last.known = true;
    touched.push_back(&n);
    // Where it was; it may be somewhere else, or nowhere, when it is drawn.
    stain(n.last.all);
}
void Painter::left(Node &n) {
    stain(n.last.all);
    // Another window may get it, and has to hear of it anew.
    const std::function<void(Node &)> none = [&](Node &one) {
        if (one.last.touched) { one.last.touched = false; touched.erase(std::remove(touched.begin(), touched.end(), &one), touched.end()); }
        for (Node *c : one.children) none(*c);
        if (Node *in = one.inside(); in && in != &one) none(*in);
    };
    none(n);
}
void Painter::forget(Node &n) {
    if (n.last.touched) touched.erase(std::remove(touched.begin(), touched.end(), &n), touched.end());
    readers.erase(std::remove_if(readers.begin(), readers.end(), [&](auto &one) { return one.node == &n; }), readers.end());
    if (auto i = std::find(visuals.begin(), visuals.end(), &n); i != visuals.end()) {
        visuals.erase(i);
        if (auto *c = n.get<Composed>()) {
            for (Sheet &s : sheets) if (auto at = std::find(s.has.begin(), s.has.end(), c->frame.Get()); at != s.has.end()) { s.layer->RemoveVisual(*at); s.has.erase(at); }
            if (c->frame) c->frame->RemoveAllVisuals();
            c->visual.Reset(); c->frame.Reset();
            c->of = nullptr;
        }
        win.wake();
    }
}
void Node::redraw() { if (Window *w = window()) w->redraw(*this); }

// ---- What it covers

/// What is around `n`, from the window on: false when some of it does not show.
bool Painter::surroundings(const Node &n, Matrix &at, Rect &visible, float &opacity) {
    std::vector<Node *> around;
    for (Node *p = n.parent; p; p = p->parent) around.push_back(p);
    if (around.empty() ? &n != win.content : around.back() != win.content) return false;
    at = D2D1::Matrix3x2F::Identity();
    visible = {0, 0, win.size().w, win.size().h};
    opacity = 1;
    for (size_t i = around.size(); i-- > 0;) {
        Node &p = *around[i];
        Stand s;
        if (!stand(p, at, false, s)) return false;
        at = s.at;
        opacity *= s.own;
        if (clips(p)) visible = overlap(visible, boxOf(at, {0, 0, p.drawn.w, p.drawn.h}));
    }
    return true;
}
/// Notes what `n` and all in it cover, and answers with it.
Rect Painter::mark(Node &n, const Matrix &around, Rect visible) {
    auto &k = n.last;
    k.known = true;
    k.all = k.own = {};
    k.paints = k.edged = false;
    if (n.visual() && std::find(visuals.begin(), visuals.end(), &n) == visuals.end()) visuals.push_back(&n);
    Stand s;
    if (!stand(n, around, false, s)) return {};
    const Rect bounds{0, 0, n.drawn.w, n.drawn.h};
    k.own = overlap(visible, boxOf(s.at, grown(bounds, s.reach)));
    const bool there = !empty(k.own), cut = clips(n);
    if (!there && (cut || n.children.empty()) && n.inside() == &n) return {};
    const bool lined = s.shown.ring.width > 0 || s.shown.width > 0 || n.sided;
    k.edged = there && (lined || !n.decors.empty());
    k.paints = there && (lined || n.kind != K_BOX || s.shown.bg.a > 0 || n.paint.flags & F_SHADOW || !n.decors.empty());
    float reads = -1;
    if (there) for (Decor *one : n.decors) reads = std::max(reads, one->reads(n));
    auto reader = std::find_if(readers.begin(), readers.end(), [&](auto &one) { return one.node == &n; });
    if (reads < 0) { if (reader != readers.end()) readers.erase(reader); }
    else {
        // Also what is cut off around it: it reads the pixels and not what shows of them.
        const Rect from = boxOf(s.at, grown(bounds, std::max(reads, s.reach)));
        if (reader != readers.end()) reader->from = from; else readers.push_back({&n, from});
    }
    k.all = k.own;
    const Rect within = cut ? overlap(visible, boxOf(s.at, bounds)) : visible;
    if (cut && empty(within)) return k.all;
    if (Node *in = n.inside(); in && in != &n) k.all = join(k.all, mark(*in, s.at, within));
    else for (Node *c : n.children) k.all = join(k.all, mark(*c, s.at, within));
    return k.all;
}

// ---- Visuals of other devices

/// Finds where each is and what of it shows.
void Painter::placeVisuals() {
    const float dots = win.dots;
    for (size_t i = 0; i < visuals.size();) {
        Node &n = *visuals[i];
        IDCompositionVisual *v = n.visual();
        Composed *c = n.get<Composed>();
        const Node *top = &n;
        while (top->parent) top = top->parent;
        if (!v || top != win.content) {
            forget(n);
            n.drop<Composed>();
            continue;
        }
        if (!c) c = &n.ensure<Composed>();
        if (c->visual.Get() != v || c->of != this) {
            if (c->of && c->of != this) c->of->forget(n);
            c->of = this;
            if (!c->frame && FAILED(gfx().dcomp->CreateVisual(&c->frame))) { i++; continue; }
            c->frame->RemoveAllVisuals();
            c->visual = v;
            c->placed = false; // it knows nothing of where it is
            c->frame->AddVisual(v, FALSE, nullptr);
        }
        Placement p = c->last;
        Matrix at;
        Rect visible;
        Stand s;
        p.shown = surroundings(n, at, visible, p.opacity) && stand(n, at, false, s);
        if (p.shown) {
            c->covers = overlap(visible, boxOf(s.at, {0, 0, n.drawn.w, n.drawn.h}));
            p.at = times(s.at, D2D1::Matrix3x2F::Scale(dots, dots));
            p.bounds = {0, 0, n.drawn.w, n.drawn.h};
            p.clip = {c->covers.x * dots, c->covers.y * dots, (c->covers.x + c->covers.w) * dots, (c->covers.y + c->covers.h) * dots};
            p.opacity *= s.own;
            p.shown = !empty(c->covers);
        }
        if (p.shown) roundOff(n, *c);
        const Placement &q = c->last;
        const bool same = c->placed && p.shown == q.shown && p.opacity == q.opacity && !memcmp(&p.at, &q.at, sizeof p.at) && !memcmp(&p.bounds, &q.bounds, sizeof p.bounds)
            && !memcmp(&p.clip, &q.clip, sizeof p.clip);
        c->last = p;
        if (!same) { c->placed = true; news.push_back(Ref(&n)); }
        i++;
    }
}
/// What clips it says what it shows; the round corners of the nearest that has some are cut here.
void Painter::roundOff(Node &n, Composed &c) {
    float cut[4] = {};
    D2D1_RECT_F to{};
    for (Node *p = &n; p; p = p->parent) {
        if (!clips(*p) || !p->rounded()) continue;
        Matrix at;
        Rect visible;
        float opacity;
        Stand s;
        if (!surroundings(*p, at, visible, opacity) || !stand(*p, at, false, s) || !straight(s.at) || s.at._11 <= 0 || s.at._22 <= 0) break;
        const Rect r = boxOf(s.at, {0, 0, p->drawn.w, p->drawn.h});
        const float k = win.dots, most = std::min(r.w, r.h) / 2 * k;
        to = {r.x * k, r.y * k, (r.x + r.w) * k, (r.y + r.h) * k};
        for (int i = 0; i < 4; i++) cut[i] = std::min(p->corners[i] * s.at._11 * k, most);
        break;
    }
    if (!memcmp(cut, c.cut, sizeof cut) && !memcmp(&to, &c.cutTo, sizeof to)) return;
    memcpy(c.cut, cut, sizeof cut);
    c.cutTo = to;
    if (to.right <= to.left) { c.frame->SetClip(static_cast<IDCompositionClip *>(nullptr)); return; }
    Com<IDCompositionRectangleClip> clip;
    if (FAILED(gfx().dcomp->CreateRectangleClip(&clip))) return;
    clip->SetLeft(to.left); clip->SetTop(to.top); clip->SetRight(to.right); clip->SetBottom(to.bottom);
    clip->SetTopLeftRadiusX(cut[0]); clip->SetTopLeftRadiusY(cut[0]);
    clip->SetTopRightRadiusX(cut[1]); clip->SetTopRightRadiusY(cut[1]);
    clip->SetBottomRightRadiusX(cut[2]); clip->SetBottomRightRadiusY(cut[2]);
    clip->SetBottomLeftRadiusX(cut[3]); clip->SetBottomLeftRadiusY(cut[3]);
    c.frame->SetClip(clip.Get());
}
/// Goes through the tree as it is drawn. What lies over a visual that came before it begins a new sheet above that.
struct Painter::Survey {
    static const int MOST = 8;
    Painter &p;
    int now = 0;
    std::vector<Rect> open;          // the visuals on the present sheet
    std::vector<std::vector<Node *>> order{1};
    void cover(Rect r) {
        if (now + 1 >= MOST || std::none_of(open.begin(), open.end(), [&](Rect v) { return meet(v, r); })) return;
        now++;
        open.clear();
        order.emplace_back();
    }
    void go(Node &n) {
        auto &k = n.last;
        if (empty(k.all) || n.hidden) return;
        if (k.paints) cover(k.own);
        const auto from = uint8_t(now);
        const size_t before = open.size();
        if (auto *c = n.get<Composed>(); c && c->of == &p && c->last.shown) { c->above = now; open.push_back(c->covers); order.back().push_back(&n); }
        if (Node *in = n.inside(); in && in != &n) go(*in);
        else for (bool pinned : {false, true})
            for (size_t i = 0; i < n.children.size(); i++) if (sticks(*n.children[i]) == pinned) go(*n.children[i]);
        if (k.edged && !open.empty() && (now != from || open.size() > before)) edge(n, now == from ? before : 0);
        const auto to = uint8_t(now);
        if (k.from != from || k.to != to) { k.from = from; k.to = to; p.stain(k.all); }
    }
    /// Its border, and what its decorations draw last, over a visual in it.
    void edge(Node &n, size_t first) {
        Matrix at;
        Rect visible;
        float opacity;
        Stand s;
        if (!p.surroundings(n, at, visible, opacity) || !stand(n, at, false, s)) return;
        float wide = s.shown.width, round = 0;
        if (n.sided) for (float w : n.widths) wide = std::max(wide, w);
        for (float c : n.corners) round = std::max(round, c);
        const Rect inner = boxOf(s.at, grown({0, 0, n.drawn.w, n.drawn.h}, -(wide + round * 0.3f)));
        Matrix back = s.at;
        const bool can = invert(back);
        for (size_t i = first; i < open.size(); i++) {
            const Rect v = open[i], in = overlap(v, inner);
            bool over = (wide > 0 || s.shown.ring.width > 0) && (std::abs(in.w - v.w) > 0.01f || std::abs(in.h - v.h) > 0.01f);
            for (Decor *d : n.decors) over = over || (can && d->tops(n, boxOf(back, v)));
            if (over) { cover(v); return; }
        }
    }
};
void Painter::arrange() {
    size_t count = 1;
    if (std::any_of(visuals.begin(), visuals.end(), [](Node *n) { auto *c = n->get<Composed>(); return c && c->last.shown; })) {
        Survey s{*this};
        s.go(*win.content);
        if (win.buttons()) s.cover(win.strip());
        count = size_t(s.now) + 1;
        s.order.resize(count);
        order = std::move(s.order);
    } else order.assign(1, {});
    if (count != used) { used = count; whole = true; }
}
/// The visuals of the window from the bottom up: a sheet of ours, what lies on it, the next sheet.
void Painter::stack() {
    if (stacked != used) {
        root->RemoveAllVisuals();
        for (size_t i = 0; i < used; i++) { root->AddVisual(sheets[i].picture.Get(), FALSE, nullptr); root->AddVisual(sheets[i].layer.Get(), FALSE, nullptr); }
        root->AddVisual(over.Get(), FALSE, nullptr);
        stacked = used;
    }
    std::vector<std::vector<IDCompositionVisual *>> want(sheets.size());
    for (size_t i = 0; i < used; i++) for (Node *n : order[i]) if (auto *c = n->get<Composed>(); c && c->frame) want[i].push_back(c->frame.Get());
    // What does not show stays where its part can make it ready.
    for (Node *n : visuals) if (auto *c = n->get<Composed>(); c && c->frame && !c->last.shown) want[0].push_back(c->frame.Get());
    for (size_t i = 0; i < want.size(); i++) if (want[i] != sheets[i].has) sheets[i].layer->RemoveAllVisuals();
    for (size_t i = 0; i < want.size(); i++) if (want[i] != sheets[i].has) {
        for (auto *v : want[i]) sheets[i].layer->AddVisual(v, FALSE, nullptr);
        sheets[i].has = std::move(want[i]);
    }
}
void Painter::tellVisuals() { for (Ref r : std::exchange(news, {})) if (Node *n = r.get()) if (auto *c = n->get<Composed>()) n->placed(c->last); }
void Painter::rest() {
    // Nothing is lost by drawing all of it when it comes back.
    whole = true;
    for (Node *n : std::exchange(touched, {})) n->last.touched = false;
    stains.clear();
    for (Node *n : visuals) if (auto *c = n->get<Composed>(); c && c->last.shown) { c->last.shown = false; news.push_back(Ref(n)); }
    tellVisuals();
}
void Painter::moved() {
    for (Node *n : visuals) if (auto *c = n->get<Composed>(); c && c->placed) news.push_back(Ref(n));
    tellVisuals();
}

// ---- Surfaces

void Painter::drop() {
    if (gfx().dc) gfx().dc->SetTarget(nullptr);
    for (Sheet &s : sheets) if (s.layer) s.layer->RemoveAllVisuals();
    sheets.clear();
    root.Reset(); over.Reset(); composition.Reset();
    // Of the device before this one.
    for (Node *n : visuals) if (auto *c = n->get<Composed>()) { if (c->frame) c->frame->RemoveAllVisuals(); c->visual.Reset(); c->frame.Reset(); memset(c->cut, 0, sizeof c->cut); c->cutTo = {}; }
    has = {};
    stacked = 0;
    whole = true;
}
HRESULT Painter::surface(Sheet &s) {
    const Gfx &g = gfx();
    HRESULT hr = S_OK;
    if (!s.picture) {
        if (FAILED(hr = g.dcomp->CreateVisual(&s.picture)) || FAILED(hr = g.dcomp->CreateVisual(&s.layer))) return hr;
    }
    if (s.bitmap) return S_OK;
    if (s.chain && FAILED(s.chain->ResizeBuffers(0, has.cx, has.cy, DXGI_FORMAT_UNKNOWN, 0))) s.chain.Reset();
    if (!s.chain) {
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Width = has.cx; d.Height = has.cy;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 2;
        d.Scaling = DXGI_SCALING_STRETCH; // the only one a composition's may have
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; // the buffer drawn into next holds the frame before the last
        d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        Com<IDXGIAdapter> adapter;
        Com<IDXGIFactory2> factory;
        if (SUCCEEDED(hr = g.dxgi->GetAdapter(&adapter)) && SUCCEEDED(hr = adapter->GetParent(IID_PPV_ARGS(&factory)))) hr = factory->CreateSwapChainForComposition(g.d3d, &d, nullptr, &s.chain);
        if (SUCCEEDED(hr)) hr = s.picture->SetContent(s.chain.Get());
    }
    Com<IDXGISurface> buffer;
    if (SUCCEEDED(hr)) hr = s.chain->GetBuffer(0, IID_PPV_ARGS(&buffer));
    if (FAILED(hr)) return hr;
    auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * win.dots, 96 * win.dots);
    return g.dc->CreateBitmapFromDxgiSurface(buffer.Get(), &p, &s.bitmap);
}
bool Painter::failed(HRESULT hr, const char *what) {
    whole = true;
    if (isLost(hr)) { lostDevice(hr); return false; }
    log("%s: 0x%08lx", what, hr);
    // Nobody else asks for the frame that is missing. An error that stays is not tried for ever.
    if (++failures <= 5) after(100u * uint32_t(failures), [h = win.window] { if (Win *w = winOf(h)) w->wake(); });
    return false;
}
/// The devices are there and as large as the window.
bool Painter::ready() {
    const Gfx &g = gfx();
    HRESULT hr;
    if (generation != g.generation) drop();
    if (!composition) {
        generation = g.generation;
        if (FAILED(hr = g.dcomp->CreateTargetForHwnd(win.window, TRUE, &composition)) || FAILED(hr = g.dcomp->CreateVisual(&root)) || FAILED(hr = g.dcomp->CreateVisual(&over))) { drop(); return failed(hr, "no composition"); }
        composition->SetRoot(root.Get());
    }
    if (has.cx != win.pixels.cx || has.cy != win.pixels.cy || dots != win.dots) {
        g.dc->SetTarget(nullptr);
        for (Sheet &s : sheets) s.bitmap.Reset();
        has = win.pixels;
        dots = win.dots;
        whole = true;
    }
    return true;
}

// ---- Which part of it

static int64_t area(const RECT &r) { return int64_t(r.right - r.left) * (r.bottom - r.top); }
static RECT around(const RECT &a, const RECT &b) { return {std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom)}; }
static bool touching(const RECT &a, const RECT &b) { return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom; }
/// Together where they meet (the same would be drawn twice) or where that adds nothing, and then the cheapest pairs, until
/// there are few: the tree is gone through once for each.
static std::vector<RECT> merged(std::vector<RECT> all) {
    static const size_t MOST = 6;
    std::sort(all.begin(), all.end(), [](auto &a, auto &b) { return area(a) > area(b); });
    std::vector<RECT> kept;
    for (const RECT &r : all) if (std::none_of(kept.begin(), kept.end(), [&](auto &k) { return k.left <= r.left && k.top <= r.top && k.right >= r.right && k.bottom >= r.bottom; })) kept.push_back(r);
    if (kept.size() > 128) { RECT one = kept[0]; for (auto &r : kept) one = around(one, r); return {one}; }
    while (kept.size() > 1) {
        size_t a = 0, b = 0;
        int64_t least = INT64_MAX;
        for (size_t i = 0; i < kept.size(); i++) for (size_t j = i + 1; j < kept.size(); j++) {
            // A pair that meets has to go together whatever it costs.
            const int64_t more = touching(kept[i], kept[j]) ? INT64_MIN : area(around(kept[i], kept[j])) - area(kept[i]) - area(kept[j]);
            if (more < least) { least = more; a = i; b = j; }
        }
        if (least > 0 && kept.size() <= MOST) break;
        kept[a] = around(kept[a], kept[b]);
        kept.erase(kept.begin() + ptrdiff_t(b));
    }
    return kept;
}
/// The pixels of what changed, with all that reads from there.
std::vector<RECT> Painter::pixelsOf(std::vector<Rect> parts) {
    for (bool more = true; more;) {
        more = false;
        for (auto &one : readers) {
            // Its own shows only where it is in full already.
            if (empty(one.from) || std::none_of(parts.begin(), parts.end(), [&](Rect r) { return meet(r, one.from); })) continue;
            if (std::any_of(parts.begin(), parts.end(), [&](Rect r) { const Rect in = overlap(r, one.from); return in.w >= one.from.w - 0.01f && in.h >= one.from.h - 0.01f; })) continue;
            parts.push_back(one.from);
            more = true;
        }
    }
    std::vector<RECT> all;
    for (Rect r : parts) {
        const auto side = [](double v, LONG most) { return std::clamp(LONG(std::clamp(v, -1e6, 1e6)), 0l, most); };
        RECT p{side(std::floor(double(r.x) * dots), has.cx), side(std::floor(double(r.y) * dots), has.cy), side(std::ceil((double(r.x) + r.w) * dots), has.cx), side(std::ceil((double(r.y) + r.h) * dots), has.cy)};
        if (p.right > p.left && p.bottom > p.top) all.push_back(p);
    }
    return merged(std::move(all));
}

// ---- A frame

bool Painter::draw() {
    if (!ready()) return false;
    std::vector<RECT> parts;
    bool everything = false;
    {
        Drawing busy;
        auto list = std::exchange(touched, {});
        if (whole) {
            for (Node *n : list) n->last.touched = false;
            mark(*win.content, D2D1::Matrix3x2F::Identity(), {0, 0, win.size().w, win.size().h});
        } else {
            // The outermost ones: marking a node goes through all in it.
            std::vector<Node *> outer;
            for (Node *n : list) {
                const Node *p = n->parent;
                while (p && !p->last.touched) p = p->parent;
                if (!p) outer.push_back(n);
            }
            for (Node *n : list) n->last.touched = false;
            for (Node *n : outer) {
                Matrix at;
                Rect visible;
                float opacity;
                if (!surroundings(*n, at, visible, opacity)) { n->last.all = n->last.own = {}; continue; }
                const Rect now = mark(*n, at, visible);
                stain(now);
                for (Node *p = n->parent; p; p = p->parent) p->last.all = join(p->last.all, now);
            }
        }
        placeVisuals();
        arrange();
        const bool fresh = std::exchange(whole, false);
        auto changed = std::exchange(stains, {});
        if (fresh || !changed.empty()) {
            while (sheets.size() < used) sheets.emplace_back();
            for (size_t i = 0; i < used; i++) if (HRESULT hr = surface(sheets[i]); FAILED(hr)) { drop(); return failed(hr, "no surface to draw on"); }
            // The buffer has the frame before the last one, so what that one changed is missing in it as well.
            everything = fresh || earlierWhole;
            if (!everything) {
                std::vector<Rect> missing = changed;
                missing.insert(missing.end(), earlier.begin(), earlier.end());
                parts = pixelsOf(std::move(missing));
                int64_t sum = 0;
                for (auto &r : parts) sum += area(r);
                everything = sum * 10 > int64_t(has.cx) * has.cy * 7;
            }
            earlierWhole = fresh;
            earlier = std::move(changed);
            if (everything) parts.assign(1, {0, 0, has.cx, has.cy});
        }
        stack();
        for (size_t i = 0; i < used && !parts.empty(); i++) if (!drawSheet(i, parts, everything)) return false;
    }
    tellVisuals();
    gfx().dcomp->Commit();
    if (wantsGlass && !win.glass && !win.viewed && win.seeing <= 0) post([h = win.window] { if (Win *w = winOf(h)) w->showBackdrop(); });
    return !parts.empty();
}
bool Painter::drawSheet(size_t i, const std::vector<RECT> &parts, bool everything) {
    ID2D1DeviceContext *dc = gfx().dc;
    dc->SetTarget(sheets[i].bitmap.Get());
    dc->SetDpi(96 * dots, 96 * dots);
    dc->BeginDraw();
    // On a surface that may be clear there is no ClearType.
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    for (const RECT &p : parts) {
        const Rect r{p.left / dots, p.top / dots, (p.right - p.left) / dots, (p.bottom - p.top) / dots};
        dc->SetTransform(D2D1::IdentityMatrix());
        dc->PushAxisAlignedClip(r.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
        dc->Clear(i > 0 || win.seeing > 0 ? D2D1::ColorF(0, 0) : color({5, 5}));
        Draw d{dc, &win, dots, 1, D2D1::Matrix3x2F::Identity()};
        if (used > 1) d.sheet = int(i);
        drawTree(d, *win.content, r);
        dc->SetTransform(D2D1::IdentityMatrix());
        if (i + 1 == used && win.buttons() && meet(r, win.strip())) win.drawButtons(d);
        dc->SetTransform(D2D1::IdentityMatrix());
        dc->PopAxisAlignedClip();
    }
    HRESULT hr = dc->EndDraw();
    dc->SetTarget(nullptr);
    if (SUCCEEDED(hr)) {
        DXGI_PRESENT_PARAMETERS changed{};
        if (!everything) { changed.DirtyRectsCount = UINT(parts.size()); changed.pDirtyRects = const_cast<RECT *>(parts.data()); }
        hr = sheets[i].chain->Present1(i ? 0 : 1, 0, &changed);
    }
    if (FAILED(hr)) return failed(hr, "a frame did not come out");
    failures = 0;
    return true;
}
}
