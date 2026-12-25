// Numbers: `slider`, `stepper`, `gauge`, `progress`, `spinner`, `refresh`, `pages` and K_SPINNER.
#include "control.h"
#include "../overlay/words.h"
#include <algorithm>
#include <cmath>

namespace vein::controls {

/// `slider`. While it is dragged it shows where the user is, else what the app says.
struct Slider final : Control {
    static constexpr float THUMB = 20;
    float value = 0, min = 0, max = 1, step = 0, own = 0;
    VeinColor tint{};
    motion::Number dot{12};
    bool dragging = false, drew = false;
    float grip = 0; // how far from the middle of the thumb it was taken

    void args(Reader r) override {
        value = r.f32(); min = r.f32(); max = r.f32(); step = r.f32(); off = r.flag(); tint = r.color();
        redraw();
    }
    float shown() const { return dragging ? own : value; }
    float share(float v) const { return max > min ? std::clamp((v - min) / (max - min), 0.f, 1.f) : 0; }
    float track() const { return std::max(drawn.w - THUMB, 1.f); }
    float middle() const { const float s = share(shown()); return THUMB / 2 + track() * (rtl() ? 1 - s : s); }
    Rect thumb() const { return {middle() - THUMB / 2, (drawn.h - THUMB) / 2, THUMB, THUMB}; }
    float kept(float v) const {
        if (step > 0) v = min + std::round((v - min) / step) * step;
        return std::clamp(v, min, std::max(min, max));
    }
    float at(float x) const { const float s = std::clamp((x - THUMB / 2) / track(), 0.f, 1.f); return kept(min + (max - min) * (rtl() ? 1 - s : s)); }
    void tell(float v, bool ended) { Bytes b; b.u32(ended); emit(slot, ON_SLIDE, v, b); }
    void go(float v) { v = kept(v); if (v != value) { own = v; tell(v, true); } }
    float little() const { return step > 0 ? step : (max - min) / 100; }
    float much() const { return std::max((max - min) / 10, little()); }

    bool down(const Press &p) override {
        held = 0;
        grip = thumb().contains(p.at) ? p.at.x - middle() : 0;
        own = grip || thumb().contains(p.at) ? value : at(p.at.x);
        dragging = true;
        if (own != value) later([this, v = own] { if (dragging) tell(v, false); });
        return true;
    }
    uint32_t drags(Point) override { return off ? 0 : 1; }
    void moved(const Press &p) override {
        const float to = at(p.at.x - grip);
        if (to == own) return;
        own = to;
        redraw();
        access::changed(this);
        tell(own, false);
    }
    void up(const Press &, bool) override {
        held = -1;
        dragging = false;
        redraw();
        tell(own, true);
    }
    int chosen() override { return -1; }
    bool key(const Key &k) override {
        if (!k.down || off || k.mods || dragging) return false;
        const float side = rtl() ? -1.f : 1.f;
        switch (k.vk) {
            case VK_LEFT: go(value - side * little()); return true;
            case VK_RIGHT: go(value + side * little()); return true;
            case VK_DOWN: go(value - little()); return true;
            case VK_UP: go(value + little()); return true;
            case VK_PRIOR: go(value + much()); return true;
            case VK_NEXT: go(value - much()); return true;
            case VK_HOME: go(min); return true;
            case VK_END: go(max); return true;
        }
        return false;
    }
    bool moves(double ms) override { return dot.moves(ms); }
    float reach() override { return 2; }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const State s = how();
        const float y = drawn.h / 2, x = middle();
        const Argb main = s == OFF ? p.accentOff : fade(0, look(ACCENT, s, p.plain ? 0 : argb(tint)).fill);
        const Rect rail{THUMB / 2 - 2, y - 2, track() + 4, 4};
        // Only up to the thumb, for both can be see-through.
        const float left = std::max(x - rail.x, 0.f);
        auto part = [&](float from, float to, Argb c) {
            if (to <= from) return;
            d.dc->PushAxisAlignedClip({from, 0, to, drawn.h}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            fill(d, rail, 2, c);
            d.dc->PopAxisAlignedClip();
        };
        const Argb rest = s == OFF ? p.railOff : p.rail;
        part(rail.x, rail.x + left, rtl() ? rest : main);
        part(rail.x + left, rail.x + rail.w, rtl() ? main : rest);
        const Rect t = thumb();
        circle(d, {x, y}, THUMB / 2, p.knob);
        stroke(d, t, THUMB / 2, p.plain ? p.edge : p.dark ? 0x18FFFFFF : 0x29000000);
        glide(*this, dot, s == PRESSED ? 10 : s == HOVER ? 14 : 12, 167, !drew);
        drew = true;
        circle(d, {x, y}, float(dot.at(now())) / 2, main);
    }
    void axAbout(uint32_t, access::About &a) override {
        a.role = access::R_SLIDER; a.min = min; a.max = max; a.now = shown(); a.step = little(); a.sets = a.steps = !off; a.disabled = off;
    }
    bool axPress(uint32_t) override { return false; }
    bool axSet(uint32_t, double to) override { if (off) return false; go(float(to)); return true; }
    bool axStep(uint32_t, int by) override { if (off) return false; go(value + float(by) * little()); return true; }
};

/// `stepper`: up and down side by side, as beside a number box.
struct Stepper final : Control {
    enum { UP, DOWN };
    float value = 0, min = 0, max = 0, step = 1;
    bool wraps = false;
    VeinColor tint{};

    void args(Reader r) override {
        value = r.f32(); min = r.f32(); max = r.f32(); step = r.f32(); wraps = r.flag(); off = r.flag(); tint = r.color();
        redraw();
    }
    bool can(int part) const { return !off && (wraps || (part == UP ? value < max : value > min)); }
    Rect half(int part) const { return turned({part ? drawn.w / 2 : 0, 0, drawn.w / 2, drawn.h}); }
    int partAt(Point p) override { return !all().contains(p) ? -1 : half(UP).contains(p) ? UP : DOWN; }
    bool repeats(int) override { return true; }
    void act(int part, uint32_t) override {
        if (!can(part)) return;
        const float by = step > 0 ? step : 1;
        float to = value + (part == UP ? by : -by);
        // A step that ends a hair beside the end is at the end.
        const float hair = by * 1e-3f;
        if (to > max + hair) to = wraps ? min : max;
        if (to < min - hair) to = wraps ? max : min;
        emit(slot, ON_VALUE, std::clamp(to, min, max));
    }
    int chosen() override { return -1; }
    bool key(const Key &k) override {
        if (!k.down || off || k.mods) return false;
        if (k.vk == VK_UP) act(UP, 0); else if (k.vk == VK_DOWN) act(DOWN, 0);
        else if (k.vk == VK_HOME || k.vk == VK_END) { const float to = k.vk == VK_HOME ? min : max; if (to != value) emit(slot, ON_VALUE, to); }
        else return false;
        return true;
    }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const Look rest = look(STANDARD, off ? OFF : REST);
        for (int i = 0; i < 2; i++) {
            const State s = can(i) ? how(i) : OFF;
            const Look l = look(STANDARD, s);
            const Rect h = half(i);
            d.dc->PushAxisAlignedClip(h.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
            fill(d, all(), 4, fade(i, l.fill));
            d.dc->PopAxisAlignedClip();
            const Argb own = p.plain || s == OFF ? 0 : argb(tint);
            glyph(d, i == UP ? glyphs::UP : glyphs::DOWN, h, 12, own ? own : s == REST && !p.plain ? p.second : l.ink);
        }
        plate(d, all(), 4, rest, 0); // over the halves, which cover it in a contrast theme
        fill(d, {drawn.w / 2 - 0.5f, 1, 1, drawn.h - 2}, 0, rest.edge);
    }
    void axAbout(uint32_t part, access::About &a) override {
        if (part) {
            a.role = access::R_BUTTON;
            a.name = words::own(part == 1 ? words::Increase : words::Decrease);
            a.disabled = !can(int(part) - 1);
            a.presses = true;
            return;
        }
        a.role = access::R_SPIN; a.min = min; a.max = max; a.now = value; a.step = step; a.sets = a.steps = !off; a.disabled = off;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override { return part ? std::vector<access::Piece>() : std::vector<access::Piece>{{1}, {2}}; }
    Rect axPlace(uint32_t part) override { return half(int(part) - 1); }
    bool axPress(uint32_t part) override { if (!part || !can(int(part) - 1)) return false; act(int(part) - 1, 0); return true; }
    bool axSet(uint32_t, double to) override { if (off) return false; emit(slot, ON_VALUE, std::clamp(float(to), min, max)); return true; }
    bool axStep(uint32_t, int by) override { return axPress(by > 0 ? 1 : 2); }
};

/// `gauge`: a level, in one of four looks.
struct Gauge final : Control {
    enum { CONTINUOUS, DISCRETE, RELEVANCE, RATING };
    static constexpr float STAR = 16, BETWEEN = 4;
    float value = 0, min = 0, max = 1, warning = 0, critical = 0, own = 0;
    uint32_t meter = CONTINUOUS;
    bool editable = false, dragging = false, peeks = false;
    VeinColor tint{};
    motion::Number level;
    bool known = false;

    void args(Reader r) override {
        value = r.f32(); meter = r.u32(); min = r.f32(); max = r.f32(); warning = r.f32(); critical = r.f32();
        editable = r.flag(); tint = r.color();
        glide(*this, level, share(value), 167, !known);
        known = true;
        redraw();
    }
    static Size natural(Reader r, float room) {
        r.f32();
        const uint32_t meter = r.u32();
        const float min = r.f32(), max = r.f32();
        if (meter == RATING) { const float n = float(counted(min, max)); return {n * (STAR + BETWEEN) - BETWEEN, 20}; }
        return {std::min(room, 160.f), 16};
    }
    static int counted(float min, float max) { return std::clamp(int(std::lround(max - min)), 1, 50); }
    float share(float v) const { return max > min ? std::clamp((v - min) / (max - min), 0.f, 1.f) : 0; }
    bool takesKeys() override { return editable; }
    bool hits(Point p) override { return editable && Control::hits(p); }
    int chosen() override { return -1; }
    bool moves(double ms) override { return level.moves(ms); }
    /// The value for a place in it. A rating takes the star it is on, a level of steps the step.
    float at(float x) const {
        if (rtl()) x = drawn.w - x;
        const int n = counted(min, max);
        if (meter == RATING) return std::clamp(min + std::ceil(x / (STAR + BETWEEN)), min, max);
        const float s = std::clamp(x / std::max(drawn.w, 1.f), 0.f, 1.f);
        return min + (meter == DISCRETE ? std::ceil(s * float(n)) / float(n) : s) * (max - min);
    }
    bool press(const Press &p) override {
        const bool was = peeks;
        peeks = editable && meter == RATING && (p.phase == P_HOVER || (p.phase == P_MOVE && dragging));
        if (p.phase & (P_HOVER | P_MOVE) && peeks) { const float to = at(p.at.x); if (to != own || !was) { own = to; redraw(); } }
        if (was != peeks) redraw();
        return Control::press(p);
    }
    bool down(const Press &p) override { held = 0; own = at(p.at.x); return dragging = true; }
    uint32_t drags(Point) override { return editable ? 1 : 0; }
    void moved(const Press &p) override { const float to = at(p.at.x); if (to != own) { own = to; redraw(); } }
    void up(const Press &, bool cancelled) override {
        held = -1;
        dragging = false;
        redraw();
        if (!cancelled && own != value) emit(slot, ON_VALUE, own);
    }
    float little() const { return meter == RATING || meter == DISCRETE ? (max - min) / float(counted(min, max)) : (max - min) / 20; }
    void go(float to) { to = std::clamp(to, min, max); if (to != value) emit(slot, ON_VALUE, to); }
    bool key(const Key &k) override {
        if (!k.down || !editable || k.mods) return false;
        const float side = rtl() ? -1.f : 1.f;
        switch (k.vk) {
            case VK_LEFT: go(value - side * little()); return true;
            case VK_RIGHT: go(value + side * little()); return true;
            case VK_DOWN: go(value - little()); return true;
            case VK_UP: go(value + little()); return true;
            case VK_HOME: go(min); return true;
            case VK_END: go(max); return true;
        }
        return false;
    }
    Argb main() const {
        const Palette &p = palette();
        if (warning != critical) {
            const bool low = warning > critical;
            if (low ? value <= critical : value >= critical) return p.bad;
            if (low ? value <= warning : value >= warning) return p.caution;
        }
        return accentOr(tint);
    }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const Argb on = main();
        const float s = dragging || peeks ? share(own) : float(level.at(now()));
        const int n = counted(min, max);
        if (meter == RATING) {
            for (int i = 0; i < n; i++) {
                const Rect b = turned({float(i) * (STAR + BETWEEN), 0, STAR, drawn.h});
                const float part = std::clamp(s * float(n) - float(i), 0.f, 1.f);
                if (part < 1) glyph(d, glyphs::STAR_EMPTY, b, STAR, p.second);
                if (part <= 0) continue;
                const float w = b.w * part;
                d.dc->PushAxisAlignedClip(Rect{rtl() ? b.x + b.w - w : b.x, 0, w, drawn.h}.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                glyph(d, glyphs::STAR, b, STAR, peeks && !dragging ? faint(on, 0.8f) : on);
                d.dc->PopAxisAlignedClip();
            }
            return;
        }
        const Argb rest = p.plain ? p.rail : p.dark ? 0x28FFFFFF : 0x24000000;
        if (meter == RELEVANCE) {
            const int all = std::max(int(drawn.w / 4), 1), full = int(std::lround(s * float(all)));
            for (int i = 0; i < all; i++) fill(d, turned({float(i) * 4, 1, 2, drawn.h - 2}), 1, i < full ? on : rest);
            return;
        }
        const float h = std::min(drawn.h, 8.f), y = (drawn.h - h) / 2;
        if (meter == DISCRETE && float(n) * 4 <= drawn.w) {
            const float w = (drawn.w - 2 * float(n - 1)) / float(n);
            for (int i = 0; i < n; i++) fill(d, turned({float(i) * (w + 2), y, w, h}), 2, float(i) + 0.5f < s * float(n) ? on : rest);
            return;
        }
        fill(d, {0, y, drawn.w, h}, h / 2, rest);
        if (s > 0) fill(d, turned({0, y, std::max(drawn.w * s, h), h}), h / 2, on);
    }
    void axAbout(uint32_t, access::About &a) override {
        a.role = editable ? access::R_SLIDER : access::R_PROGRESS;
        a.min = min; a.max = max; a.now = value; a.step = little(); a.sets = a.steps = editable;
        if (meter == RATING) { char s[48]; snprintf(s, sizeof s, "%g / %g", value, max); a.value = s; }
    }
    bool axPress(uint32_t) override { return false; }
    bool axSet(uint32_t, double to) override { if (!editable) return false; go(float(to)); return true; }
    bool axStep(uint32_t, int by) override { if (!editable) return false; go(value + float(by) * little()); return true; }
};

/// `progress`, `spinner`, `refresh` and K_SPINNER.
struct Progress final : Control {
    enum Shape { BAR, RING, REFRESH };
    const Shape shape;
    float value = -1, total = 1;
    VeinColor tint{};
    motion::Number level;
    bool known = false;
    const double began = now();

    explicit Progress(Shape s) : shape(s) {}
    void args(Reader r) override {
        if (shape == REFRESH) { value = r.flag() ? -1.f : 0.f; tint = r.color(); redraw(); return; }
        value = r.f32(); total = r.f32(); r.u32(); tint = r.color();
        if (total <= 0) total = 1;
        if (value >= 0) glide(*this, level, std::clamp(value / total, 0.f, 1.f), 250, !known);
        known = value >= 0;
        redraw();
    }
    bool busy() const { return value < 0; }
    bool takesKeys() override { return false; }
    bool hits(Point) override { return false; }
    bool moves(double ms) override { return busy() || level.moves(ms); }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const Argb on = accentOr(tint);
        const double t = now();
        if (shape != BAR) {
            const float s = std::min(drawn.w, drawn.h);
            const Rect b{(drawn.w - s) / 2, (drawn.h - s) / 2, s, s};
            if (busy()) spin(d, b, on, t - began);
            else if (value > 0) {
                const float w = std::max(s * 0.094f, 1.5f);
                arc(d, b, 0, 360, p.plain ? p.off : p.edge, w);
                arc(d, b, 0, 360 * float(level.at(t)), on, w);
            }
            return;
        }
        const float y = std::round(drawn.h / 2);
        const Rect bar{0, y - 1.5f, drawn.w, 3};
        if (!busy()) {
            fill(d, {0, y - 0.5f, drawn.w, 1}, 0.5f, p.rail);
            fill(d, turned({0, bar.y, drawn.w * float(level.at(t)), 3}), 1.5f, on);
            return;
        }
        // Two pieces go through, one after the other, the second one longer and faster.
        const double at = std::fmod(t - began, 2000) / 2000;
        static const motion::Way ease = motion::curve(0.4, 0, 0.6, 1, 1);
        d.dc->PushAxisAlignedClip(bar.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        auto piece = [&](double from, double to, float wide) {
            if (at < from || at > to) return;
            const float s = float(motion::share(ease, (at - from) / (to - from)));
            fill(d, turned({(-wide + s * (1 + wide)) * drawn.w, bar.y, wide * drawn.w, 3}), 1.5f, on);
        };
        piece(0, 0.75, 0.4f);
        piece(0.375, 1, 0.6f);
        d.dc->PopAxisAlignedClip();
    }
    void axAbout(uint32_t, access::About &a) override {
        a.role = access::R_PROGRESS;
        a.busy = busy();
        if (!busy() && shape == BAR) { a.max = total; a.now = value; }
    }
    bool axPress(uint32_t) override { return false; }
};

/// `pages`: a dot for each page.
struct Pages final : Control {
    static constexpr float DOT = 14, HIGH = 20;
    int count = 0, at = 0;
    VeinColor tint{};
    motion::Number place;
    bool known = false;

    void args(Reader r) override {
        count = int(std::min(r.u32(), 100000u)); at = int(r.u32()); off = r.flag(); tint = r.color();
        glide(*this, place, first(), 167, !known);
        known = true;
        redraw();
    }
    int fit() const { return std::max(int((drawn.w + 0.5f) / DOT), 1); }
    /// The first dot there is room for, with the page in the middle.
    float first() const { return count <= fit() ? 0 : float(std::clamp(at - fit() / 2, 0, count - fit())); }
    void setFrame(Rect r, bool animate) override { Control::setFrame(r, animate); place.set(first()); }
    float left() const { return std::max((drawn.w - float(std::min(count, fit())) * DOT) / 2, 0.f); }
    Rect dotAt(int i) const { return turned({left() + (float(i) - float(place.at(now()))) * DOT, 0, DOT, drawn.h}); }
    int partAt(Point p) override {
        if (!all().contains(p)) return -1;
        const float x = (rtl() ? drawn.w - p.x : p.x) - left();
        const int i = int(std::floor(x / DOT + float(place.at(now()))));
        return x < 0 || i < 0 || i >= count ? -1 : i;
    }
    int chosen() override { return -1; }
    void go(int to) { if (to != at && to >= 0 && to < count) emit(slot, ON_CHOOSE, float(to)); }
    void act(int part, uint32_t) override { go(part); }
    bool key(const Key &k) override {
        if (!k.down || off || k.mods) return false;
        const int side = rtl() ? -1 : 1;
        switch (k.vk) {
            case VK_LEFT: go(at - side); return true;
            case VK_RIGHT: go(at + side); return true;
            case VK_UP: case VK_PRIOR: go(at - 1); return true;
            case VK_DOWN: case VK_NEXT: go(at + 1); return true;
            case VK_HOME: go(0); return true;
            case VK_END: go(count - 1); return true;
        }
        return false;
    }
    bool moves(double ms) override { return place.moves(ms); }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const Argb own = p.plain ? 0 : argb(tint);
        const int from = std::max(int(place.at(now())) - 1, 0), to = std::min(from + fit() + 3, count);
        d.dc->PushAxisAlignedClip(all().d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int i = from; i < to; i++) {
            const Rect b = dotAt(i);
            const State s = how(i);
            const float r = (i == at ? 3.f : 2.f) + (s == HOVER ? 0.5f : s == PRESSED ? -0.5f : 0);
            circle(d, {b.x + DOT / 2, drawn.h / 2}, r, off ? p.railOff : i == at && own ? own : i == at || s == HOVER ? p.plain ? p.accent : p.second : p.rail);
        }
        d.dc->PopAxisAlignedClip();
    }
    void axAbout(uint32_t part, access::About &a) override {
        a.disabled = off;
        if (!part) { a.role = access::R_TAB_LIST; a.cols = count; return; }
        a.role = access::R_TAB;
        a.name = std::string(words::own(words::Page)) + " " + std::to_string(part);
        a.selected = int(part) - 1 == at;
        a.col = part - 1;
        a.presses = true;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        if (!part) for (int i = 0; i < std::min(count, 1000); i++) out.push_back({uint32_t(i + 1)});
        return out;
    }
    Rect axPlace(uint32_t part) override { return dotAt(int(part) - 1); }
    uint32_t axFocus() override { return uint32_t(at + 1); }
    bool axPress(uint32_t part) override { if (off || !part) return false; go(int(part) - 1); return true; }
};

VEIN_LOAD {
    onNative("slider", [] { return new Slider; }, [](Reader, float w) { return Size{std::min(w, 180.f), 32}; });
    onNative("stepper", [] { return new Stepper; }, [](Reader, float) { return Size{64, 32}; });
    onNative("gauge", [] { return new Gauge; }, Gauge::natural);
    onNative("progress", [] { return new Progress(Progress::BAR); }, [](Reader r, float w) { r.f32(); r.f32(); return Size{std::min(w, 200.f), r.u32() < 2 ? 12.f : 20.f}; });
    onNative("spinner", [] { return new Progress(Progress::RING); }, [](Reader r, float) {
        static const float ALL[] = {10, 16, 32, 32, 48};
        r.f32(); r.f32();
        const float s = ALL[std::min(r.u32(), 4u)];
        return Size{s, s};
    });
    onNative("refresh", [] { return new Progress(Progress::REFRESH); }, [](Reader r, float) { const float s = r.flag() ? 16 : 0; return Size{s, s}; });
    onNative("pages", [] { return new Pages; }, [](Reader r, float w) { return Size{std::min(float(r.u32()) * Pages::DOT, std::max(w, Pages::DOT)), Pages::HIGH}; });
    onKind(K_SPINNER, [](uint32_t, uint32_t) -> Node * { return new Progress(Progress::RING); });
}
}
