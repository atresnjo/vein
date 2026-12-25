// `color`: a well that opens a picker of its own, and `font`: a button that opens the system's font panel.
#include "button.h"
#include "flyout.h"
#include "../drop/clipboard.h"
#include "../overlay/words.h"
#include "../system/dialogs.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vein::controls {

// ---- Colors by hue, saturation and brightness

struct Hue { float h = 0, s = 0, v = 0; }; // `h` from 0 to 360, the others from 0 to 1
static uint32_t rgbFrom(Hue c) {
    auto part = [&](float n) { const float k = std::fmod(n + c.h / 60, 6.f); return uint32_t(std::lround(255 * (c.v - c.v * c.s * std::clamp(std::min(k, 4 - k), 0.f, 1.f)))); };
    return part(5) << 16 | part(3) << 8 | part(1);
}
static Hue hueOf(uint32_t rgb) {
    const float r = float(rgb >> 16 & 255) / 255, g = float(rgb >> 8 & 255) / 255, b = float(rgb & 255) / 255;
    const float most = std::max({r, g, b}), by = most - std::min({r, g, b});
    Hue c{0, most > 0 ? by / most : 0, most};
    if (by > 0) c.h = 60 * (most == r ? std::fmod((g - b) / by + 6, 6.f) : most == g ? (b - r) / by + 2 : (r - g) / by + 4);
    return c;
}
static std::string hexOf(uint32_t argb, bool opacity) {
    char s[10];
    if (opacity) snprintf(s, sizeof s, "%06X%02X", argb & 0xFFFFFF, argb >> 24); else snprintf(s, sizeof s, "%06X", argb & 0xFFFFFF);
    return s;
}
/// "#abc", "aabbcc" or "aabbccdd" with the opacity last; it stays as it is in `now` where none is given.
static std::optional<uint32_t> hexIn(std::string_view s, uint32_t now, bool opacity) {
    std::string d;
    for (char c : s) if (isxdigit(uint8_t(c))) d += c; else if (c != '#' && c != ' ' && c != '\n') return {};
    if (d.size() == 3 || d.size() == 4) { std::string twice; for (char c : d) twice += {c, c}; d = twice; }
    if (d.size() != 6 && d.size() != 8) return {};
    const uint32_t n = uint32_t(strtoul(d.c_str(), nullptr, 16));
    if (d.size() == 6) return (now & 0xFF000000) | n;
    return (opacity ? n << 24 : now & 0xFF000000) | n >> 8;
}
/// Squares that show through a color which is not all there.
static void squares(Draw &d, Rect r, float radius) {
    fill(d, r, radius, 0xFFFFFFFF);
    const float s = 4;
    for (int y = 0; float(y) * s < r.h; y++) for (int x = y % 2; float(x) * s < r.w; x += 2) {
        // The corners stay round.
        const Rect q{r.x + float(x) * s, r.y + float(y) * s, std::min(s, r.w - float(x) * s), std::min(s, r.h - float(y) * s)};
        const bool edge = radius > 0 && (q.y < r.y + radius / 2 || q.y + q.h > r.y + r.h - radius / 2) && (q.x < r.x + radius / 2 || q.x + q.w > r.x + r.w - radius / 2);
        if (!edge) fill(d, q, 0, 0xFFCCCCCC);
    }
}
static void shade(Draw &d, Rect r, float radius, std::initializer_list<Argb> colors, bool down) {
    D2D1_GRADIENT_STOP at[8];
    UINT32 n = 0;
    for (Argb c : colors) if (n < 8) { at[n] = {float(n) / float(colors.size() - 1), D2D1::ColorF(c & 0xFFFFFF, float(c >> 24) / 255)}; n++; }
    Com<ID2D1GradientStopCollection> stops;
    Com<ID2D1LinearGradientBrush> brush;
    if (FAILED(d.dc->CreateGradientStopCollection(at, n, &stops))) return;
    if (FAILED(d.dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({r.x, r.y}, down ? D2D1::Point2F(r.x, r.y + r.h) : D2D1::Point2F(r.x + r.w, r.y)), stops.Get(), &brush))) return;
    d.dc->FillRoundedRectangle({r.d2d(), radius, radius}, brush.Get());
}

// ---- The picker

class Shades final : public Control {
public:
    enum { BOX, HUE, OPACITY, HEX };
    static constexpr float WIDE = 280, EDGE = 12, HIGH = 180, BAR = 12, ROW = 28, LINE = 32;
    static Size size(bool opacity) { return {WIDE, EDGE + HIGH + 8 + ROW * (opacity ? 2 : 1) + 8 + LINE + EDGE}; }
    /// Another color: the last thing that is done.
    std::function<void(uint32_t)> chose;
    bool takesKeys() override { return false; } // the focus stays with the well

    void set(uint32_t argb, bool alpha) {
        given = argb; opacity = alpha;
        if (dragging) return;
        if (argb != now()) take(argb);
        redraw();
    }
    Rect at(int part) const {
        const float w = WIDE - 2 * EDGE, y = EDGE + HIGH + 8;
        switch (part) {
            case BOX: return {EDGE, EDGE, w, HIGH};
            case HUE: return {EDGE, y + (ROW - BAR) / 2, w, BAR};
            case OPACITY: return {EDGE, y + ROW + (ROW - BAR) / 2, w, BAR};
            default: return turned({EDGE + 40, y + ROW * (opacity ? 2 : 1) + 8, w - 40, LINE});
        }
    }
    bool hasOpacity() const { return opacity; }
    int partAt(Point p) override {
        for (int i : {BOX, HUE, OPACITY, HEX}) {
            if (i == OPACITY && !opacity) continue;
            const Rect r = at(i);
            if ((i == HUE || i == OPACITY ? Rect{r.x - EDGE, r.y - 8, r.w + 2 * EDGE, r.h + 16} : r).contains(p)) return i;
        }
        return -1;
    }
    bool down(const Press &p) override {
        const int part = partAt(p.at);
        if (part < 0) return false;
        keys = false;
        typed.reset();
        in = part;
        if (part != HEX) { held = part; dragging = true; later([this, at = p.at] { if (dragging) follow(at); }); }
        redraw();
        return true;
    }
    uint32_t drags(Point p) override { const int part = partAt(p); return part == BOX ? 3 : part == HUE || part == OPACITY ? 1 : 0; }
    void moved(const Press &p) override { if (dragging) follow(p.at); }
    void up(const Press &, bool) override {
        held = -1;
        dragging = false;
        redraw();
        // The app has had its say by then.
        later([this] { if (!dragging) set(given, opacity); });
    }
    bool key(const Key &k) override {
        if (!k.down) return false;
        if (k.vk == VK_TAB && !(k.mods & ~M_SHIFT)) {
            int to = in + (k.mods & M_SHIFT ? -1 : 1);
            if (to == OPACITY && !opacity) to += to > in ? 1 : -1;
            const Ref me(this);
            settle();
            if (!me || to < BOX || to > HEX) return false;
            in = to; keys = true;
            redraw();
            access::highlighted(this, axFocus());
            return true;
        }
        if (in == HEX) {
            if (k.mods == M_CTRL && k.vk == 'C') { board::copy("#" + hexOf(now(), opacity)); return true; }
            if (k.mods == M_CTRL && k.vk == 'V') {
                const auto s = board::text();
                if (const auto c = s ? hexIn(*s, now(), opacity) : std::nullopt) { typed.reset(); give(*c); }
                return true;
            }
            if (k.mods) return false;
            if (k.vk == VK_BACK || k.vk == VK_DELETE) { if (typed && !typed->empty() && k.vk == VK_BACK) typed->pop_back(); else typed = ""; redraw(); return true; }
            if (k.vk == VK_RETURN) { if (!typed) return false; settle(); return true; }
            return false;
        }
        if (k.mods & ~(M_CTRL | M_SHIFT)) return false;
        const float by = k.mods & M_CTRL ? 10 : 1;
        switch (k.vk) {
            case VK_LEFT: go(-by, 0); return true;
            case VK_RIGHT: go(by, 0); return true;
            case VK_UP: go(0, by); return true;
            case VK_DOWN: go(0, -by); return true;
            case VK_HOME: go(-1000, 0); return true;
            case VK_END: go(1000, 0); return true;
            case VK_RETURN: flyout::close(); return true;
        }
        return false;
    }
    bool message(UINT msg, WPARAM w, LPARAM, LRESULT &) override {
        if (msg != WM_CHAR || in != HEX || w < ' ') return false;
        if (w > 0x7F || !isxdigit(int(w))) return true;
        const size_t full = opacity ? 8 : 6;
        if (!typed || typed->size() >= full) typed = "";
        *typed += char(toupper(int(w)));
        redraw();
        access::changed(this);
        if (typed->size() == full) settle();
        return true;
    }
    int chosen() override { return -1; }
    Rect ringed() override { return {}; }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const uint32_t argb = now(), rgb = argb | 0xFF000000;
        const Rect box = at(BOX);
        fill(d, box, 4, rgbFrom({color.h, 1, 1}) | 0xFF000000);
        shade(d, box, 4, {0xFFFFFFFF, 0x00FFFFFF}, false);
        shade(d, box, 4, {0x00000000, 0xFF000000}, true);
        stroke(d, box, 4, p.edge);
        const Point dot{box.x + color.s * box.w, box.y + (1 - color.v) * box.h};
        knob(d, dot, BOX, rgb);
        const Rect hue = at(HUE);
        shade(d, hue, BAR / 2, {0xFFFF0000, 0xFFFFFF00, 0xFF00FF00, 0xFF00FFFF, 0xFF0000FF, 0xFFFF00FF, 0xFFFF0000}, false);
        knob(d, {hue.x + color.h / 360 * hue.w, hue.y + BAR / 2}, HUE, rgbFrom({color.h, 1, 1}) | 0xFF000000);
        if (opacity) {
            const Rect o = at(OPACITY);
            squares(d, o, BAR / 2);
            shade(d, o, BAR / 2, {rgb & 0xFFFFFF, rgb}, false);
            knob(d, {o.x + alpha * o.w, o.y + BAR / 2}, OPACITY, rgb);
        }
        const Rect hex = at(HEX), patch = turned({EDGE, hex.y, LINE, LINE});
        if (alpha < 1) squares(d, patch, 4);
        fill(d, patch, 4, argb);
        stroke(d, patch, 4, p.edgeStrong);
        const bool here = in == HEX;
        digitsPlate(d, hex, here);
        const std::string said = "#" + (typed ? *typed : hexOf(argb, opacity));
        if (words.text() != said) words.set(said, {.digits = true});
        const Size s = words.size();
        // All of it is chosen until something is typed.
        if (here && !typed) fill(d, {hex.x + 9, hex.y + (hex.h - s.h) / 2, s.w + 2, s.h}, 2, p.accent);
        words.draw(d, {hex.x + 10, hex.y, hex.w - 20, hex.h}, here && !typed ? p.onAccent : p.text);
        if (here && typed) fill(d, {hex.x + 10 + s.w, hex.y + (hex.h - s.h) / 2, 1, s.h}, 0, p.text);
    }

    // Parts: saturation, brightness, hue, opacity, the digits.
    std::vector<access::Piece> axPieces(uint32_t part) override {
        if (part) return {};
        std::vector<access::Piece> all{{1}, {2}, {3}};
        if (opacity) all.push_back({4});
        all.push_back({5});
        return all;
    }
    Rect axPlace(uint32_t part) override { return at(part < 3 ? BOX : int(part) - 2); }
    uint32_t axFocus() override { return in == BOX ? 1 : uint32_t(in + 2); }
    void axAbout(uint32_t part, access::About &a) override {
        static const char *const NAMES[5][11] = {
            {"Saturation", "彩度", "饱和度", "飽和度", "채도", "Sättigung", "Saturation", "Saturación", "Saturação", "Насыщенность", "Saturazione"},
            {"Brightness", "明るさ", "亮度", "亮度", "밝기", "Helligkeit", "Luminosité", "Brillo", "Brilho", "Яркость", "Luminosità"},
            {"Hue", "色相", "色调", "色調", "색조", "Farbton", "Teinte", "Tono", "Matiz", "Оттенок", "Tonalità"},
            {"Opacity", "不透明度", "不透明度", "不透明度", "불투명도", "Deckkraft", "Opacité", "Opacidad", "Opacidade", "Непрозрачность", "Opacità"},
            {"Hex", "16 進数", "十六进制", "十六進位", "16진수", "Hex", "Hex", "Hex", "Hex", "Hex", "Hex"}};
        if (!part || part > 5) { a.role = access::R_GROUP; return; }
        a.name = NAMES[part - 1][std::min(speaks(), 10u)];
        if (part == 5) { a.role = access::R_FIELD; a.value = "#" + (typed ? *typed : hexOf(now(), opacity)); return; }
        a.role = access::R_SLIDER;
        a.max = part == 3 ? 360 : 100; a.step = 1; a.sets = true;
        a.now = std::round(part == 1 ? color.s * 100 : part == 2 ? color.v * 100 : part == 3 ? color.h : alpha * 100);
    }
    bool axSet(uint32_t part, double to) override {
        if (!part || part > 4 || (part == 4 && !opacity)) return false;
        const float v = std::clamp(float(to) / (part == 3 ? 360 : 100), 0.f, 1.f);
        if (part == 1) color.s = v; else if (part == 2) color.v = v; else if (part == 3) color.h = v * 360; else alpha = v;
        tell();
        return true;
    }
    void axGo(uint32_t part) override { if (part) { in = part < 3 ? BOX : int(part) - 2; keys = true; redraw(); } }
    /// What was typed so far, when it is a color.
    void settle() {
        if (!typed) return;
        const auto c = hexIn(*typed, now(), opacity);
        typed.reset();
        redraw();
        if (c) give(*c);
    }
private:
    uint32_t now() const { return uint32_t(std::lround(alpha * 255)) << 24 | rgbFrom(color); }
    void take(uint32_t argb) {
        const Hue c = hueOf(argb);
        // Grey has no hue and black no saturation: they stay where the user had them.
        color = {c.s > 0 && c.v > 0 ? c.h : color.h, c.v > 0 ? c.s : color.s, c.v};
        alpha = float(argb >> 24) / 255;
    }
    void give(uint32_t argb) { take(argb); tell(); }
    void tell() {
        redraw();
        access::changed(this);
        const uint32_t c = now();
        if (c == given) return;
        // Where the app stays with its color, so does this.
        if (!dragging) later([this] { if (!dragging) set(given, opacity); });
        if (chose) chose(c);
    }
    void follow(Point p) {
        const Rect r = at(held);
        const float x = std::clamp((p.x - r.x) / r.w, 0.f, 1.f), y = std::clamp((p.y - r.y) / r.h, 0.f, 1.f);
        if (held == BOX) { color.s = x; color.v = 1 - y; } else if (held == HUE) color.h = x * 360; else if (held == OPACITY) alpha = x;
        tell();
    }
    void go(float x, float y) {
        keys = true;
        if (in == BOX) { color.s = std::clamp(color.s + x / 100, 0.f, 1.f); color.v = std::clamp(color.v + y / 100, 0.f, 1.f); }
        else if (in == HUE) color.h = std::clamp(color.h + x + y, 0.f, 360.f);
        else alpha = std::clamp(alpha + (x + y) / 100, 0.f, 1.f);
        tell();
    }
    void knob(Draw &d, Point p, int part, Argb c) {
        const float r = held == part ? 7 : 8;
        circle(d, p, r + 1, 0x60000000);
        circle(d, p, r, 0xFFFFFFFF);
        circle(d, p, r - 3, c);
        if (keys && in == part) ring(d, {p.x - r, p.y - r, 2 * r, 2 * r}, r);
    }
    static void digitsPlate(Draw &d, Rect r, bool here) {
        const Palette &p = palette();
        fill(d, r, 4, p.field[here ? PRESSED : REST]);
        stroke(d, r, 4, here ? p.accent : p.plain ? p.line : p.edgeStrong, here ? 2 : 1);
    }
    Hue color;
    float alpha = 1;
    uint32_t given = 0;
    bool opacity = false, dragging = false, keys = false;
    int in = BOX;
    std::optional<std::string> typed; // digits on their way
    Label words;
};

// ---- The well

struct Well final : Control {
    enum { STANDARD_, MINIMAL, EXPANDED };
    enum { SWATCH, PANEL };
    static Ref paneled; // the one that has the system's panel
    uint32_t value = 0xFF000000, shape = STANDARD_;
    bool opacity = false;

    static Size natural(Reader r, float) {
        r.color();
        const uint32_t shape = r.u32();
        return {shape == EXPANDED ? 56.f : shape == MINIMAL ? 38.f : 44.f, 24};
    }
    void args(Reader r) override {
        value = argb(r.color());
        shape = std::min(r.u32(), 2u);
        opacity = r.flag();
        off = r.flag();
        if (auto *s = static_cast<Shades *>(flyout::on(*this)); s && off) flyout::close();
        else if (s) {
            if (s->hasOpacity() != opacity) flyout::resize(Shades::size(opacity));
            s->set(value, opacity);
        }
        if (panels()) {
            if (off) { paneled = {}; sys::closeColors(); opened(false); }
            else sys::openColors(value, [me = Ref(this)](auto c) { heard(me, c); });
        }
        redraw();
        access::changed(this);
    }
    bool panels() const { return paneled.id == id && paneled; }
    static void heard(const Ref &me, std::optional<uint32_t> c) {
        auto *w = static_cast<Well *>(me.get());
        if (!c) { if (paneled.id == me.id) paneled = {}; if (w) w->opened(false); return; }
        if (w && !w->off) w->tell(*c);
    }
    void tell(uint32_t c) {
        if (!opacity) c |= 0xFF000000;
        if (c == value) return;
        Bytes b;
        b.u32(c);
        emit(slot, ON_VALUE, 0, b);
    }
    Rect at(int part) const { return shape != EXPANDED ? all() : turned(part == PANEL ? Rect{drawn.w - 24, 0, 24, drawn.h} : Rect{0, 0, drawn.w - 24, drawn.h}); }
    int partAt(Point p) override { return !all().contains(p) ? -1 : shape == EXPANDED && at(PANEL).contains(p) ? PANEL : SWATCH; }
    void act(int part, uint32_t) override {
        if (part == PANEL) {
            if (scripted()) return;
            if (Node *n = paneled.get(); n && n != this) static_cast<Well *>(n)->opened(false);
            paneled = Ref(this);
            opened(true);
            sys::openColors(value, [me = Ref(this)](auto c) { heard(me, c); });
            return;
        }
        if (flyout::on(*this)) { flyout::close(); return; }
        auto *s = new Shades;
        s->dir = rtl() ? 2 : 1;
        s->set(value, opacity);
        s->chose = [me = Ref(this)](uint32_t c) { if (auto *w = static_cast<Well *>(me.get())) w->tell(c); };
        flyout::open(*this, s, Shades::size(opacity), true);
    }
    bool key(const Key &k) override {
        if (!off && k.down && ((k.vk == VK_DOWN && k.mods == M_ALT) || (k.vk == VK_F4 && !k.mods))) { act(SWATCH, 0); return true; }
        return Control::key(k);
    }
    void focus(bool on, Focused how) override { if (!on) flyout::gone(*this); Control::focus(on, how); }
    void gone() override {
        flyout::gone(*this);
        if (paneled.id == id) { paneled = {}; sys::closeColors(); }
        Control::gone();
    }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const State s = how(SWATCH);
        const Look l = look(STANDARD, s);
        if (shape != MINIMAL) plate(d, all(), 4, l, fade(0, l.fill));
        const Rect in = shape == MINIMAL ? all() : inset(at(SWATCH), 4);
        const float r = shape == MINIMAL ? 4 : 2;
        if (value >> 24 < 255) squares(d, in, r);
        fill(d, in, r, value);
        stroke(d, in, r, p.plain ? p.line : s == HOVER ? p.line : p.edgeStrong);
        if (off) fill(d, in, r, (p.dark ? 0x99202020 : 0x99F3F3F3));
        if (shape != EXPANDED) return;
        const State o = how(PANEL);
        const Rect end = at(PANEL);
        fill(d, inset(end, 2), 3, fade(1, look(SUBTLE, o).fill));
        glyph(d, glyphs::COLOR, end, 12, look(SUBTLE, o).ink);
    }
    void about(access::About &a) { a.role = access::R_BUTTON; a.value = "#" + hexOf(value, opacity); a.popup = a.presses = true; a.disabled = off; }
    void axAbout(uint32_t part, access::About &a) override {
        about(a);
        if (part) { a.value.clear(); a.name = words::own(words::More); return; }
        a.expanded = open ? 2 : 1;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override { return part || shape != EXPANDED ? std::vector<access::Piece>{} : std::vector<access::Piece>{{PANEL + 1}}; }
    Rect axPlace(uint32_t part) override { return at(part ? int(part) - 1 : SWATCH); }
    bool axPress(uint32_t part) override { if (off) return false; act(part ? int(part) - 1 : SWATCH, 0); return true; }
    bool axExpand(uint32_t, bool on) override { if (off) return false; if (on != (flyout::on(*this) != nullptr)) act(SWATCH, 0); return true; }
};
Ref Well::paneled;

// ---- The font

struct FontButton final : Button {
    static Ref paneled;
    std::string family;
    float points = 14;
    struct Font { Said said; std::string family; float points; };
    static Font read(Reader r) {
        Font f;
        f.said.size = r.u32();
        if (r.flag()) f.said.flags = B_DISABLED;
        f.said.tint = r.color();
        f.family = r.str();
        r.str();
        f.points = r.f32();
        if (!(f.points > 0)) f.points = 14;
        char size[32];
        snprintf(size, sizeof size, "%g", double(std::round(f.points * 100) / 100));
        // A bar in a name would make a symbol of it.
        std::string name = f.family.empty() ? "Segoe UI" : f.family;
        std::replace(name.begin(), name.end(), '|', ' ');
        f.said.title = name + " " + size;
        return f;
    }
    void args(Reader r) override {
        Font f = read(r);
        family = f.family; points = f.points;
        set(f.said);
        if (paneled.id != id) return;
        if (off) { paneled = {}; sys::closeFonts(); opened(false); } else show();
    }
    void show() {
        sys::openFonts(family, points, [me = Ref(this)](const std::string &family, float size) {
            auto *b = static_cast<FontButton *>(me.get());
            if (!(size > 0)) { if (paneled.id == me.id) paneled = {}; if (b) b->opened(false); return; }
            if (b && !b->off && (family != b->family || size != b->points)) emit(b->slot, ON_TEXT, size, family);
        });
    }
    void act(int, uint32_t) override {
        if (scripted()) return;
        if (Node *n = paneled.get(); n && n != this) static_cast<FontButton *>(n)->opened(false);
        paneled = Ref(this);
        opened(true);
        show();
    }
    void gone() override {
        if (paneled.id == id) { paneled = {}; sys::closeFonts(); }
        Button::gone();
    }
    void axAbout(uint32_t part, access::About &a) override { Button::axAbout(part, a); a.popup = true; }
};
Ref FontButton::paneled;

VEIN_LOAD {
    onNative("color", [] { return new Well; }, Well::natural);
    onNative("font", [] { return new FontButton; }, [](Reader r, float w) { return Button::natural(FontButton::read(r).said, w); });
}
}
