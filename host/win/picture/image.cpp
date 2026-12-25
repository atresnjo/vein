// The component `image`: it asks for its picture as large as it is shown, keeps the one before until a sharper one is there,
// and shows a color or a hash of the picture while there is none.
#include "inside.h"
#include "../access/access.h"

namespace vein::pics {

namespace { class Image; }
static std::set<Image *> &images() { static auto &all = *new std::set<Image *>; return all; }
static const uint32_t ON_IMAGE = 2900;

/// From now on those that move are asked whether they are seen, until none moves.
static void watch();

namespace {
class Image final : public Node, public access::Speaks {
public:
    Image() { images().insert(this); }
    ~Image() override { images().erase(this); }

    void args(Reader r) override {
        Source to = readSource(r), instead = readSource(r);
        const uint32_t fits = r.u32();
        const Point at{r.f32(), r.f32()};
        float round[4];
        for (float &c : round) c = r.f32();
        const VeinColor ink = r.color();
        const float soft = r.f32();
        fade = r.f32();
        const VeinColor before = r.color();
        const std::string thumb(r.str()), blurry(r.str());
        retries = r.u32();
        const uint32_t tried = r.u32();
        const bool plays = r.flag();
        const uint32_t leaf = r.u32();
        const bool coarse = r.flag();
        tells = r.flag();
        label = r.str();
        const bool heard = r.f32() != 0;

        const bool again = !(to == src) || tried != attempt, other = !(instead == fallback);
        const bool redo = again || other || fits != fit || soft != blur || leaf != page;
        const bool hash = thumb != thumbhash || blurry != blurhash;
        src = std::move(to); fallback = std::move(instead);
        fit = fits; focus = at; blur = soft; page = leaf; attempt = tried; play = plays; pixelated = coarse;
        memcpy(cut, round, sizeof cut);
        inked = ink; placeholder = before; thumbhash = thumb; blurhash = blurry;
        if (again) reset();
        if (hash || again) loadHash();
        roll();
        if (redo) wantSoon();
        redraw();
        if (again || heard) return;
        // The view was described anew and has not heard how it went.
        if (failed) say(2, nullptr, error);
        else if (pic && picOf == src) say(1, pic.get(), {});
    }
    void setFrame(Rect r, bool animate) override {
        const bool same = r.w == frame.w && r.h == frame.h;
        Node::setFrame(r, animate);
        if (!same) wantSoon();
    }
    void gone() override {
        loading.stop();
        retry.stop();
        cancel(next); next = 0;
        stopFrames(fading); fading = 0;
        images().erase(this);
    }
    /// The site has other headers: what it had of this picture was loaded, or refused, with those before.
    void siteChanged(const std::string &site) {
        if (!(src.kind == 1 && siteOf(src.text) == site) && !(fallback.kind == 1 && siteOf(fallback.text) == site)) return;
        reset();
        loadHash();
        wantSoon();
        redraw();
    }
    bool moves() const { return pic && pic->frames.size() > 1; }

    // ---- Drawing

    void draw(Draw &d) override {
        if (!d.picture && !d.paper && d.scale != scale) { scale = d.scale; post([me = Ref(this)] { if (auto *n = static_cast<Image *>(me.get())) n->want(); }); }
        const Size box{drawn.w, drawn.h};
        if (box.w <= 0 || box.h <= 0) return;
        Com<ID2D1Geometry> round;
        if (cut[0] > 0 || cut[1] > 0 || cut[2] > 0 || cut[3] > 0) round = roundness(box);
        if (!pic) {
            const D2D1_COLOR_F c = color(placeholder);
            if (c.a > 0) { if (round) d.dc->FillGeometry(round.Get(), brush(c)); else d.dc->FillRectangle({0, 0, box.w, box.h}, brush(c)); }
            if (hash) paintOne(d, *hash, 0, pics::placed(hash->pixels, box, FILL), box, round.Get(), 1, false, {});
            return;
        }
        const float shows = faded();
        if (shows > 0) paintOne(d, *pic, moves() ? pic->frameAt(clock()) : 0, pics::placed(pic->points(), box, fit, focus), box, round.Get(), shows, pixelated, color(inked));
    }
    void axAbout(uint32_t, access::About &a) override {
        if (label.empty()) return;
        a.role = access::R_IMAGE;
        a.name = label;
    }
    std::string label;

    /// Starts and stops the frames: only what is seen moves.
    void roll() {
        const bool on = moves() && play && !reduceMotion() && seen();
        if (on != (since > 0)) {
            if (on) since = now();
            else { played = clock(); since = 0; }
        }
        cancel(next); next = 0;
        if (!on) return;
        const double at = clock();
        const double round = pic->duration > 0 ? pic->duration : 1;
        if (pic->loops && at >= round * pic->loops) return;
        const size_t i = pic->frameAt(at);
        const double until = (i + 1 < pic->starts.size() ? pic->starts[i + 1] : round) - std::fmod(at, round);
        next = after(uint32_t(std::clamp(until * 1000, 1., 60000.)) + 1, [this] { next = 0; redraw(); roll(); });
    }

    void check() { if ((play && !reduceMotion() && seen()) != (since > 0)) roll(); }

private:
    Source src, fallback, picOf, askedOf;
    uint32_t fit = FIT, retries = 0, attempt = 0, page = 0;
    Point focus{0.5f, 0.5f};
    float cut[4] = {}, blur = 0, fade = 0, scale = 0;
    VeinColor inked{}, placeholder{};
    std::string thumbhash, blurhash, error;
    bool play = true, pixelated = false, tells = false, failed = false, queued = false;
    uint32_t tries = 0;
    PicRef pic, hash;
    Want picFor, asked;
    Load loading;
    sys::Later retry;
    double played = 0, since = 0, began = 0; // of the frames, in seconds and on the clock; of the fade
    Timer next = 0;
    Ticket fading = 0;

    bool seen() const {
        Window *w = window();
        if (!w || !w->open()) return false;
        for (const Node *n = this; n; n = n->parent) if (n->hidden) return false;
        const Rect r = seenOf(*this);
        return r.w > 0 && r.h > 0;
    }
    double clock() const { return played + (since > 0 ? (now() - since) / 1000 : 0); }
    float faded() const { return fading ? std::clamp(float((now() - began) / (fade * 1000)), 0.f, 1.f) : 1; }

    /// The shape of its own corners: continuous when all are alike.
    Com<ID2D1Geometry> roundness(Size box) {
        float mine[4];
        bool curved = cut[0] == cut[1] && cut[1] == cut[2] && cut[2] == cut[3];
        for (int i = 0; i < 4; i++) mine[i] = std::min(cut[i], std::min(box.w, box.h) / 2);
        // `outline` keeps the last shapes it made, for the corners the node has while it is asked.
        std::swap_ranges(mine, mine + 4, corners);
        std::swap(curved, smooth);
        auto g = outline();
        std::swap_ranges(mine, mine + 4, corners);
        std::swap(curved, smooth);
        return g;
    }
    static void paintOne(Draw &d, const Pic &p, size_t frame, Rect to, Size box, ID2D1Geometry *round, float opacity, bool coarse, D2D1_COLOR_F ink) {
        ID2D1Bitmap1 *b = p.bitmap(frame);
        if (!b || to.w <= 0 || to.h <= 0) return;
        const D2D1_SIZE_F own = b->GetSize();
        // What of it is in the box, there and in the bitmap.
        const D2D1_RECT_F in{std::max(to.x, 0.f), std::max(to.y, 0.f), std::min(to.x + to.w, box.w), std::min(to.y + to.h, box.h)};
        if (in.right <= in.left || in.bottom <= in.top) return;
        const float x = own.width / to.w, y = own.height / to.h;
        const D2D1_RECT_F from{(in.left - to.x) * x, (in.top - to.y) * y, (in.right - to.x) * x, (in.bottom - to.y) * y};
        const auto how = coarse ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR
            : x > 1.5f * d.scale || y > 1.5f * d.scale ? D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC : D2D1_INTERPOLATION_MODE_LINEAR;
        const bool covers = in.left <= 0 && in.top <= 0 && in.right >= box.w && in.bottom >= box.h;
        if (round && covers && ink.a <= 0) {
            Com<ID2D1BitmapBrush1> fill;
            const auto props = D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, how);
            const auto place = D2D1::BrushProperties(opacity, D2D1::Matrix3x2F(1 / x, 0, 0, 1 / y, to.x, to.y));
            if (SUCCEEDED(d.dc->CreateBitmapBrush(b, &props, &place, &fill))) { d.dc->FillGeometry(round, fill.Get()); return; }
        }
        if (round) d.dc->PushLayer(D2D1::LayerParameters1(in, round), nullptr);
        if (ink.a > 0) {
            ink.a *= opacity;
            const auto was = d.dc->GetAntialiasMode();
            d.dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            d.dc->FillOpacityMask(b, brush(ink), &in, &from);
            d.dc->SetAntialiasMode(was);
        } else d.dc->DrawBitmap(b, &in, opacity, how, &from, nullptr);
        if (round) d.dc->PopLayer();
    }

    // ---- Loading

    /// Shows nothing of the source before, and begins anew.
    void reset() {
        tries = 0;
        failed = false;
        retry.stop();
        loading.stop();
        askedOf = picOf = {};
        pic = nullptr;
        still();
    }
    void still() {
        cancel(next); next = 0;
        stopFrames(fading); fading = 0;
        played = since = 0;
    }
    void wantSoon() {
        if (std::exchange(queued, true)) return;
        afterCommit([me = Ref(this)] { if (auto *n = static_cast<Image *>(me.get())) { n->queued = false; n->want(); } });
    }
    void want() {
        const Source &from = failed && fallback ? fallback : src;
        if (!from || (failed && !fallback)) return;
        Window *w = window();
        scale = w ? w->scale() : front() ? front()->scale() : 1;
        const Size px = bucket({frame.w, frame.h}, scale);
        if (px.w <= 0 && !tells) return; // its size comes from Blood: wait for it
        const Want to{px, fit, blur * scale, page, true, scale};
        if (loading && from == askedOf && sameWay(asked, to) && covers(asked.px, px)) return;
        if (pic && from == picOf && sameWay(picFor, to) && (pic->whole || covers(picFor.px, px))) return;
        loading.stop();
        if (auto have = cached(from, to)) return show(have, Source(from), to, false);
        asked = to;
        askedOf = from;
        loading = load(from, to, seen(), [me = Ref(this), from = Source(from), to](PicRef p, const std::string &why) {
            if (auto *n = static_cast<Image *>(me.get())) n->got(std::move(p), why, from, to);
        });
    }
    static bool sameWay(const Want &a, const Want &b) { return a.fit == b.fit && a.blur == b.blur && a.page == b.page && a.screen == b.screen; }
    static bool covers(Size have, Size want) { return have.w >= want.w && have.h >= want.h; }

    void got(PicRef p, const std::string &why, const Source &from, const Want &to) {
        loading.stop();
        if (p) return show(std::move(p), from, to, true);
        if (!(from == src)) return;
        if (src.kind == 1 && tries < retries) {
            retry = sys::Later(1000u << std::min(tries, 10u), [me = Ref(this)] { if (auto *n = static_cast<Image *>(me.get()); n && !n->failed) n->want(); });
            tries++;
            return;
        }
        failed = true;
        error = why;
        const Ref me(this);
        say(2, nullptr, why);
        if (fallback && me) want();
    }
    void show(PicRef p, const Source &from, const Want &to, bool loaded) {
        const bool fresh = !(from == picOf);
        // A sharper one of the same goes on where it is.
        if (fresh || !pic || pic->frames.size() != p->frames.size()) still();
        pic = std::move(p);
        picOf = from;
        picFor = to;
        hash = nullptr;
        if (fresh && loaded && fade > 0 && !reduceMotion()) {
            began = now();
            fading = frames([this](double) {
                redraw();
                if (now() - began < fade * 1000) return true;
                fading = 0;
                return false;
            });
        }
        roll();
        if (moves()) watch();
        redraw();
        if (fresh && from == src) say(1, pic.get(), {});
    }
    void say(float what, const Pic *p, const std::string &why) {
        if (!tells) return;
        Bytes b;
        sys::put64(b, src.key);
        b.f32(p ? p->pixels.w : 0); b.f32(p ? p->pixels.h : 0); b.f32(p ? p->scale : 0);
        b.str(why);
        emit(slot, ON_IMAGE, what, b);
    }
    void loadHash() {
        hash = nullptr;
        if (pic || (thumbhash.empty() && blurhash.empty())) return;
        hashed(thumbhash, blurhash, [me = Ref(this), t = thumbhash, b = blurhash](PicRef p) {
            auto *n = static_cast<Image *>(me.get());
            if (!n || n->pic || t != n->thumbhash || b != n->blurhash) return;
            n->hash = std::move(p);
            n->redraw();
        });
    }
};
}

static void watch() {
    static Timer ticks;
    if (ticks) return;
    ticks = every(300, [] {
        bool any = false;
        for (Image *i : images()) if (i->moves()) { any = true; i->check(); }
        if (!any) { cancel(ticks); ticks = 0; }
    });
}

std::string label(const Node &n) {
    auto it = images().find(static_cast<Image *>(const_cast<Node *>(&n)));
    return it == images().end() ? std::string() : (*it)->label;
}

VEIN_LOAD {
    siteChanged = [](const std::string &site) { auto all = images(); for (Image *i : all) if (images().count(i)) i->siteChanged(site); };
    onNative("image", [] { return static_cast<Node *>(new Image); }, [](Reader r, float most) {
        if (!r.has() || r.end - r.at < 8) return Size{};
        r.at = r.end - 8;
        const float w = r.f32(), h = r.f32();
        if (w <= 0 || h <= 0) return Size{};
        return w > most ? Size{most, h * most / w} : Size{w, h};
    });
}
}
