// The text's places in bytes and units, the fonts of an editor, and the letters of its rows.
#include "sheet.h"
#include "../text/layout.h"
#include <cmath>
#pragma comment(lib, "dwrite.lib")

namespace vein::code {

// ---- Places

static uint32_t counted(const char *s, size_t n) {
    uint32_t all = 0;
    for (size_t i = 0; i < n; i++) { const uint8_t c = uint8_t(s[i]); all += ((c & 0xC0) != 0x80) + (c >= 0xF0); }
    return all;
}
void Mirror::replace(uint32_t at, uint32_t gone, std::string_view with) {
    bytes.replace(at, gone, with);
    blocks.resize(std::min<size_t>(blocks.size(), at / BLOCK + 1));
}
/// Goes on until the start of `block` is known, or until `most` units are passed.
void Mirror::count(uint32_t block, uint32_t most) const {
    while (blocks.size() <= block && blocks.size() * BLOCK <= bytes.size() && blocks.back() <= most)
        blocks.push_back(blocks.back() + counted(bytes.data() + (blocks.size() - 1) * BLOCK, BLOCK));
}
uint32_t Mirror::units(uint32_t place) const {
    place = std::min(place, size());
    const uint32_t block = place / BLOCK;
    count(block, UINT32_MAX);
    return blocks[block] + counted(bytes.data() + size_t(block) * BLOCK, place - block * BLOCK);
}
uint32_t Mirror::place(uint32_t units) const {
    count(UINT32_MAX, units);
    const size_t block = size_t(std::upper_bound(blocks.begin(), blocks.end(), units) - blocks.begin()) - 1;
    uint32_t n = blocks[block];
    size_t i = block * BLOCK;
    auto on = [&] { while (i < bytes.size() && (uint8_t(bytes[i]) & 0xC0) == 0x80) i++; };
    // A block may start inside a character that the one before counted.
    on();
    while (i < bytes.size() && n < units) { n += uint8_t(bytes[i]) >= 0xF0 ? 2 : 1; i++; on(); }
    return uint32_t(i);
}
std::string_view Mirror::cut(uint32_t from, uint32_t to) const {
    from = std::min(from, size());
    return std::string_view(bytes).substr(from, std::clamp(to, from, size()) - from);
}
uint32_t Mirror::line(uint32_t place) const { return uint32_t(std::count(bytes.begin(), bytes.begin() + std::min(place, size()), '\n')); }
uint32_t Mirror::start(uint32_t place) const {
    place = std::min(place, size());
    const size_t i = place ? bytes.rfind('\n', place - 1) : bytes.npos;
    return i == bytes.npos ? 0 : uint32_t(i) + 1;
}
uint32_t Mirror::stop(uint32_t place) const { const size_t i = bytes.find('\n', place); return i == bytes.npos ? size() : uint32_t(i); }

// ---- Fonts

/// Each letter by itself: what Blood counts with are the letters' own widths.
static IDWriteTypography *apart() {
    static const Com<IDWriteTypography> t = [] {
        Com<IDWriteTypography> t;
        if (SUCCEEDED(gfx().dwrite->CreateTypography(&t)))
            for (auto tag : {DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_LIGATURES, DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_ALTERNATES, DWRITE_FONT_FEATURE_TAG_KERNING}) t->AddFontFeature({tag, 0});
        return t;
    }();
    return t.Get();
}
static void dress(IDWriteTextLayout *l, uint32_t style, DWRITE_TEXT_RANGE r) {
    if (style & 1) l->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, r);
    if (style & 2) l->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, r);
}
static Com<IDWriteTextLayout> layoutOf(const Face &f, std::wstring_view s) {
    Com<IDWriteTextLayout> l;
    if (!f.format || FAILED(gfx().dwrite->CreateTextLayout(s.data(), UINT32(s.size()), f.format.Get(), 1e6f, 1e6f, &l))) return nullptr;
    if (IDWriteTypography *t = apart()) l->SetTypography(t, {0, UINT32(s.size())});
    text::paintEmoji(l.Get(), s);
    return l;
}
Face faceOf(std::string_view families, float size) {
    Face f;
    f.size = std::max(size, 1.f);
    std::tie(f.name, f.from) = text::family(families, true, f.size);
    static const std::wstring locale = wide(localeTag());
    if (FAILED(gfx().dwrite->CreateTextFormat(f.name.c_str(), f.from.Get(), DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, f.size, locale.c_str(), &f.format))) return f;
    f.format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    f.ascent = f.size * 0.93f; f.descent = f.size * 0.23f;
    Com<IDWriteFontCollection> in = f.from;
    if (!in) gfx().dwrite->GetSystemFontCollection(&in);
    UINT32 at = 0;
    BOOL there = FALSE;
    Com<IDWriteFontFamily> family;
    Com<IDWriteFont> font;
    if (in && SUCCEEDED(in->FindFamilyName(f.name.c_str(), &at, &there)) && there && SUCCEEDED(in->GetFontFamily(at, &family))
        && SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font))) {
        DWRITE_FONT_METRICS m;
        font->GetMetrics(&m);
        const float k = f.size / std::max<float>(m.designUnitsPerEm, 1);
        f.ascent = m.ascent * k; f.descent = m.descent * k;
    }
    std::wstring letters;
    for (wchar_t c = 32; c < 127; c++) letters += c;
    letters += L"\u00E9\u4E2D";
    for (uint32_t style = 0; style < 4; style++) {
        auto l = layoutOf(f, letters);
        DWRITE_CLUSTER_METRICS m[128];
        UINT32 n = 0;
        if (!l) break;
        dress(l.Get(), style, {0, UINT32(letters.size())});
        if (FAILED(l->GetClusterMetrics(m, 128, &n)) || n != letters.size()) continue;
        if (!style) for (UINT32 i = 0; i < n; i++) f.advances[i] = m[i].width;
        const auto [low, high] = std::minmax_element(m, m + 95, [](auto &a, auto &b) { return a.width < b.width; });
        if (high->width - low->width < 0.001f) f.even[style] = m[0].width;
    }
    if (f.advances[0] <= 0) for (float &a : f.advances) a = f.size * 0.6f;
    return f;
}

// ---- The letters of a row

static constexpr uint32_t LONGEST = 1024; // units that are set at once

/// The looks that lie on a piece.
template <class F> void Laid::within(const Piece &p, F each) const {
    auto i = sorted ? std::upper_bound(looks.begin(), looks.end(), p.from, [](uint32_t at, const Look &l) { return at < l.to; }) : looks.begin();
    for (; i != looks.end(); ++i) {
        if (i->from >= p.to) { if (sorted) break; continue; }
        if (i->to > p.from) each(*i, DWRITE_TEXT_RANGE{std::max(i->from, p.from) - p.from, std::min(i->to, p.to) - std::max(i->from, p.from)});
    }
}
Laid::Laid(std::string_view shown, const std::vector<Run> &runs, Faces given, float stops, float x) : bytes(uint32_t(shown.size())), text(wide(shown)), faces(std::move(given)) {
    if (text.size() != shown.size()) {
        map.resize(shown.size() + 1);
        uint32_t n = 0;
        for (size_t i = 0; i < shown.size(); i++) {
            const uint8_t c = uint8_t(shown[i]);
            if (i && (c & 0xC0) == 0x80) { map[i] = map[i - 1]; continue; }
            map[i] = std::min(n, uint32_t(text.size()));
            n += c >= 0xF0 ? 2 : 1;
        }
        map[shown.size()] = uint32_t(text.size());
    }
    const Face &plain = faces->front();
    ascent = plain.ascent; descent = plain.descent;
    for (const Run &r : runs) {
        const Look l{unit(r.at), unit(r.at + r.length), r.colors, r.flags};
        if (l.to <= l.from) continue;
        if (!looks.empty() && l.from < looks.back().to) sorted = false;
        looks.push_back(l);
        ascent = std::max(ascent, face(l).ascent);
        descent = std::max(descent, face(l).descent);
    }
    const uint32_t n = uint32_t(text.size());
    for (uint32_t at = 0; at < n;) {
        const uint32_t tab = uint32_t(std::min<size_t>(text.find(L'\t', at), n));
        while (at < tab) {
            uint32_t to = std::min(tab, at + LONGEST);
            if (to < tab) {
                // Cut at a blank, where no letters belong together.
                const size_t blank = text.rfind(L' ', to);
                if (blank != text.npos && blank > at + LONGEST / 2) to = uint32_t(blank) + 1;
                else if (IS_LOW_SURROGATE(text[to])) to--;
            }
            Piece p{at, to, end, 0, plain.even[0], false, nullptr};
            for (uint32_t i = at; i < to && p.even > 0; i++) if (text[i] < 32 || text[i] > 126) p.even = 0;
            if (p.even > 0) within(p, [&](const Look &l, DWRITE_TEXT_RANGE) { if (std::abs(face(l).even[l.flags & 3] - p.even) > 0.001f) p.even = 0; });
            if (p.even > 0) p.width = p.even * float(to - at);
            else if (IDWriteTextLayout *l = set(p)) { DWRITE_TEXT_METRICS m; if (SUCCEEDED(l->GetMetrics(&m))) p.width = m.widthIncludingTrailingWhitespace; }
            end += p.width;
            pieces.push_back(std::move(p));
            at = to;
        }
        if (tab < n) {
            const float next = stops > 0 ? (std::floor((x + end) / stops + 0.001f) + 1) * stops - x : end + plain.space();
            pieces.push_back({tab, tab + 1, end, next - end, 0, true, nullptr});
            end = next;
            at = tab + 1;
        }
    }
}
IDWriteTextLayout *Laid::set(Piece &p) {
    if (p.layout || p.tab) return p.layout.Get();
    p.layout = layoutOf(faces->front(), std::wstring_view(text).substr(p.from, p.to - p.from));
    if (!p.layout) return nullptr;
    // A letter from another font does not move the others.
    p.layout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, ascent + descent, ascent);
    within(p, [&](const Look &l, DWRITE_TEXT_RANGE r) {
        if (l.flags >> 8) {
            const Face &f = face(l);
            p.layout->SetFontCollection(f.from.Get(), r);
            p.layout->SetFontFamilyName(f.name.c_str(), r);
            p.layout->SetFontSize(f.size, r);
        }
        dress(p.layout.Get(), l.flags, r);
    });
    return p.layout.Get();
}
uint32_t Laid::byte(uint32_t unit) const { return map.empty() ? std::min(unit, bytes) : uint32_t(std::lower_bound(map.begin(), map.end(), unit) - map.begin()); }
size_t Laid::pieceOf(uint32_t unit) const { return size_t(std::upper_bound(pieces.begin(), pieces.end(), unit, [](uint32_t at, const Piece &p) { return at < p.from; }) - pieces.begin()); }
float Laid::x(uint32_t unit) {
    const size_t i = pieceOf(unit);
    if (!i) return 0;
    Piece &p = pieces[i - 1];
    if (unit >= p.to) return i == pieces.size() ? end : pieces[i].x;
    if (p.tab) return p.x;
    if (p.even > 0) return p.x + p.even * float(unit - p.from);
    FLOAT x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS m;
    IDWriteTextLayout *l = set(p);
    return l && SUCCEEDED(l->HitTestTextPosition(unit - p.from, FALSE, &x, &y, &m)) ? p.x + x : p.x;
}
uint32_t Laid::hit(float x) {
    auto i = std::upper_bound(pieces.begin(), pieces.end(), x, [](float at, const Piece &p) { return at < p.x + p.width; });
    if (i == pieces.end()) return uint32_t(text.size());
    Piece &p = *i;
    if (x <= p.x) return p.from;
    if (p.tab) return x < p.x + p.width / 2 ? p.from : p.to;
    if (p.even > 0) return std::min(p.from + uint32_t(std::lround((x - p.x) / p.even)), p.to);
    BOOL after = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m;
    IDWriteTextLayout *l = set(p);
    return l && SUCCEEDED(l->HitTestPoint(x - p.x, 1, &after, &inside, &m)) ? std::min(p.from + m.textPosition + (after ? m.length : 0), p.to) : p.from;
}
void Laid::draw(ID2D1DeviceContext *dc, Point o, float base, float from, float to, const std::function<ID2D1Brush *(uint32_t)> &ink, uint32_t epoch, ID2D1Brush *all) {
    for (auto i = std::upper_bound(pieces.begin(), pieces.end(), from, [](float at, const Piece &p) { return at < p.x + p.width; }); i != pieces.end() && i->x <= to; ++i) {
        Piece &p = *i;
        IDWriteTextLayout *l = set(p);
        if (!l) continue;
        const DWRITE_TEXT_RANGE whole{0, p.to - p.from};
        if (all) { l->SetDrawingEffect(nullptr, whole); p.inked = 0; }
        else if (p.inked != epoch) {
            if (p.inked) l->SetDrawingEffect(nullptr, whole);
            within(p, [&](const Look &k, DWRITE_TEXT_RANGE r) { if (k.colors & 0xFFFF) l->SetDrawingEffect(ink(k.colors & 0xFFFF), r); });
            p.inked = epoch;
        }
        if (ID2D1Brush *b = all ? all : ink(0)) dc->DrawTextLayout({o.x + p.x, base - ascent}, l, b, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
}

// ---- Labels and ghosts among the bytes

uint32_t Row::shown(uint32_t place) const {
    int64_t by = 0;
    for (const Insert &k : inserts) {
        if (place <= k.place) break;
        if (place < k.place + k.stands) return k.at;
        by += int64_t(k.length) - k.stands;
    }
    return uint32_t(std::clamp<int64_t>(place + by, 0, laid->bytes));
}
uint32_t Row::place(uint32_t shown) const {
    int64_t by = 0;
    for (const Insert &k : inserts) {
        if (shown <= k.at) break;
        if (shown < k.at + k.length) return k.place + (shown - k.at < k.length / 2 ? 0 : k.stands);
        by += int64_t(k.length) - k.stands;
    }
    return uint32_t(std::clamp<int64_t>(shown - by, 0, length));
}
}
