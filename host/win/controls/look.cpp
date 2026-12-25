// How Windows 11 draws its controls: the colors of its themes, plates, the focus ring, marks, words and glyphs.
#include "control.h"
#include "../picture/picture.h"
#include <d2d1_1helper.h>
#include <algorithm>
#include <cmath>
#include <map>
#pragma comment(lib, "d2d1.lib")

namespace vein::controls {

// ---- Colors

VeinColor same(Argb c) { return c >> 24 ? VeinColor{c, c} : VeinColor{0, 0}; }
Argb between(Argb a, Argb b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    if (!(a >> 24)) a = b & 0xFFFFFF;
    if (!(b >> 24)) b = a & 0xFFFFFF;
    Argb out = 0;
    for (int i = 0; i < 32; i += 8) {
        const float x = float(a >> i & 255), y = float(b >> i & 255);
        out |= Argb(std::lround(x + (y - x) * t)) << i;
    }
    return out;
}
static float bright(Argb c) {
    auto part = [](Argb v) { const float x = float(v & 255) / 255; return x <= 0.03928f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * part(c >> 16) + 0.7152f * part(c >> 8) + 0.0722f * part(c);
}
Argb readsOn(Argb c) { return bright(c) > 0.3f ? 0xFF000000 : 0xFFFFFFFF; }

static const VeinColor NIGHT{0xFF000000, 0xFF000001}; // tells dark from light without asking the registry

static Palette dressed(bool night, Argb accent) {
    if (night) return {
        true, false,
        0xFFFFFFFF, 0xC5FFFFFF, 0x87FFFFFF, 0x5DFFFFFF,
        accent, 0x28FFFFFF, accent,
        0xFF000000, 0x80000000, 0x87FFFFFF,
        {0x0FFFFFFF, 0x15FFFFFF, 0x08FFFFFF, 0x0BFFFFFF}, {0x00FFFFFF, 0x0FFFFFFF, 0x0AFFFFFF, 0x00FFFFFF},
        {0x19000000, 0x0BFFFFFF, 0x12FFFFFF, 0x00FFFFFF}, {0x0FFFFFFF, 0x15FFFFFF, 0xB31E1E1E, 0x0BFFFFFF},
        0x8BFFFFFF, 0x3FFFFFFF, 0xFF454545,
        0x12FFFFFF, 0x18FFFFFF, 0x14FFFFFF, 0x23000000,
        0x8BFFFFFF, 0x28FFFFFF,
        0x15FFFFFF, 0x0DFFFFFF, 0x19000000, 0xFF202020,
        0xFF2C2C2C, 0x33000000,
        0xFFFFFFFF, 0xB3000000,
        0xFF6CCB5F, 0xFFFCE100, 0xFFFF99A4
    };
    return {
        false, false,
        0xE4000000, 0x9E000000, 0x72000000, 0x5C000000,
        accent, 0x37000000, accent,
        0xFFFFFFFF, 0xB3FFFFFF, 0xFFFFFFFF,
        {0xB3FFFFFF, 0x80F9F9F9, 0x4DF9F9F9, 0x4DF9F9F9}, {0x00000000, 0x09000000, 0x06000000, 0x00000000},
        {0x06000000, 0x0F000000, 0x18000000, 0x00000000}, {0xB3FFFFFF, 0x80F9F9F9, 0xFFFFFFFF, 0x4DF9F9F9},
        0x72000000, 0x51000000, 0xFFFFFFFF,
        0x0F000000, 0x29000000, 0x14FFFFFF, 0x66000000,
        0x72000000, 0x37000000,
        0x0F000000, 0xB3FFFFFF, 0x0F000000, 0xFFF3F3F3,
        0xFFF9F9F9, 0x0F000000,
        0xE4000000, 0xB3FFFFFF,
        0xFF0F7B0F, 0xFF9D5D00, 0xFFC42B1C
    };
}
/// A contrast theme has its few colors, and every edge shows.
static Palette contrasting(bool night) {
    const Argb face = contrastColor(COLOR_BTNFACE), text = contrastColor(COLOR_BTNTEXT), high = contrastColor(COLOR_HIGHLIGHT), on = contrastColor(COLOR_HIGHLIGHTTEXT);
    const Argb gray = contrastColor(COLOR_GRAYTEXT), back = contrastColor(COLOR_WINDOW), words = contrastColor(COLOR_WINDOWTEXT);
    return {
        night, true,
        words, words, words, gray,
        high, gray, contrastColor(COLOR_HOTLIGHT),
        on, on, back,
        {face, on, on, face}, {0, on, on, 0},
        {back, back, back, back}, {back, back, back, back},
        words, gray, face,
        text, text, high, high,
        words, gray,
        words, back, words, back,
        back, words,
        words, back,
        words, high, high
    };
}
const Palette &palette() {
    static Palette now;
    static bool known, night, plain;
    static Argb accent;
    const bool n = argb(NIGHT) & 1, p = contrast();
    const Argb a = argb(VeinColor{4, 4});
    // The colors of a contrast theme are the system's own to keep, and may change under us.
    if (!known || p || n != night || p != plain || a != accent) now = p ? contrasting(n) : dressed(n, a);
    known = true; night = n; plain = p; accent = a;
    return now;
}
Argb accentOr(VeinColor tint) {
    const Argb c = palette().plain ? 0 : argb(tint);
    return c ? c : palette().accent;
}

Look look(Kind kind, State state, Argb tint, bool danger) {
    const Palette &p = palette();
    if (p.plain) {
        // Hovered and pressed: the highlight as words and edge on its own background.
        if (state == OFF) return {kind == SUBTLE || kind == LINK ? 0 : p.fill[OFF], p.off, kind == SUBTLE || kind == LINK ? 0 : p.off, kind == SUBTLE || kind == LINK ? 0 : p.off};
        if (state != REST) return {p.onAccent, p.accent, p.accent, p.accent};
        if (kind == ACCENT) return {p.accent, p.onAccent, p.accent, p.accent};
        if (kind == SUBTLE) return {0, p.text, 0, 0};
        if (kind == LINK) return {0, p.accentText, 0, 0};
        return {p.fill[REST], contrastColor(COLOR_BTNTEXT), p.edge, p.edgeStrong};
    }
    const Argb main = danger ? p.bad : tint ? tint : p.accent;
    switch (kind) {
        case ACCENT: {
            if (state == OFF) return {p.accentOff, p.onAccentOff, 0, 0};
            const Argb on = danger || tint ? readsOn(main) : p.onAccent;
            return {faint(main, state == HOVER ? 0.9f : state == PRESSED ? 0.8f : 1), state == PRESSED ? faint(on, p.dark ? 0.5f : 0.7f) : on, p.onEdge, state == PRESSED ? p.onEdge : p.onEdgeStrong};
        }
        case SUBTLE: {
            const Argb ink = danger ? p.bad : tint ? tint : p.text;
            return {p.subtle[state], state == OFF ? p.off : state == PRESSED ? faint(ink, 0.77f) : ink, 0, 0};
        }
        case LINK: return {p.subtle[state], state == OFF ? p.off : state == PRESSED ? faint(main, 0.8f) : main, 0, 0};
        case TINTED: {
            if (state == OFF) return {p.fill[OFF], p.off, p.edge, p.edge};
            return {faint(main, state == HOVER ? 0.24f : state == PRESSED ? 0.14f : 0.18f), state == PRESSED ? faint(main, 0.8f) : main, faint(main, 0.12f), faint(main, 0.12f)};
        }
        case STANDARD: break;
    }
    const Argb ink = danger ? p.bad : tint ? tint : p.text;
    const bool lit = state == REST || state == HOVER;
    return {p.fill[state], state == OFF ? p.off : state == PRESSED ? faint(ink, p.dark ? 0.77f : 0.69f) : ink, p.edge, lit ? p.edgeStrong : p.edge, p.dark};
}

// ---- Shapes

Rect inset(Rect r, float by) { return {r.x + by, r.y + by, std::max(r.w - 2 * by, 0.f), std::max(r.h - 2 * by, 0.f)}; }
static D2D1_ROUNDED_RECT rounded(Rect r, float radius) {
    radius = std::clamp(radius, 0.f, std::min(r.w, r.h) / 2);
    return {r.d2d(), radius, radius};
}
void fill(Draw &d, Rect r, float radius, Argb c) {
    if (!(c >> 24) || r.w <= 0 || r.h <= 0) return;
    if (radius <= 0) d.dc->FillRectangle(r.d2d(), brush(ink(c)));
    else d.dc->FillRoundedRectangle(rounded(r, radius), brush(ink(c)));
}
static void strokeWith(Draw &d, Rect r, float radius, ID2D1Brush *b, float width) {
    const Rect in = inset(r, width / 2);
    if (in.w <= 0 || in.h <= 0) return;
    if (radius <= 0) d.dc->DrawRectangle(in.d2d(), b, width);
    else d.dc->DrawRoundedRectangle(rounded(in, std::max(std::min(radius, std::min(r.w, r.h) / 2) - width / 2, 0.f)), b, width);
}
void stroke(Draw &d, Rect r, float radius, Argb c, float width) { if (c >> 24) strokeWith(d, r, radius, brush(ink(c)), width); }

static ID2D1StrokeStyle *roundEnds() {
    static Com<ID2D1StrokeStyle> style; // the factory's, which outlives a lost device
    if (!style) gfx().d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &style);
    return style.Get();
}
void segment(Draw &d, Point a, Point b, Argb c, float width) { if (c >> 24) d.dc->DrawLine({a.x, a.y}, {b.x, b.y}, brush(ink(c)), width, roundEnds()); }
void circle(Draw &d, Point m, float radius, Argb c) { if (c >> 24 && radius > 0) d.dc->FillEllipse({{m.x, m.y}, radius, radius}, brush(ink(c))); }

/// From one color to another over the 3 points next to an edge. There are few pairs of them, and they are kept.
static ID2D1LinearGradientBrush *shine(Argb strong, Argb weak) {
    static std::map<std::pair<Argb, Argb>, Com<ID2D1LinearGradientBrush>> all;
    static uint32_t generation;
    if (generation != gfx().generation || all.size() > 64) { all.clear(); generation = gfx().generation; }
    auto &b = all[{strong, weak}];
    if (b) return b.Get();
    const D2D1_GRADIENT_STOP stops[] = {{0.33f, ink(strong)}, {1, ink(weak)}};
    Com<ID2D1GradientStopCollection> c;
    if (SUCCEEDED(gfx().dc->CreateGradientStopCollection(stops, 2, &c))) gfx().dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 3}), c.Get(), &b);
    return b.Get();
}
void plate(Draw &d, Rect r, float radius, const Look &l, Argb filled) {
    fill(d, r, radius, filled);
    if (!((l.edge | l.edgeStrong) >> 24)) return;
    if (l.edge == l.edgeStrong) { stroke(d, r, radius, l.edge); return; }
    auto *b = shine(l.edgeStrong, l.edge);
    if (!b) { stroke(d, r, radius, l.edge); return; }
    b->SetStartPoint({0, l.above ? r.y : r.y + r.h});
    b->SetEndPoint({0, l.above ? r.y + 3 : r.y + r.h - 3});
    strokeWith(d, r, radius, b, 1);
}
void ring(Draw &d, Rect r, float radius) {
    const Palette &p = palette();
    stroke(d, inset(r, -3), radius + 3, p.ringOut, 2);
    stroke(d, inset(r, -1), radius + 1, p.ringIn, 1);
}
void check(Draw &d, Rect box, Argb c, float share) {
    const float s = std::min(box.w, box.h) / 20, x = box.x + (box.w - 20 * s) / 2, y = box.y + (box.h - 20 * s) / 2, w = 1.4f * s;
    const Point a{x + 5.6f * s, y + 10.3f * s}, b{x + 8.6f * s, y + 13.2f * s}, e{x + 14.4f * s, y + 6.9f * s};
    const float first = 0.34f;
    auto on = [](Point p, Point q, float t) { return Point{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t}; };
    if (share <= 0 || !(c >> 24)) return;
    if (share <= first) { segment(d, a, on(a, b, share / first), c, w); return; }
    const Point tip = on(b, e, std::min((share - first) / (1 - first), 1.f));
    // One path, so that a see-through color does not show twice where the strokes meet.
    Com<ID2D1PathGeometry> path;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(gfx().d2dFactory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
    sink->BeginFigure({a.x, a.y}, D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLine({b.x, b.y});
    sink->AddLine({tip.x, tip.y});
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    d.dc->DrawGeometry(path.Get(), brush(ink(c)), w, roundEnds());
}
void mixedMark(Draw &d, Rect box, Argb c) {
    const float s = std::min(box.w, box.h) / 20, y = box.y + box.h / 2, x = box.x + box.w / 2;
    segment(d, {x - 4 * s, y}, {x + 4 * s, y}, c, 1.4f * s);
}
void arc(Draw &d, Rect box, float from, float sweep, Argb c, float width) {
    if (!(c >> 24) || sweep <= 0) return;
    const float r = std::min(box.w, box.h) / 2 - width / 2;
    const Point m{box.x + box.w / 2, box.y + box.h / 2};
    if (r <= 0) return;
    if (sweep >= 360) { d.dc->DrawEllipse({{m.x, m.y}, r, r}, brush(ink(c)), width); return; }
    auto at = [&](float degrees) { const float t = (degrees - 90) * 3.14159265f / 180; return D2D1_POINT_2F{m.x + r * std::cos(t), m.y + r * std::sin(t)}; };
    Com<ID2D1PathGeometry> path;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(gfx().d2dFactory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
    sink->BeginFigure(at(from), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddArc({at(from + sweep), {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, sweep > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    d.dc->DrawGeometry(path.Get(), brush(ink(c)), width, roundEnds());
}
void spin(Draw &d, Rect box, Argb c, double ms) {
    // Two seconds a round: the arc grows to half the ring, and shrinks again, while all of it turns.
    const float t = float(std::fmod(ms, 2000) / 2000), width = std::max(std::min(box.w, box.h) * 0.094f, 1.5f);
    const float from = t < 0.5f ? 0 : 360 * (t - 0.5f), to = t < 0.5f ? 360 * t : 180, turn = t < 0.5f ? 900 * t : 450 + 1260 * (t - 0.5f);
    arc(d, box, turn + from, std::max(to - from, 1.f), c, width);
}

// ---- Words

void Label::set(std::string_view s, Type t) {
    if (s == words && scale && t.size == type.size && t.weight == type.weight && t.digits == type.digits && t.family == type.family && t.lines == type.lines) return;
    words = std::string(s);
    type = std::move(t);
    scale = 0;
}
static text::Words wordsOf(const std::string &s, const Type &t, uint32_t align, uint32_t lines) {
    text::Words w;
    w.text = wide(s);
    w.size = t.size * textScale();
    w.weight = t.weight;
    w.align = align;
    w.lines = lines;
    w.style.family = t.family;
    if (t.digits) w.style.flags |= text::T_TABULAR;
    return w;
}
void Label::lay() {
    if (scale == textScale()) return;
    scale = textScale();
    width = -1;
    whole = text::set(wordsOf(words, type, 3, 0), 100000, -1);
    takes = words.empty() ? Size{} : whole.used();
}
text::Page &Label::within(float w, uint32_t a) {
    if (w != width || a != align) narrow = text::set(wordsOf(words, type, a, type.lines), w, -1);
    width = w; align = a;
    return narrow;
}
Size Label::size(float room) {
    lay();
    if (takes.w <= room || words.empty()) return takes;
    room = std::max(room, 0.f);
    if (type.lines == 1) return {room, takes.h};
    return within(room, align ? align : 3).used();
}
void Label::draw(Draw &d, Rect box, Argb c, Side side, bool rtl) {
    if (words.empty() || !(c >> 24) || box.w <= 0) return;
    lay();
    const uint32_t a = side == MIDDLE ? 1 : (side == START) == rtl ? 5 : 3;
    // Words sharp on the pixels, wherever the middle is.
    auto even = [&](float v) { return std::round(v * d.scale) / d.scale; };
    const bool fits = takes.w <= box.w + 0.5f && whole.words.text.find(L'\n') == std::wstring::npos;
    text::Page &p = fits ? whole : within(box.w, a);
    const float x = !fits || a == 3 ? box.x : a == 5 ? box.x + box.w - takes.w : box.x + (box.w - takes.w) / 2;
    p.draw(d, {even(x), even(box.y + (box.h - p.used().h) / 2)}, same(c));
}

// ---- Glyphs

void glyph(Draw &d, wchar_t which, Rect box, float size, Argb c, float degrees) {
    if (!(c >> 24)) return;
    static std::map<float, Com<IDWriteTextFormat>> formats;
    auto &f = formats[size];
    if (!f) {
        static const auto font = text::family("Segoe Fluent Icons, Segoe MDL2 Assets", false, 16);
        if (FAILED(gfx().dwrite->CreateTextFormat(font.first.c_str(), font.second.Get(), DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f))) return;
        f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    const D2D1_POINT_2F m{box.x + box.w / 2, box.y + box.h / 2};
    Matrix was;
    d.dc->GetTransform(&was);
    if (degrees) d.dc->SetTransform(D2D1::Matrix3x2F::Rotation(degrees, m) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
    d.dc->DrawText(&which, 1, f.Get(), {m.x - size, m.y - size, m.x + size, m.y + size}, brush(ink(c)));
    if (degrees) d.dc->SetTransform(was);
}

Title titleOf(std::string_view s) {
    const size_t bar = s.find('|');
    if (bar == std::string_view::npos) return {{}, std::string(s), {}};
    Title t{std::string(s.substr(0, bar)), std::string(s.substr(bar + 1)), {}};
    if (const size_t hash = t.symbol.find('#'); hash != std::string::npos) { t.label = t.symbol.substr(hash + 1); t.symbol.resize(hash); }
    if (!t.symbol.empty() && !pics::hasSymbol(t.symbol)) {
        notYet("symbol " + t.symbol);
        // Words are better than nothing to press.
        if (t.text.empty()) t.text = t.label;
        t.symbol.clear();
    }
    return t;
}
void Caption::set(std::string_view title, Type t, float size) { set(titleOf(title), std::move(t), size); }
void Caption::set(Title title, Type t, float size) {
    said = std::move(title);
    type = t;
    icon = size;
    words.set(said.text, std::move(t));
}
Size Caption::size(float room) {
    const float pic = said.symbol.empty() ? 0 : icon * textScale();
    if (said.text.empty()) return {pic, pic};
    const float before = pic ? pic + gap : 0;
    const Size s = words.size(room - before);
    return {before + s.w, std::max(s.h, pic)};
}
void Caption::draw(Draw &d, Rect box, Argb c, Side side, bool rtl, double busy) {
    const bool pictured = !said.symbol.empty() || busy >= 0;
    const float pic = pictured ? icon * textScale() : 0, before = pic && !said.text.empty() ? pic + gap : pic;
    const float wide = std::min(before + (said.text.empty() ? 0 : words.size(box.w - before).w), box.w);
    const float free = box.w - wide, x = side == START ? 0 : side == MIDDLE ? free / 2 : free;
    auto placed = [&](float from, float w) { return Rect{rtl ? box.x + box.w - x - from - w : box.x + x + from, box.y, w, box.h}; };
    if (pictured) {
        const Rect at = placed(0, pic);
        if (busy >= 0) spin(d, {at.x, at.y + (at.h - pic) / 2, pic, pic}, c, busy);
        else pics::drawSymbol(d, said.symbol, at, pic / pics::symbolSize(said.symbol, 1, type.weight).w, type.weight, ink(c), rtl); // as large as its room, not as letters of that size
    }
    if (!said.text.empty()) words.draw(d, placed(before, wide - before), c, START, rtl);
}

Metrics metrics(uint32_t size) {
    static const Metrics ALL[] = {{20, 11, 6, 11}, {24, 12, 8, 12}, {32, 14, 12, 16}, {40, 16, 16, 18}, {48, 18, 20, 20}};
    Metrics m = ALL[std::min(size, 4u)];
    // The font grows by itself, in what sets the words; the room around it keeps its measure.
    const float line = m.font * 1.33f;
    m.height = std::round(m.height + line * (textScale() - 1));
    return m;
}

}
