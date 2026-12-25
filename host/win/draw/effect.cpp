// Shaders over what other nodes draw: `View.effect` and `View.changing` over their children or a whole window, and overlays and
// pages that come and go through one. vein/effect.blood
#include "effect.h"
#include "shader.h"
#include "../motion/motion.h"
#include "../overlay/overlay.h"
#include <d2d1effects.h>
#include <d2d1effects_2.h>

namespace vein::art {

// ---- Pictures that stay

/// The part `area` of an image, in points, as bits of its own, over a color.
static Com<ID2D1Bitmap1> flat(ID2D1Image *image, Rect area, float scale, D2D1_COLOR_F ground) {
    if (!image || !(area.w > 0) || !(area.h > 0)) return nullptr;
    const float dots = std::min({scale, 8192 / area.w, 8192 / area.h});
    Com<ID2D1DeviceContext> dc;
    Com<ID2D1Bitmap1> to;
    const auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * dots, 96 * dots);
    if (FAILED(gfx().d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))
        || FAILED(dc->CreateBitmap({uint32_t(std::ceil(area.w * dots)), uint32_t(std::ceil(area.h * dots))}, nullptr, 0, p, &to))) return nullptr;
    dc->SetTarget(to.Get());
    dc->SetDpi(96 * dots, 96 * dots);
    dc->BeginDraw();
    dc->Clear(ground);
    dc->SetTransform(D2D1::Matrix3x2F::Translation(-area.x, -area.y));
    dc->DrawImage(image);
    const HRESULT hr = dc->EndDraw();
    dc->SetTarget(nullptr);
    return SUCCEEDED(hr) ? to : nullptr;
}
/// Bits that belong at `corner`, in the points that `at` brings to the window's, as an image that lies there.
static Com<ID2D1Image> laid(Draw &d, ID2D1Bitmap1 *b, Point corner, const Matrix &at) {
    if (!b) return nullptr;
    Recording r(d, true);
    if (!r) return nullptr;
    const auto s = b->GetSize();
    r.dc()->SetTransform(at);
    r.dc()->DrawBitmap(b, D2D1::RectF(corner.x, corner.y, corner.x + s.width, corner.y + s.height), 1, D2D1_INTERPOLATION_MODE_LINEAR);
    return r.end();
}
static Rect grown(Size s, float by) { return {-by, -by, s.w + 2 * by, s.h + 2 * by}; }
/// The content of a window, which has no slot to find it by; null when the window is gone.
static Node *rootOf(Window *w) { const auto &all = windows(); return w && std::find(all.begin(), all.end(), w) != all.end() ? w->root() : nullptr; }
/// It can be seen, at least in part.
static bool inSight(Node *n) {
    Window *w = n ? n->window() : nullptr;
    if (!w || !w->open()) return false;
    const Rect r = seenOf(*n);
    return r.w > 0 && r.h > 0;
}

/// A picture of what was, and how far what follows has come.
struct Still {
    Com<ID2D1Bitmap1> bits;
    Rect area;                 // of the node, in its points
    uint32_t generation = 0;
    double began = 0;          // when the first frame was drawn
    bool good() const { return bits && generation == gfx().generation; }
    static Still of(Node &n, float reach) {
        Still s;
        Window *w = n.window();
        s.area = grown({n.drawn.w, n.drawn.h}, reach);
        s.generation = gfx().generation;
        s.bits = flat(vein::picture(n).Get(), s.area, w ? w->scale() : 1, n.host ? color({5, 5}) : D2D1::ColorF(0, 0)); // a window shows on its ground
        return s;
    }
    /// 0 to 1, and past that.
    double share(double secs) {
        const double ms = now();
        if (began == 0) began = ms;
        return secs > 0 ? (ms - began) / 1000 / secs : 1;
    }
};

// ---- What moves an effect

enum { BY_TIME = 0, BY_SCROLL_X, BY_SCROLL_Y, BY_DRAG_X, BY_DRAG_Y };
static double held(double x, double low, double high) { return high == low ? 0 : std::clamp((x - low) / (high - low), 0.0, 1.0); }

/// Facet 603.
struct Driver {
    uint32_t by = BY_TIME, passes = 0, way = 0;
    bool mirrored = false, taken = false;
    double each = 0, delay = 0, since = 0;
    uint64_t name = 0;
    double rest = 0, low = 0, high = 1, input = 0;
    motion::Way shape;
    motion::Clock clock;
    vein::Stop stop;
    ~Driver() { if (stop) stop(); }
    bool drags() const { return by >= BY_DRAG_X; }
    Node *scroll(Node &n) const { return by == BY_SCROLL_X || by == BY_SCROLL_Y ? name ? motion::scrollNamed(name) : scrollAround(&n) : nullptr; }
};

// ---- An effect

class EffectNode;
/// Lies on the box an effect's children are in.
struct Lens final : Decor {
    EffectNode *of = nullptr;
    Taking taking;
    Com<ID2D1Bitmap1> behind;
    Point corner;
    void push(Draw &d, Node &n) override;
    void pop(Draw &d, Node &n) override;
    float reach(Node &) override;
    float reads(Node &) override;
};
/// The ones for windows, as they were added.
static std::vector<EffectNode *> &wholes() { static auto &all = *new std::vector<EffectNode *>; return all; }
/// Those that something other than a clock may move.
static std::vector<EffectNode *> &followers() { static auto &all = *new std::vector<EffectNode *>; return all; }

class EffectNode final : public Node {
public:
    Node &in = *new Node;       // goes with this one, as all that is inside
    bool changes = false, whole = false;
    float reach_ = 0;

    EffectNode() {
        in.parent = this;
        auto &l = in.ensure<Lens>();
        l.of = this;
        in.decorate(&l);
    }
    ~EffectNode() override { end(); }
    void gone() override { end(); }
    Node *inside() override { return &in; }
    void setFrame(Rect r, bool animate) override {
        Node::setFrame(r, animate);
        in.frame = in.drawn = {0, 0, r.w, r.h};
    }
    /// The node it is over.
    Node *over() const { return whole ? rootOf(on) : const_cast<Node *>(&in); }
    /// Its source compiles.
    bool ready() const { return program && *program; }
    /// It draws in place of what it is over.
    bool active() const { return change ? true : !changes && ready(); }
    bool asks(int picture) const { return active() && !change && program->asks(picture); }

    void args(Reader r) override {
        const uint32_t kind = r.u32();
        changes = kind & 1;
        whole = kind & 2;
        const std::string_view text = r.str();
        numbers = readNumbers(r);
        watch.pause(paused = r.flag());
        reach_ = r.f32();
        if (whole || !(reach_ > 0)) reach_ = 0;
        if (text != source) {
            source = text;
            kept.Reset();
            program = programOf(source, [ref = Ref(this), source = source] {
                auto *me = static_cast<EffectNode *>(ref.get());
                if (!me || me->source != source) return;
                me->program = programOf(source);
                me->again();
            });
        }
        if (changes) {
            uint64_t to = r.u32();
            to |= uint64_t(r.u32()) << 32;
            secs = r.f32();
            plain = r.flag();
            if (set && to != value) begin();
            value = to;
        } else {
            const double to = r.f32();
            ways = r.at && r.at < r.end ? motion::readWay(r) : motion::Way{};
            if (!set || reduceMotion()) own.set(to); else if (to != own.goal()) own.go(to, ways);
        }
        set = true;
        if (whole) { if (std::find(wholes().begin(), wholes().end(), this) == wholes().end()) wholes().push_back(this); }
        else std::erase(wholes(), this);
        redraw();
        again();
    }
    void drive(Reader r) {
        driver.reset();
        std::erase(followers(), this);
        if (r.has()) {
            driver = std::make_unique<Driver>();
            Driver &d = *driver;
            const uint32_t by = r.u32();
            d.by = std::min(by & 15, uint32_t(BY_DRAG_Y));
            d.mirrored = by & 16;
            d.each = r.f32(); d.delay = r.f32();
            d.passes = r.u32(); d.way = r.u32();
            r.u32(); // a new run only makes the bytes differ
            d.name = r.u32(); d.name |= uint64_t(r.u32()) << 32;
            d.rest = r.f32(); d.low = r.f32(); d.high = r.f32();
            d.shape = motion::readWay(r);
            d.clock = motion::clockOf(d.shape);
            d.since = now();
            if (d.drags()) d.stop = motion::onDragged(*this, d.by == BY_DRAG_X, [this](float x, bool released) { dragged(x, released); });
            else if (d.by != BY_TIME) followers().push_back(this);
        }
        again();
    }

    /// How far it is, and whether that goes on by itself.
    double progress(bool &going) const {
        const double ms = now();
        auto eased = [&] { going = own.moves(ms); return own.at(ms); };
        going = false;
        if (!driver) return eased();
        const Driver &d = *driver;
        if (d.drags()) return d.taken ? held(d.rest + d.input, d.low, d.high) : eased();
        // As transforms do, it stays with Reduce Motion: a clock goes to its end at once, loops and scrolling do nothing.
        const bool rests = reduceMotion();
        if (d.by != BY_TIME) {
            Node *s = rests ? nullptr : d.scroll(*const_cast<EffectNode *>(this));
            if (!s) return eased();
            const Point p = scrolledAlong(s);
            return held(d.by == BY_SCROLL_X ? p.x : p.y, d.low, d.high);
        }
        const double t = (ms - d.since) / 1000 - d.delay;
        const bool turned = d.way & 1;
        bool last = d.each <= 0;
        double pass = last ? 0 : std::floor(t / d.each);
        if (rests) { last = d.passes != 0; pass = last ? 0 : -1; }
        if (pass < 0) { going = !rests; return turned ? 1 : 0; }
        const bool ended = d.passes != 0 && (last || pass >= d.passes);
        bool counts = !last;
        if (ended) { pass = double(d.passes) - 1; counts = true; }
        double x = ended || !counts ? 1 : t / d.each - pass;
        const bool back = turned != (d.way >= 2 && counts && std::fmod(pass, 2) >= 1);
        if (back) x = 1 - x;
        going = !ended && counts;
        return d.shape.lasts() ? d.clock.at(x * d.clock.secs) : x;
    }

    /// The batch may bring a new value: what is there before any of it.
    void comes() {
        Node *at = over();
        if (!changes || !set || !at || secs <= 0 || !inSight(at) || (plain && (reduceMotion() || !ready()))) return;
        ahead = std::make_unique<Still>(Still::of(*at, 0));
        afterCommit([ref = Ref(this)] { if (auto *me = static_cast<EffectNode *>(ref.get())) me->ahead.reset(); });
    }

    /// One frame of it over `image`, which lies in the points of the window as `at` puts them there.
    Com<ID2D1Image> through(Draw &d, ID2D1Image *image, const Matrix &at, Size size, ID2D1Image *behind) {
        Recording r(d, true);
        if (!r) return image;
        Draw to = d;
        to.dc = r.dc();
        to.picture = true;
        if (generation != gfx().generation) { kept.Reset(); generation = gfx().generation; }
        Frame f;
        f.at = at;
        f.size = size;
        f.overflow = reach_;
        f.time = watch.seconds();
        f.numbers = &numbers;
        if (change) {
            const float p = float(std::min(change->share(secs), 1.0));
            auto from = change->good() ? laid(d, change->bits.Get(), {change->area.x, change->area.y}, at) : nullptr;
            if (!from) return image;
            if (fades) {
                auto e = effect(to.dc, CLSID_D2D1CrossFade, image);
                if (!e) return image;
                e->SetInput(1, from.Get());
                e->SetValue(D2D1_CROSSFADE_PROP_WEIGHT, p);
                to.dc->DrawImage(e.Get());
                return r.end();
            }
            f.progress = p;
            f.pictures[FROM] = from.Get();
            f.pictures[TO] = image;
        } else {
            bool going;
            f.progress = float(progress(going));
            f.pictures[CONTENT] = image;
            f.pictures[BACKDROP] = behind;
        }
        f.program = program;
        run(to, f);
        return r.end();
    }
    bool follows(Node &scroll) { return driver && driver->scroll(*this) == &scroll; }
    /// It is over another window now, or none.
    void go(Window *to) {
        if (on == to) return;
        Node *was = rootOf(on);
        on = to;
        if (was) was->redraw();
        again();
    }
private:
    std::string source;
    std::vector<float> numbers;
    const Program *program = nullptr;
    Watch watch;
    bool set = false, paused = false, plain = false, fades = false;
    uint64_t value = 0;
    double secs = 0;
    std::unique_ptr<Still> change, ahead;
    motion::Number own{0};
    motion::Way ways;
    std::unique_ptr<Driver> driver;
    Window *on = nullptr;       // the one it is over, when it is for a window
    Ticket ticket = 0;
    Com<ID2D1Effect> kept;
    uint32_t generation = 0;

    void end() {
        if (ticket) stopFrames(std::exchange(ticket, 0));
        driver.reset();
        change.reset();
        ahead.reset();
        std::erase(followers(), this);
        if (std::erase(wholes(), this)) if (Node *n = rootOf(on)) n->redraw();
    }
    /// The value is another, and the children are not yet.
    void begin() {
        Node *at = over();
        const bool seen = at && inSight(at);
        // One that compiles still is waited for.
        if (seen && !program) program = programOf(source);
        const bool shades = seen && ready() && !reduceMotion();
        if (!seen || secs <= 0 || (!shades && plain) || (whole && !ahead)) { change.reset(); return; }
        // What shows now, be it a frame of the change that runs.
        auto from = whole ? std::move(ahead) : std::make_unique<Still>(Still::of(*at, reach_));
        change = from && from->good() ? std::move(from) : nullptr;
        fades = !shades;
    }
    void dragged(float x, bool released) {
        if (!driver) return;
        Driver &d = *driver;
        if (released) {
            if (d.taken) {
                const double to = own.goal();
                own.set(held(d.rest + d.input, d.low, d.high));
                if (reduceMotion()) own.set(to); else own.go(to, ways);
            }
            d.taken = false;
        } else { d.taken = true; d.input = d.by == BY_DRAG_X && d.mirrored ? -x : x; }
        again();
    }
    bool moves() const {
        if (change) return true;
        if (!active()) return false;
        bool going;
        progress(going);
        return going || (program->timed && !paused && !reduceMotion());
    }
public:
    /// Something of it changed: it draws, and goes on for as long as it moves.
    void again() {
        if (Node *n = over()) n->redraw();
        if (ticket || !moves()) return;
        ticket = frames([this](double) {
            Node *at = over();
            if (change && (change->share(secs) >= 1 || !inSight(at))) { change.reset(); if (at) at->redraw(); }
            if (!moves()) {
                ticket = 0;
                if (at) at->redraw(); // where it came to rest
                return false;
            }
            if (inSight(at)) at->redraw();
            return true;
        });
    }
};

void Lens::push(Draw &d, Node &n) {
    behind.Reset();
    if (of->whole || !of->active()) return;
    if (of->asks(BACKDROP)) behind = below(d, boxed(d.at, grown({n.drawn.w, n.drawn.h}, of->reach_)), corner);
    taking.begin(d);
}
void Lens::pop(Draw &d, Node &n) {
    auto image = taking.end(d);
    if (!image) return;
    auto back = laid(d, behind.Get(), corner, PLAIN);
    auto out = of->through(d, image.Get(), d.at, {n.drawn.w, n.drawn.h}, back.Get());
    behind.Reset();
    d.dc->SetTransform(PLAIN);
    if (out) d.dc->DrawImage(out.Get());
}
float Lens::reach(Node &) { return of->active() ? of->reach_ + 1 : 0; }
float Lens::reads(Node &) { return !of->whole && of->active() ? of->reach_ + 1 : -1; }

// ---- What is over a whole window, or a stack of pages

/// What a page or an overlay said with facet 601.
struct Through : Extra {
    std::string source;
    std::vector<float> numbers;
    double secs = 0;
};
/// One that comes or goes.
struct Passage {
    const Program *program;
    std::vector<float> numbers;
    double secs;
    bool back;
    Still still;
    Watch watch;
    std::function<void()> done;
};
/// Lies on what they cover. From the bottom up: what comes or goes, the effect of the window, its change.
struct Stage final : Decor {
    static bool plain;      // while a picture is taken for one that comes or goes
    std::unique_ptr<Passage> passage;
    Ticket ticket = 0;
    Taking taking;

    ~Stage() override { if (ticket) stopFrames(ticket); }
    static Stage &of(Node &n) {
        if (Stage *have = n.get<Stage>()) return *have;
        Stage &s = n.ensure<Stage>();
        n.decorate(&s);
        // Around all else that is on it.
        std::rotate(n.decors.begin(), n.decors.end() - 1, n.decors.end());
        return s;
    }
    /// Of several effects the last one that can draws.
    static EffectNode *shown(Node &n, bool changes) {
        for (size_t i = wholes().size(); i-- > 0;) if (EffectNode *e = wholes()[i]; e->changes == changes && e->active() && e->over() == &n) return e;
        return nullptr;
    }
    bool active(Node &n) const { return !plain && (passage || shown(n, false) || shown(n, true)); }

    void push(Draw &d, Node &n) override {
        if (!active(n) || d.paper || !taking.begin(d)) return;
        // Over a window it is on the ground the window has.
        if (n.host && (d.sheet < 0 || d.sheet == n.last.from)) d.dc->FillRectangle({0, 0, n.drawn.w, n.drawn.h}, brush(color({5, 5})));
    }
    void pop(Draw &d, Node &n) override {
        auto image = taking.end(d);
        if (!image) return;
        const Size size{n.drawn.w, n.drawn.h};
        if (passage) image = through(d, image.Get(), size);
        if (EffectNode *e = shown(n, false); e && image) image = e->through(d, image.Get(), d.at, size, nullptr);
        if (EffectNode *e = shown(n, true); e && image) image = e->through(d, image.Get(), d.at, size, nullptr);
        d.dc->SetTransform(PLAIN);
        if (image) d.dc->DrawImage(image.Get());
    }
    float reads(Node &n) override { return active(n) ? 0 : -1; }

    Com<ID2D1Image> through(Draw &d, ID2D1Image *now_, Size size) {
        Passage &p = *passage;
        Recording r(d, true);
        auto still = p.still.good() ? laid(d, p.still.bits.Get(), {0, 0}, d.at) : nullptr;
        if (!r || !still) return now_;
        Draw to = d;
        to.dc = r.dc();
        to.picture = true;
        const float t = float(std::min(p.still.share(p.secs), 1.0));
        Frame f;
        f.program = p.program;
        f.at = d.at;
        f.size = size;
        f.time = p.watch.seconds();
        f.progress = p.back ? 1 - t : t;
        f.numbers = &p.numbers;
        // `from` is without it and `to` with it, whichever way it goes.
        f.pictures[p.back ? TO : FROM] = still.Get();
        f.pictures[p.back ? FROM : TO] = now_;
        run(to, f);
        return r.end();
    }
    void end(Node &n) {
        if (ticket) stopFrames(std::exchange(ticket, 0));
        auto p = std::move(passage);
        n.redraw();
        if (p && p->done) p->done();
    }
};
bool Stage::plain = false;

bool passes(Node &n) {
    const Through *t = n.get<Through>();
    if (!t || t->secs <= 0 || t->source.empty() || reduceMotion()) return false;
    const Program *p = programOf(t->source);
    return p && *p;
}
void endPassage(Node &at) { if (Stage *s = at.get<Stage>(); s && s->passage) s->end(at); }
void passThrough(Node &target, Node &at, const std::vector<Node *> &without, bool back, std::function<void()> done) {
    endPassage(at);
    Through *t = target.get<Through>();
    if (!t || !passes(target) || !inSight(&at)) { if (done) done(); return; }
    Stage &s = Stage::of(at);
    // Not drawn again for it: only the picture is without them.
    std::vector<bool> were;
    for (Node *n : without) were.push_back(std::exchange(n->hidden, true));
    const bool was = std::exchange(Stage::plain, true);
    Still still = Still::of(at, 0);
    Stage::plain = was;
    for (size_t i = 0; i < without.size(); i++) without[i]->hidden = were[i];
    s.passage = std::make_unique<Passage>(Passage{programOf(t->source), t->numbers, t->secs, back, std::move(still), {}, std::move(done)});
    at.redraw();
    s.ticket = frames([ref = Ref(&at), host = at.host](double) {
        Node *n = host ? rootOf(host) : ref.get();
        Stage *s = n ? n->get<Stage>() : nullptr;
        if (!s || !s->passage) return false;
        if (s->passage->still.share(s->passage->secs) >= 1 || !inSight(n)) { s->ticket = 0; s->end(*n); return false; }
        n->redraw();
        return true;
    });
}

// ---- Overlays

/// New ones that come through a shader, until they have their place.
static std::vector<Ref> &arriving() { static auto &all = *new std::vector<Ref>; return all; }
static bool passesHere(Node &n) {
    auto *f = dynamic_cast<over::Floating *>(&n);
    return f && !f->panel && !f->away && !scripted() && passes(n);
}
static bool passing(Node &n) {
    if (!passesHere(n)) return n.parent && dynamic_cast<over::Floating *>(n.parent) && passesHere(*n.parent);
    auto *f = static_cast<over::Floating *>(&n);
    Window *w = f->home();
    if (!f->closing || !f->box || !w || !w->root()) return true;
    // It leaves: a picture with it, and then the window without.
    passThrough(n, *w->root(), {}, true);
    if (f->cover) std::exchange(f->cover, nullptr)->leave(0);
    return true;
}
static void arrive(Window &w) {
    for (size_t i = 0; i < arriving().size();) {
        auto *f = dynamic_cast<over::Floating *>(arriving()[i].get());
        if (f && !f->closing && (!f->box || f->home() != &w)) { i++; continue; }
        arriving().erase(arriving().begin() + ptrdiff_t(i));
        if (!f || f->closing || !passesHere(*f) || !w.root()) continue;
        std::vector<Node *> without{f->box};
        // It is there at once, for the shader brings it.
        if (f->cover) { f->cover->come(0); without.push_back(f->cover); }
        passThrough(*f, *w.root(), without, false);
    }
}

VEIN_LOAD {
    onNative("effect", [] { return static_cast<Node *>(new EffectNode); });
    onFacet(603, [](uint32_t, Node *n, Reader r) { if (auto *e = dynamic_cast<EffectNode *>(n)) e->drive(r); });
    onFacet(601, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) { n->drop<Through>(); return; }
        auto &t = n->ensure<Through>();
        t.source = r.str();
        t.numbers = readNumbers(r);
        t.secs = r.f32();
        programOf(t.source, [] {}); // ready by the time it leaves
        if (!n->last.known && dynamic_cast<over::Floating *>(n)) arriving().push_back(Ref(n));
    });
    motion::onPasses(passing);
    hooks().drawing = [](Window &w) {
        for (EffectNode *e : std::vector<EffectNode *>(wholes())) {
            Window *to = hostOf(e->window());
            if (to && to->root()) Stage::of(*to->root());
            e->go(to);
        }
        if (!arriving().empty()) arrive(w);
    };
    hooks().scrolled = [](Node &s) { for (EffectNode *e : followers()) if (e->follows(s)) e->again(); };
    hooks().coming = [](std::string_view operations) {
        if (wholes().empty()) return;
        for (EffectNode *e : std::vector<EffectNode *>(wholes())) {
            if (!e->changes) continue;
            // One operation is the number of its kind, then the slot: 12 gives a component its arguments.
            for (size_t i = 0; i + 8 <= operations.size(); i += 4) {
                uint32_t two[2];
                memcpy(two, operations.data() + i, 8);
                if (two[0] == 12 && two[1] == e->slot) { e->comes(); break; }
            }
        }
    };
}
}
