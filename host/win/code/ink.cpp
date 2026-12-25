// How an editor is drawn: only the rows that show, and of those only the letters that do.
#include "sheet.h"
#include <algorithm>
#include <cmath>

namespace vein::code {

enum : uint32_t { ROW_ACTIVE = 1, ROW_FOLDS = 2, ROW_FOLDED = 4 };
enum : uint32_t { RUN_UNDER = 4, RUN_THROUGH = 8 };
enum : uint32_t { BOX_SELECTION = 1, BOX_LINE, BOX_FIND, BOX_FOUND, BOX_BRACKET, BOX_ERROR, BOX_DOTTED = 9, BOX_LINK, BOX_COMPOSED };
/// The editor's colors by their numbers; those between are the syntax's, and from OWN on the app's.
enum : uint32_t { C_TEXT, C_GHOST = 10, C_NUMBER, C_NUMBER_ON, C_FOLD, C_GUTTER, C_ACTIVE, C_SELECTION, C_CARET, C_FIND, C_FOUND, C_BRACKET, C_GUIDE, C_DOTS, C_HINT, C_ERROR, C_NOTE = 27, C_BLANK, C_RULER, C_LINK, C_COUNT, C_OWN = 64 };

// ---- Colors

/// In a contrast theme only its own colors are to be told apart by everyone.
static uint32_t themed(uint32_t n) {
    switch (n) {
    case C_GHOST: case C_NUMBER: case C_FOLD: case C_GUIDE: case C_DOTS: case C_HINT: case C_BLANK: case C_RULER: return contrastColor(COLOR_GRAYTEXT);
    case C_GUTTER: case C_ACTIVE: return contrastColor(COLOR_WINDOW);
    case C_SELECTION: case C_FIND: case C_FOUND: return contrastColor(COLOR_HIGHLIGHT);
    case C_LINK: return contrastColor(COLOR_HOTLIGHT);
    }
    return contrastColor(COLOR_WINDOWTEXT);
}
VeinColor Sheet::raw(uint32_t n) const { return n < C_COUNT ? colors[n] : n >= C_OWN && n - C_OWN < own.size() ? own[n - C_OWN] : colors[C_TEXT]; }
uint32_t Sheet::tint(uint32_t n) const { return contrast() ? themed(n) : argb(raw(n)); }
static D2D1_COLOR_F shade(uint32_t c) { return D2D1::ColorF(c & 0xFFFFFF, float(c >> 24) / 255); }
void Sheet::resolve(ID2D1DeviceContext *dc) {
    bool other = generation != gfx().generation || inks.size() != C_COUNT + own.size();
    plain = contrast();
    if (other) { inks.clear(); inks.resize(C_COUNT + own.size()); generation = gfx().generation; }
    for (uint32_t i = 0; i < inks.size(); i++) {
        const uint32_t c = tint(i < C_COUNT ? i : i - C_COUNT + C_OWN);
        Ink &k = inks[i];
        if (k.brush && k.argb == c) continue;
        k.argb = c;
        // The letters that have the brush already follow it.
        if (k.brush) k.brush->SetColor(shade(c)); else dc->CreateSolidColorBrush(shade(c), &k.brush);
    }
    if (other) epoch++;
}
ID2D1SolidColorBrush *Sheet::ink(uint32_t n) {
    const size_t i = n < C_COUNT ? n : n >= C_OWN ? size_t(n) - C_OWN + C_COUNT : size_t(C_TEXT);
    return inks[i < inks.size() ? i : size_t(C_TEXT)].brush.Get();
}

// ---- Words beside and over the rows

static Com<IDWriteTextLayout> words(const Face &f, const std::wstring &s) {
    Com<IDWriteTextLayout> l;
    if (f.format) gfx().dwrite->CreateTextLayout(s.data(), UINT32(s.size()), f.format.Get(), 1e6f, 1e6f, &l);
    return l;
}
IDWriteTextLayout *Sheet::numberOf(uint32_t n, float &width) {
    if (numbers.size() > 4096) numbers.clear();
    Said &s = numbers[n];
    if (!s.layout) {
        s.layout = words(*face(), std::to_wstring(n));
        DWRITE_TEXT_METRICS m{};
        if (s.layout) { s.layout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, face()->ascent + face()->descent, face()->ascent); s.layout->GetMetrics(&m); }
        s.width = m.width;
    }
    width = s.width;
    return s.layout.Get();
}
void Sheet::drawNote(Draw &d, const std::wstring &s, float y, bool isRest) {
    if (s.empty()) return;
    const Face &f = *face();
    Com<IDWriteTextLayout> &l = notes[isRest];
    if (!l) {
        std::wstring flat;
        for (const wchar_t c : s) if (c == L'\t') flat += L"    "; else flat += c;
        l = words(f, flat);
        if (!l) return;
        l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, now.row, std::round((now.row - f.ascent - f.descent) / 2 + f.ascent));
    }
    const float x = textLeft(), top = float(now.pad + y - scroll.y);
    if (isRest) {
        size_t lines = 1, widest = 0, on = 0;
        for (const wchar_t c : s) { if (c == L'\n') { lines++; on = 0; } else widest = std::max(widest, ++on); }
        d.dc->FillRectangle({x, top, x + std::clamp(float(widest + 2) * f.advances[96], 40.f, 4000.f), top + float(lines) * now.row}, ink(C_GUTTER));
    }
    d.dc->DrawTextLayout({x, top}, l.Get(), ink(isRest ? C_GHOST : C_HINT), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

// ---- Lines

static ID2D1StrokeStyle *roundEnds() {
    static const Com<ID2D1StrokeStyle> s = [] {
        Com<ID2D1StrokeStyle> s;
        gfx().d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &s);
        return s;
    }();
    return s.Get();
}
static void path(Draw &d, std::initializer_list<Point> p, ID2D1Brush *b, float thick) {
    for (auto i = p.begin(); i + 1 < p.end(); ++i) d.dc->DrawLine({i->x, i->y}, {i[1].x, i[1].y}, b, thick, roundEnds());
}
static void line(Draw &d, float x, float to, float y, text::Clause::Line how, float thick, ID2D1Brush *b) {
    using L = text::Clause;
    if (how == L::SOLID) d.dc->FillRectangle({x, y - thick / 2, to, y + thick / 2}, b);
    else if (how == L::WAVY) {
        bool up = true;
        for (float at = x; at < to; up = !up) {
            const float next = std::min(at + 2, to);
            d.dc->DrawLine({at, y + (up ? 1 : -1.5f)}, {next, y + (up ? -1.5f : 1)}, b, thick, roundEnds());
            at = next;
        }
    } else if (how != L::NONE) {
        const float on = how == L::DOTTED ? 1.5f * thick : 4 * thick, step = how == L::DOTTED ? 4 * thick : 6 * thick;
        for (float at = x; at < to; at += step) d.dc->FillRectangle({at, y - thick / 2, std::min(at + on, to), y + thick / 2}, b);
    }
}

// ---- Rows

/// The letters between two points once more, in one color on another.
void Sheet::again(Draw &d, Row &r, float x, float to, float top, float bottom, float base, D2D1_COLOR_F back, D2D1_COLOR_F letters) {
    d.dc->PushAxisAlignedClip({x, top, to, bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    Com<ID2D1SolidColorBrush> b;
    d.dc->FillRectangle({x, top, to, bottom}, brush(back));
    const float left = leftOf(r);
    if (SUCCEEDED(d.dc->CreateSolidColorBrush(letters, &b))) r.laid->draw(d.dc, {left, top}, base, x - left, to - left, [](uint32_t)  -> ID2D1Brush * { return nullptr; }, epoch, b.Get());
    d.dc->PopAxisAlignedClip();
}
void Sheet::drawMarks(Draw &d, Row &r, float base, float bottom) {
    const float left = leftOf(r);
    for (const Mark &m : marks) {
        if (m.to <= r.at || m.at >= r.at + r.length) continue;
        const float a = left + r.xOf(std::max(m.at, r.at) - r.at), z = left + r.xOf(std::min(m.to - r.at, r.length));
        const float x = std::min(a, z), to = std::max(a, z);
        const bool own = m.look.back && m.look.ink;
        if (own) again(d, r, x, to, topOf(r), bottom, base, *m.look.back, *m.look.ink);
        const float thick = m.look.bold ? 2.f : 1.f;
        // A gap, so that two parts of what is composed are seen to be two.
        line(d, x, std::max(to - 1, x), std::min(base + 2 + thick / 2, bottom - thick / 2), m.look.line, thick,
             m.look.rule ? brush(*m.look.rule) : own ? brush(*m.look.ink) : ink(C_TEXT));
    }
}
void Sheet::drawRow(Draw &d, Row &r, float top, float bottom, Size room) {
    ID2D1DeviceContext *dc = d.dc;
    Laid &l = *r.laid;
    const float left = leftOf(r), start = scroll.x > 0 ? now.gutter : 0, high = bottom - top;
    const float base = std::round((top + r.base) * d.scale) / d.scale;
    auto wide = [&](uint32_t c) { dc->FillRectangle({start, top, room.w, bottom}, ink(c)); };
    if (r.flags & ROW_ACTIVE) wide(C_ACTIVE);
    if (r.behind && !plain) wide(r.behind);
    for (uint32_t i = 0; i < std::min(r.guides, 200u); i++) {
        const float x = std::floor(textLeft() + float(i) * now.tab);
        dc->FillRectangle({x, top, x + 1, bottom}, ink(C_GUIDE));
    }
    // From one unit of the letters to another, as far as it shows.
    auto span = [&](uint32_t from, uint32_t to, auto each) {
        const float a = left + l.x(l.unit(from)), z = left + l.x(l.unit(to)), x = std::max(std::min(a, z), start - 8), e = std::min(std::max(a, z), room.w + 8);
        if (e > x) each(x, e);
    };
    auto runs = [&](auto each) { for (const Laid::Look &k : l.looks) {
        const float a = left + l.x(k.from), z = left + l.x(k.to), x = std::max(std::min(a, z), start - 8), e = std::min(std::max(a, z), room.w + 8);
        if (e > x) each(k, x, e);
    } };
    if (!plain) {
        runs([&](const Laid::Look &k, float x, float to) { if (k.colors >> 16) dc->FillRectangle({x, top, to, bottom}, ink(k.colors >> 16)); });
        for (const Insert &k : r.inserts) if (k.bg) span(k.at, k.at + k.length, [&](float x, float to) {
            const float round = std::min((to - x) / 2, 3.f);
            dc->FillRoundedRectangle(D2D1::RoundedRect({x, top + 1, to, bottom - 1}, round, round), ink(k.bg));
        });
    }
    const float space = face()->space();
    auto boxes = [&](bool over) { for (const Box &b : r.boxes) {
        if (b.kind >= BOX_BRACKET != over) continue;
        const float a = left + r.xOf(b.at), z = b.kind == BOX_LINE ? room.w : b.at == b.to ? a + space : left + r.xOf(b.to);
        const float x = std::max(std::min(a, z), start - 8), to = std::min(std::max(a, z), room.w + 8);
        if (to <= x) continue;
        switch (b.kind) {
        case BOX_SELECTION: case BOX_LINE: {
            if (d.paper) break;
            ID2D1SolidColorBrush *c = ink(C_SELECTION);
            if (plain) { again(d, r, x, to, top, bottom, base, shade(contrastColor(COLOR_HIGHLIGHT)), shade(contrastColor(COLOR_HIGHLIGHTTEXT))); break; }
            c->SetOpacity(active ? 1.f : 0.5f);
            dc->FillRectangle({x, top, to, bottom}, c);
            c->SetOpacity(1);
            break;
        }
        case BOX_FIND: case BOX_FOUND:
            if (plain) dc->DrawRectangle({x + 1, top + 1, to - 1, bottom - 1}, ink(C_FIND), b.kind == BOX_FOUND ? 2.f : 1.f);
            else dc->FillRectangle({x, top + 1, to, bottom - 1}, ink(b.kind == BOX_FIND ? C_FIND : C_FOUND));
            break;
        case BOX_BRACKET: dc->DrawRectangle({x + 0.5f, top + 1.5f, to - 0.5f, bottom - 1.5f}, ink(C_BRACKET), 1); break;
        case BOX_COMPOSED:
            if (std::any_of(marks.begin(), marks.end(), [&](const Mark &m) { return m.at < r.at + b.to && m.to > r.at + b.at; })) break;
            [[fallthrough]];
        case BOX_LINK: line(d, x, to, std::min(base + 2.5f, bottom - 0.5f), text::Clause::SOLID, 1, ink(b.kind == BOX_LINK ? C_LINK : C_TEXT)); break;
        default:
            if (b.kind >= BOX_ERROR && b.kind <= BOX_DOTTED) line(d, x, to, std::min(base + 3, bottom - 1.5f), b.kind == BOX_DOTTED ? text::Clause::DOTTED : text::Clause::WAVY, 1, ink(C_ERROR + b.kind - BOX_ERROR));
        }
    } };
    auto letters = [&] {
        l.draw(dc, {left, top}, base, start - left, room.w - left, [&](uint32_t c) -> ID2D1Brush * { return ink(c); }, epoch);
        runs([&](const Laid::Look &k, float x, float to) {
            if (!(k.flags & (RUN_UNDER | RUN_THROUGH))) return;
            ID2D1Brush *c = ink(k.colors & 0xFFFF);
            if (k.flags & RUN_UNDER) line(d, x, to, std::min(base + 2.5f, bottom - 0.5f), text::Clause::SOLID, 1, c);
            if (k.flags & RUN_THROUGH) line(d, x, to, base - l.face(k).size * 0.25f, text::Clause::SOLID, 1, c);
        });
        if (!(now.flags & SHOWS_BLANKS)) return;
        ID2D1Brush *c = ink(C_BLANK);
        const float y = top + high / 2;
        for (uint32_t u = l.hit(start - left), end = l.hit(room.w - left); u < end; u++) {
            if (l.text[u] != L' ' && l.text[u] != L'\t') continue;
            const float x = left + l.x(u), to = left + l.x(u + 1);
            if (l.text[u] == L' ') dc->FillEllipse({{(x + to) / 2, y}, 1, 1}, c);
            else { path(d, {{x + 2, y}, {to - 3, y}}, c, 1); path(d, {{to - 6, y - 2.5f}, {to - 3, y}, {to - 6, y + 2.5f}}, c, 1); }
        }
    };
    // Letters drawn anew on a selection stay above the others.
    if (plain) { letters(); boxes(false); } else { boxes(false); letters(); }
    boxes(true);
    drawMarks(d, r, base, bottom);
    if (const auto at = dots(r)) {
        ID2D1SolidColorBrush *c = ink(C_DOTS);
        for (int i = 0; i < 3; i++) dc->FillEllipse({{at->x + at->w / 2 - 5 + float(i) * 5, at->y + at->h / 2}, 1.5f, 1.5f}, c);
        c->SetOpacity(0.5f);
        dc->DrawRoundedRectangle(D2D1::RoundedRect({at->x + 0.5f, at->y + 0.5f, at->x + at->w - 0.5f, at->y + at->h - 0.5f}, 3, 3), c, 1);
        c->SetOpacity(1);
    }
}
void Sheet::drawSide(Draw &d, const Row &r, float top, float bottom) {
    const float w = now.gutter;
    const bool folds = now.flags & HAS_FOLDS;
    if (r.flags & ROW_ACTIVE && scroll.x > 0) d.dc->FillRectangle({0, top, w, bottom}, ink(C_ACTIVE));
    for (const uint32_t bar : r.bars) {
        ID2D1Brush *c = ink(bar >> 8);
        switch (bar & 255) {
        case 0: d.dc->FillRectangle({0, top, 3, bottom}, c); break;
        case 1: d.dc->FillRectangle({0, top, 8, top + 2}, c); break;
        case 2: d.dc->FillRectangle({0, bottom - 2, 8, bottom}, c); break;
        }
    }
    float width = 0;
    if (r.number) if (IDWriteTextLayout *l = numberOf(r.number, width)) {
        const uint32_t worst = r.flags >> 4;
        const float base = std::round((top + r.base) * d.scale) / d.scale;
        d.dc->DrawTextLayout({w - (folds ? 14 : 4) - 4 - width, base - face()->ascent}, l, ink(worst ? std::min(C_ERROR + worst - 1, uint32_t(C_NOTE)) : r.flags & ROW_ACTIVE ? C_NUMBER_ON : C_NUMBER));
    }
    if (folds && r.flags & (ROW_FOLDS | ROW_FOLDED)) {
        const float x = w - 8, y = (top + bottom) / 2;
        if (r.flags & ROW_FOLDED) path(d, {{x - 1.5f, y - 3}, {x + 1.5f, y}, {x - 1.5f, y + 3}}, ink(C_FOLD), 1.25f);
        else path(d, {{x - 3, y - 1.5f}, {x, y + 1.5f}, {x + 3, y - 1.5f}}, ink(C_FOLD), 1.25f);
    }
}

// ---- All of it

float Sheet::caretWidth(float scale) {
    DWORD w = 1;
    SystemParametersInfoW(SPI_GETCARETWIDTH, 0, &w, 0);
    return std::max(float(w) / scale, 2.f);
}
void Sheet::draw(Draw &d, Size room) {
    if (!faces) return;
    ID2D1DeviceContext *dc = d.dc;
    resolve(dc);
    dc->PushAxisAlignedClip({0, 0, room.w, room.h}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto snap = [&](float v) { return std::round(v * d.scale) / d.scale; };
    const double upper = scroll.y - now.pad;
    auto first = std::upper_bound(rows.begin(), rows.end(), upper, [](double at, const Row &r) { return at < r.y; });
    if (first != rows.begin()) --first;
    auto each = [&](auto draw) { for (auto i = first; i != rows.end() && topOf(*i) < room.h; ++i) draw(*i, snap(topOf(*i)), snap(topOf(*i) + i->high)); };

    const bool aside = scroll.x > 0 && now.gutter > 0;
    dc->PushAxisAlignedClip({aside ? now.gutter : 0, 0, room.w, room.h}, D2D1_ANTIALIAS_MODE_ALIASED);
    each([&](Row &r, float top, float bottom) { drawRow(d, r, top, bottom, room); });
    for (const float v : rulers) { const float x = snap(textLeft() + v); dc->FillRectangle({x, 0, x + 1, room.h}, ink(C_RULER)); }
    drawNote(d, hint, 0, false);
    drawNote(d, rest, under, true);
    dc->PopAxisAlignedClip();

    if (aside) dc->FillRectangle({0, 0, now.gutter, room.h}, ink(C_GUTTER));
    if (now.gutter > 0) each([&](Row &r, float top, float bottom) { drawSide(d, r, top, bottom); });

    if (!strip.empty()) {
        const float x = room.w - 10 - now.right, high = std::max(room.h - now.top - now.bottom, 0.f), scale = std::min(high / std::max(now.height, 1.f), 1.f);
        for (const Strip &m : strip) {
            const float tall = std::min(std::max(m.h * scale, 6.f), high), y = now.top + std::min((now.pad + m.y) * scale, high - tall);
            const float at = m.lane >= 3 ? x : x + float(m.lane) * 10 / 3;
            dc->FillRectangle({at, y, m.lane >= 3 ? x + 10 : at + 10.f / 3, y + tall}, ink(m.tint));
        }
    }
    if (!d.paper) {
        const float w = snap(caretWidth(d.scale));
        auto bar = [&](uint32_t at) {
            const auto c = caret(at);
            if (!c || c->y >= room.h || c->y + c->h <= 0 || (aside && c->x < now.gutter - 1)) return;
            const float x = snap(c->x);
            dc->FillRectangle({x, snap(c->y), x + w, snap(c->y + c->h)}, ink(C_CARET));
        };
        if (drop) bar(*drop);
        else if (active && lit) for (size_t i = 0; i < std::min<size_t>(carets.size(), 500); i++) bar(carets[i]);
    }
    dc->PopAxisAlignedClip();
}
}
