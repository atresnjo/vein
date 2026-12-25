// Symbols on the screen: the kind `K_ICON`, what facet 190 adds (weight, layers in colors, a value, effects), and drawing one
// for the other parts.
#include "symbol.h"
#include <d2d1_1helper.h>

namespace vein::pics {

Matrix symbolPlace(const Matrix &at, float scale, Rect box, float side, bool mirrored) {
    // Whole pixels keep the lines of one symbol as sharp in every place.
    side = std::max(std::round(side * scale), 1.f) / scale;
    float x = box.x + (box.w - side) / 2, y = box.y + (box.h - side) / 2;
    if (at._11 == 1 && at._22 == 1 && at._12 == 0 && at._21 == 0) {
        x = std::round((at._31 + x) * scale) / scale - at._31;
        y = std::round((at._32 + y) * scale) / scale - at._32;
    }
    const float k = side / GRID;
    const D2D1::Matrix3x2F own(mirrored ? -k : k, 0, 0, k, mirrored ? x + side : x, y);
    return own * *D2D1::Matrix3x2F::ReinterpretBaseType(&at);
}
void drawLayers(ID2D1DeviceContext *dc, const std::vector<Layer> &layers, const D2D1_COLOR_F inks[3]) {
    for (auto &l : layers) if (l.shape && inks[l.rank].a > 0) dc->FillGeometry(l.shape.Get(), brush(inks[l.rank]));
}

/// What stands where there is no symbol of that name.
static const Symbol *unknown() { return symbolOf("square.dashed", 400); }

Size symbolSize(std::string_view, float size, uint32_t) { return {size * SQUARE, size * SQUARE}; }
void drawSymbol(Draw &d, std::string_view name, Rect box, float size, uint32_t weight, D2D1_COLOR_F ink, bool mirrored) {
    if (name.empty() || size <= 0) return;
    const Symbol *s = symbolOf(name, weight);
    if (!s && !(s = unknown())) return;
    Matrix was;
    d.dc->GetTransform(&was);
    d.dc->SetTransform(symbolPlace(was, d.scale, box, size * SQUARE, mirrored && readsAlong(name)));
    const D2D1_COLOR_F inks[3] = {ink, ink, ink};
    drawLayers(d.dc, s->flat, inks);
    d.dc->SetTransform(was);
}

// ---- The symbol's own colors

/// What it is about, and what that lies on; a clear second one is the first.
struct Dyes { const char *name; uint32_t light, dark, under; };
static const Dyes *dyesOf(std::string_view name) {
    static const uint32_t RED = 0xFFFF3B30, ORANGE = 0xFFFF9500, YELLOW = 0xFFFFCC00, GREEN = 0xFF34C759, BLUE = 0xFF007AFF, SKY = 0xFF32ADE6, WHITE = 0xFFFFFFFF, GRAY = 0xFF8E8E93, INDIGO = 0xFF5856D6;
    static const Dyes ALL[] = {
        {"checkmark.circle.fill", WHITE, WHITE, GREEN}, {"checkmark.square.fill", WHITE, WHITE, GREEN}, {"checkmark.seal.fill", WHITE, WHITE, BLUE}, {"plus.circle.fill", WHITE, WHITE, GREEN},
        {"minus.circle.fill", WHITE, WHITE, RED}, {"xmark.circle.fill", WHITE, WHITE, RED}, {"xmark.octagon.fill", WHITE, WHITE, RED}, {"exclamationmark.octagon.fill", WHITE, WHITE, RED},
        {"exclamationmark.circle.fill", WHITE, WHITE, RED}, {"questionmark.circle.fill", WHITE, WHITE, BLUE}, {"info.circle.fill", WHITE, WHITE, BLUE}, {"phone.circle.fill", WHITE, WHITE, GREEN},
        {"exclamationmark.triangle.fill", YELLOW, YELLOW, 0}, {"exclamationmark.triangle", ORANGE, YELLOW, 0}, {"star.fill", YELLOW, YELLOW, 0}, {"star.leadinghalf.filled", YELLOW, YELLOW, 0},
        {"heart.fill", RED, RED, 0}, {"heart.slash.fill", RED, RED, 0}, {"bolt.fill", YELLOW, YELLOW, 0}, {"sun.max.fill", YELLOW, YELLOW, 0}, {"sun.min.fill", YELLOW, YELLOW, 0}, {"sunrise.fill", ORANGE, ORANGE, 0},
        {"sunset.fill", ORANGE, ORANGE, 0}, {"moon.fill", INDIGO, 0xFFE5E5EA, 0}, {"moon.stars.fill", INDIGO, 0xFFE5E5EA, 0}, {"flame.fill", ORANGE, ORANGE, 0}, {"drop.fill", SKY, SKY, 0}, {"leaf.fill", GREEN, GREEN, 0},
        {"tree.fill", GREEN, GREEN, 0}, {"flag.fill", ORANGE, ORANGE, 0}, {"folder.fill", BLUE, BLUE, 0}, {"envelope.fill", BLUE, BLUE, 0}, {"phone.fill", GREEN, GREEN, 0}, {"message.fill", GREEN, GREEN, 0},
        {"trash.fill", RED, RED, 0}, {"trash", RED, RED, 0}, {"record.circle", RED, RED, 0}, {"record.circle.fill", RED, RED, 0}, {"cloud.fill", GRAY, 0xFFE5E5EA, 0}, {"cloud.rain.fill", SKY, SKY, 0},
        {"cloud.heavyrain.fill", SKY, SKY, 0}, {"cloud.snow.fill", SKY, SKY, 0}, {"cloud.bolt.fill", GRAY, YELLOW, 0}, {"cloud.sun.fill", ORANGE, YELLOW, 0}, {"cloud.sun.rain.fill", SKY, SKY, 0}, {"thermometer", RED, RED, 0},
        {"thermometer.sun", RED, RED, 0}, {"snowflake", SKY, SKY, 0}, {"gift.fill", RED, RED, 0}, {"battery.100percent.bolt", GREEN, GREEN, 0}, {"battery.25percent", RED, RED, 0},
    };
    for (auto &one : ALL) if (name == one.name) return &one;
    return nullptr;
}

// ---- The node

enum : uint32_t { MONO, HIERARCHICAL, PALETTE, MULTICOLOR };
struct Style : Extra {
    float size = 0, value = -1;
    uint32_t weight = 400, scale = 1, render = MONO, bounce = 0;
    VeinColor fg{}, colors[3] = {};
    bool pulse = false, replace = false;
};
static bool set(VeinColor c) { return c.light || c.dark; }

namespace {
class SymbolNode final : public Node {
public:
    void setText(const VeinText &t) override {
        name.assign(t.text ? t.text : "", t.text ? t.textLen : 0);
        size = t.size > 0 ? t.size : 13;
        weight = t.weight;
        fg = t.fg;
        settle();
    }
    /// Its name, look and effects take hold together, once all of a batch is in.
    void settle() {
        redraw();
        if (std::exchange(settling, true)) return;
        afterCommit([me = Ref(this)] { if (auto *n = static_cast<SymbolNode *>(me.get())) { n->settling = false; n->settled(); } });
    }
    void gone() override { stopFrames(ticking); ticking = 0; cancel(looks); looks = 0; }
    float reach() override {
        const float side = squareOf() * (bounced > 0 ? 1.3f : 1.f);
        return std::max(2.f, 2 + (side - std::min(drawn.w, drawn.h)) / 2);
    }
    void draw(Draw &d) override {
        const double at = now();
        float k = 1, shows = 1;
        if (bounced > 0) {
            const float t = float((at - bounced) / 1000);
            k = 1 + 0.28f * std::exp(-5.5f * t) * std::sin(2 * 3.14159265f * 1.7f * t);
        }
        if (pulsed > 0 && !reduceMotion()) shows = 0.675f + 0.325f * float(std::cos((at - pulsed) / 2000 * 2 * 3.14159265));
        if (replaced > 0) {
            // The old one shrinks away before the new one grows.
            const float t = float((at - replaced) / REPLACING);
            if (t < 0.4f) { const float u = t / 0.4f; return one(d, before, 1 - 0.5f * u * u, shows * (1 - u)); }
            const float u = std::min((t - 0.4f) / 0.6f, 1.f), v = 1 - (1 - u) * (1 - u) * (1 - u);
            k *= 0.5f + 0.5f * v;
            shows *= std::min(u * 2, 1.f);
        }
        one(d, shown, k, shows);
    }

private:
    static constexpr double REPLACING = 350, BOUNCING = 750;
    std::string name, shown, before;
    float size = 13;
    uint32_t weight = 400, bounces = 0;
    VeinColor fg{};
    bool settling = false, first = true;
    double bounced = 0, replaced = 0, pulsed = 0;
    Ticket ticking = 0;
    Timer looks = 0;

    float squareOf() const {
        const auto *s = get<Style>();
        return (s && s->size > 0 ? s->size : size) * SQUARE * (!s || s->scale == 1 ? 1.f : s->scale ? 1.28f : 0.8f);
    }
    void settled() {
        const auto *s = get<Style>();
        const bool is = reduceMotion();
        if (name != shown) {
            if (!first && s && s->replace && !is && !shown.empty()) { before = shown; replaced = now(); }
            shown = name;
        }
        if (s && s->bounce != bounces) { bounces = s->bounce; if (!first && known && !is) bounced = now(); }
        known = s != nullptr;
        const bool pulses = s && s->pulse && !is;
        if (pulses != pulsed > 0) pulsed = pulses ? now() : 0;
        first = false;
        redraw();
        move();
    }
    bool known = false;
    void move() {
        cancel(looks); looks = 0;
        if (ticking || !(bounced > 0 || replaced > 0 || pulsed > 0)) return;
        ticking = frames([this](double) {
            const double at = now();
            if (at - bounced > BOUNCING) bounced = 0;
            if (at - replaced > REPLACING) replaced = 0;
            redraw();
            if (bounced > 0 || replaced > 0) return true;
            if (pulsed > 0) {
                Window *w = window();
                const Rect r = seenOf(*this);
                if (!reduceMotion() && w && w->open() && r.w > 0 && r.h > 0) return true;
                // Nobody sees it pulse: it looks again in a while.
                looks = after(400, [this] { looks = 0; move(); });
            }
            ticking = 0;
            return false;
        });
    }

    void one(Draw &d, const std::string &of, float k, float shows) {
        if (of.empty() || shows <= 0) return;
        const auto *s = get<Style>();
        const uint32_t heavy = s && s->weight ? s->weight : weight ? weight : 400;
        // Its look now (hovered, pressed, chosen) counts before its own color.
        VeinColor own = s && set(s->fg) ? s->fg : fg, looked;
        if (tint(this, looked)) own = looked;
        if (!set(own)) own = {1, 1};
        D2D1_COLOR_F inks[3];
        for (auto &i : inks) i = color(own);
        const uint32_t render = s ? s->render : uint32_t(MONO);
        if (render == HIERARCHICAL) {
            if (set(s->colors[0])) for (auto &i : inks) i = color(s->colors[0]);
            inks[1].a *= 0.35f; inks[2].a *= 0.2f;
        } else if (render == PALETTE) for (int i = 0; i < 3; i++) { if (set(s->colors[i])) inks[i] = color(s->colors[i]); else if (i) inks[i] = inks[i - 1]; }
        else if (render == MULTICOLOR) if (const Dyes *dye = dyesOf(of)) {
            inks[0] = color(VeinColor{dye->light, dye->dark});
            inks[1] = inks[2] = dye->under ? color(VeinColor{dye->under, dye->under}) : inks[0];
        }
        for (auto &i : inks) i.a *= shows;

        Matrix was;
        d.dc->GetTransform(&was);
        const Matrix at = symbolPlace(was, d.scale, {0, 0, drawn.w, drawn.h}, squareOf(), rightToLeft(this) && readsAlong(of));
        d.dc->SetTransform(k == 1 ? at : D2D1::Matrix3x2F::Scale(k, k, {GRID / 2, GRID / 2}) * *D2D1::Matrix3x2F::ReinterpretBaseType(&at));
        const Symbol *all = nullptr, *on = nullptr;
        if (s && s->value >= 0 && levels(of, s->value, heavy, all, on)) {
            // All of it faintly, except where it is on.
            D2D1_COLOR_F faint[3] = {inks[0], inks[1], inks[2]};
            for (auto &i : faint) i.a *= 0.3f;
            if (on != all) drawLayers(d.dc, all->flat, faint);
            if (on) drawLayers(d.dc, on->flat, inks);
        } else {
            all = symbolOf(of, heavy);
            if (!all) all = unknown();
            // In one color, what lies on something filled would not show on it.
            const bool alike = !memcmp(&inks[0], &inks[1], sizeof inks[0]);
            if (all) drawLayers(d.dc, alike ? all->flat : all->layered, inks);
        }
        d.dc->SetTransform(was);
    }
};
}

VEIN_LOAD {
    onKind(K_ICON, [](uint32_t, uint32_t) { return static_cast<Node *>(new SymbolNode); });
    onFacet(190, [](uint32_t, Node *n, Reader r) {
        if (n->kind != K_ICON) return;
        if (!r.has()) n->drop<Style>();
        else {
            auto &s = n->ensure<Style>();
            r.str(); // its name, which the text operation gives as well
            s.size = r.f32(); s.weight = r.u32(); s.fg = r.color(); s.scale = r.u32(); s.render = r.u32();
            for (auto &c : s.colors) c = r.color();
            s.value = r.f32(); s.pulse = r.flag(); s.bounce = r.u32(); s.replace = r.flag();
        }
        static_cast<SymbolNode *>(n)->settle();
    });
}
}
