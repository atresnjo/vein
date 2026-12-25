// The rows of a terminal. It follows host/shared/term.blood: every character starts at its own cell, whatever its font thinks, and
// what a font has another width for is put in the middle of its cells.
#include "rows.h"
#include "../text/layout.h"
#include <dwrite_3.h>
#include <algorithm>
#include <cmath>
#pragma comment(lib, "dwrite.lib")

namespace vein::term {

// ---- The font

bool Faces::make(std::string_view wanted, float points, float dots) {
    if (*this && wanted == families && points == size && dots == scale) return true;
    families = wanted; size = points; scale = dots;
    IDWriteFactory *dwrite = gfx().dwrite;
    auto [family, from] = text::family(wanted, true, points);
    name = family;
    Com<IDWriteFontCollection> all = from;
    if (!all) dwrite->GetSystemFontCollection(&all);
    UINT32 index = 0;
    BOOL there = FALSE;
    Com<IDWriteFontFamily> its;
    if (!all || FAILED(all->FindFamilyName(family.c_str(), &index, &there)) || FAILED(all->GetFontFamily(there ? index : 0, &its))) return bool(*this);
    static uint32_t count = 0;
    made = ++count;
    uint32_t letters[95];
    for (uint32_t i = 0; i < 95; i++) letters[i] = ' ' + i;
    for (int i = 0; i < 4; i++) {
        const auto weight = i & 1 ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
        const auto style = i & 2 ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
        Com<IDWriteFont> font;
        Com<IDWriteFontFace> face;
        // What the family lacks DirectWrite makes from what it has.
        if (SUCCEEDED(its->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, style, &font)) && SUCCEEDED(font->CreateFontFace(&face))) faces[i] = face;
        else if (i) faces[i] = faces[0];
        if (!faces[i]) return false;
        faces[i]->GetGlyphIndices(letters, 95, glyphs[i]);
        formats[i].Reset();
        dwrite->CreateTextFormat(family.c_str(), from.Get(), weight, style, DWRITE_FONT_STRETCH_NORMAL, points, L"", &formats[i]);
        if (formats[i]) formats[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (!plain && SUCCEEDED(dwrite->CreateTypography(&plain)))
        for (auto tag : {DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_LIGATURES, DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_ALTERNATES}) plain->AddFontFeature({tag, 0});
    DWRITE_FONT_METRICS m{};
    DWRITE_GLYPH_METRICS em{};
    faces[0]->GetMetrics(&m);
    faces[0]->GetDesignGlyphMetrics(&glyphs[0]['M' - ' '], 1, &em);
    const float unit = points / float(m.designUnitsPerEm ? m.designUnitsPerEm : 2048);
    ascent = m.ascent * unit; descent = m.descent * unit; middle = m.xHeight * unit / 2;
    // In whole pixels, so that lines drawn with letters meet and every letter looks the same in every column.
    cell = std::max(std::round(em.advanceWidth * unit * dots), 1.f) / dots;
    return true;
}
Com<IDWriteTextLayout> line(const Faces &f, const std::wstring &s, uint32_t face) {
    Com<IDWriteTextLayout> l;
    if (!f.formats[face] || FAILED(gfx().dwrite->CreateTextLayout(s.data(), UINT32(s.size()), f.formats[face].Get(), 0, 0, &l))) return nullptr;
    if (f.plain) l->SetTypography(f.plain.Get(), {0, UINT32(s.size())});
    text::paintEmoji(l.Get(), s);
    return l;
}

// ---- Its bytes

Row::Row(std::string b) : body(std::move(b)) {
    const auto *from = reinterpret_cast<const uint8_t *>(body.data());
    Reader r{from, from + body.size()};
    uint32_t n = r.u32();
    if (body.size() < 4 || n > (body.size() - 4) / sizeof(Cells)) n = 0;
    runs.resize(n);
    if (n) memcpy(runs.data(), r.at, n * sizeof(Cells));
    r.at += n * sizeof(Cells);
    text = wide(r.str());
    if (r.flag()) return;
    n = r.u32();
    if (r.at > r.end || n > size_t(r.end - r.at)) return;
    units.assign(r.at, r.at + n);
}
uint32_t Row::unitsAt(uint32_t col) const {
    const uint32_t all = uint32_t(text.size());
    if (units.empty()) return std::min(col, all);
    uint32_t n = 0, x = 0;
    for (size_t i = 0; i < units.size() && x < col; i++) { n += units[i] >> 1; x += 1 + (units[i] & 1); }
    return std::min(n, all);
}
uint32_t Row::colAt(uint32_t unit) const {
    if (units.empty()) return std::min(unit, uint32_t(text.size()));
    uint32_t n = 0, x = 0;
    for (uint8_t u : units) { n += u >> 1; if (n > unit) break; x += 1 + (u & 1); }
    return x;
}
uint32_t Row::wideAt(uint32_t col) const {
    uint32_t x = 0;
    for (uint8_t u : units) {
        const uint32_t w = 1 + (u & 1);
        if (x == col) return w;
        if ((x += w) > col) break;
    }
    return 1;
}

// ---- Its letters

static uint32_t faceOf(uint32_t style) { return (style & BOLD ? 1 : 0) | (style & ITALIC ? 2 : 0); }

const std::vector<Ink> &Row::inks(const Faces &f) {
    if (drawnFor == f.made) return drawn;
    drawnFor = f.made;
    drawn.clear();
    for (uint32_t i = 0; i < runs.size(); i++) {
        if (runs[i].style & HIDDEN) continue;
        if (units.empty()) ascii(f, i); else letters(f, i);
    }
    return drawn;
}
void Row::ascii(const Faces &f, uint32_t run) {
    const Cells &c = runs[run];
    const uint32_t end = uint32_t(std::min<uint64_t>(uint64_t(c.at) + c.count, text.size()));
    if (end <= c.at) return;
    const uint32_t face = faceOf(c.style);
    Ink i;
    i.run = run; i.face = f.faces[face]; i.size = f.size; i.x = float(c.at) * f.cell;
    bool any = false;
    for (uint32_t k = c.at; k < end; k++) {
        const wchar_t ch = text[k];
        const bool shows = ch > ' ' && ch <= '~';
        any = any || shows;
        i.glyphs.push_back(f.glyphs[face][shows ? ch - ' ' : 0]);
    }
    if (!any) return;
    i.steps.assign(i.glyphs.size(), f.cell);
    drawn.push_back(std::move(i));
}

/// Takes the glyphs of a layout, each set of letters to its own cells.
class Setter final : public IDWriteTextRenderer {
public:
    const Faces &f;
    const std::wstring &text;             // of the stretch
    const std::vector<uint32_t> &cols, &wides; // for each of its units
    uint32_t run, face;
    std::vector<Ink> &out;
    Setter(const Faces &f, const std::wstring &text, const std::vector<uint32_t> &cols, const std::vector<uint32_t> &wides, uint32_t run, uint32_t face, std::vector<Ink> &out)
        : f(f), text(text), cols(cols), wides(wides), run(run), face(face), out(out) {}

    // It lives on the stack, for one call.
    STDMETHODIMP QueryInterface(REFIID id, void **p) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IDWritePixelSnapping) && id != __uuidof(IDWriteTextRenderer)) { *p = nullptr; return E_NOINTERFACE; }
        *p = static_cast<IDWriteTextRenderer *>(this);
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP IsPixelSnappingDisabled(void *, BOOL *off) noexcept override { *off = TRUE; return S_OK; }
    STDMETHODIMP GetCurrentTransform(void *, DWRITE_MATRIX *m) noexcept override { *m = {1, 0, 0, 1, 0, 0}; return S_OK; }
    STDMETHODIMP GetPixelsPerDip(void *, FLOAT *n) noexcept override { *n = f.scale; return S_OK; }
    STDMETHODIMP DrawUnderline(void *, FLOAT, FLOAT, const DWRITE_UNDERLINE *, IUnknown *) noexcept override { return S_OK; }
    STDMETHODIMP DrawStrikethrough(void *, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH *, IUnknown *) noexcept override { return S_OK; }
    STDMETHODIMP DrawInlineObject(void *, FLOAT, FLOAT, IDWriteInlineObject *, BOOL, BOOL, IUnknown *) noexcept override { return S_OK; }
    STDMETHODIMP DrawGlyphRun(void *, FLOAT, FLOAT, DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN *g, const DWRITE_GLYPH_RUN_DESCRIPTION *about, IUnknown *) noexcept override {
        if (!g->glyphCount || !about || !about->clusterMap || !about->stringLength || about->textPosition + about->stringLength > cols.size()) return S_OK;
        const bool back = g->bidiLevel & 1; // it runs from the right, which the cells do not
        Com<IDWriteFontFace2> two;
        const bool color = SUCCEEDED(g->fontFace->QueryInterface(IID_PPV_ARGS(&two))) && two->IsColorFont();
        Ink ink;
        ink.run = run; ink.face = g->fontFace; ink.size = g->fontEmSize;
        const uint32_t base = about->textPosition, n = about->stringLength;
        for (uint32_t a = 0; a < n;) {
            // All that belongs to one cell, which may be several clusters: a letter and the marks a font has no place for.
            const uint32_t col = cols[base + a];
            uint32_t b = a + 1;
            while (b < n && (cols[base + b] == col || about->clusterMap[b] == about->clusterMap[a])) b++;
            const uint32_t first = about->clusterMap[a], last = b < n ? std::min<uint32_t>(about->clusterMap[b], g->glyphCount) : g->glyphCount;
            float width = 0;
            for (uint32_t i = first; i < last; i++) width += g->glyphAdvances ? g->glyphAdvances[i] : 0;
            const float room = float(wides[base + a]) * f.cell, spare = room - width, left = float(col) * f.cell + (std::abs(spare) > 0.01f ? spare / 2 : 0);
            if (color) {
                Ink one;
                one.run = run;
                one.layout = line(f, text.substr(base + a, b - a), face);
                DWRITE_LINE_METRICS m{};
                UINT32 lines = 0;
                if (one.layout) {
                    one.layout->GetLineMetrics(&m, 1, &lines);
                    one.x = left;
                    one.up = m.baseline;
                    out.push_back(std::move(one));
                }
            } else {
                float x = back ? left + width : left;
                for (uint32_t i = first; i < last; i++) {
                    const float step = g->glyphAdvances ? g->glyphAdvances[i] : 0;
                    if (back) x -= step;
                    const DWRITE_GLYPH_OFFSET o = g->glyphOffsets ? g->glyphOffsets[i] : DWRITE_GLYPH_OFFSET{};
                    ink.glyphs.push_back(g->glyphIndices[i]);
                    ink.moved.push_back({x + (back ? -o.advanceOffset : o.advanceOffset), o.ascenderOffset});
                    if (!back) x += step;
                }
            }
            a = b;
        }
        ink.steps.assign(ink.glyphs.size(), 0);
        if (!ink.glyphs.empty()) out.push_back(std::move(ink));
        return S_OK;
    }
};
void Row::letters(const Faces &f, uint32_t run) {
    const Cells &c = runs[run];
    const uint32_t stop = c.at + c.count, from = unitsAt(c.at), to = unitsAt(stop);
    if (to <= from) return;
    // For each unit its column and how many cells.
    std::vector<uint32_t> cols(to - from, c.at), wides(to - from, 1);
    uint32_t x = 0, k = 0;
    for (size_t i = 0; i < units.size() && x < stop; i++) {
        const uint32_t w = 1 + (units[i] & 1);
        if (x >= c.at) for (int u = units[i] >> 1; u > 0 && k < cols.size(); u--, k++) { cols[k] = x; wides[k] = w; }
        x += w;
    }
    const std::wstring part = text.substr(from, to - from);
    if (part.find_first_not_of(L' ') == part.npos) return;
    const uint32_t face = faceOf(c.style);
    if (auto l = line(f, part, face)) { Setter s(f, part, cols, wides, run, face, drawn); l->Draw(nullptr, &s, 0, 0); }
}
void draw(Draw &d, const Ink &i, Point at, ID2D1Brush *b) {
    if (i.layout) { d.dc->DrawTextLayout({at.x + i.x, at.y - i.up}, i.layout.Get(), b, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT); return; }
    const DWRITE_GLYPH_RUN g{i.face.Get(), i.size, UINT32(i.glyphs.size()), i.glyphs.data(), i.steps.data(), i.moved.empty() ? nullptr : i.moved.data(), FALSE, 0};
    d.dc->DrawGlyphRun({at.x + i.x, at.y}, &g, b, DWRITE_MEASURING_MODE_NATURAL);
}

// ---- Colors

/// What programs make up, as 0xRRGGBB.
static uint32_t rgbOf(uint32_t packed) {
    if (packed >> 24 != 1) return packed & 0xFFFFFF;
    auto level = [](uint32_t x) { return x ? 55 + 40 * x : 0; };
    const uint32_t n = packed & 0xFF, v = n - 16;
    return n >= 232 ? (8 + 10 * (n - 232)) * 0x010101 : level(v / 36) << 16 | level(v / 6 % 6) << 8 | level(v % 6);
}
static bool isOwn(uint32_t packed, uint32_t &own) {
    const uint32_t kind = packed >> 24, n = packed & 0xFF;
    if (kind == 1 && n < 16) own = ANSI + n; else if (kind) return false;
    return true;
}
std::optional<D2D1_COLOR_F> shade(uint32_t packed, uint32_t own, const VeinColor (&colors)[20]) {
    if (!isOwn(packed, own)) return D2D1::ColorF(rgbOf(packed));
    if (clear(colors[own])) return {};
    return color(colors[own]);
}
VeinColor named(uint32_t packed, uint32_t own, const VeinColor (&colors)[20]) {
    if (isOwn(packed, own)) return colors[own];
    const uint32_t c = 0xFF000000 | rgbOf(packed);
    return {c, c};
}

}
