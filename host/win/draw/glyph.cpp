// Single glyphs of a font, for formulas: by their character, or by the name the font gives them, which DirectWrite does not
// tell. Fonts keep names in the table `post`, or with outlines of PostScript in `CFF `.
#include "draw.h"
#include "../text/layout.h"
#include <map>

namespace vein::art {

namespace {
/// Numbers of a font's table, the high byte first. Reading outside of it gives zeros.
struct Table {
    const uint8_t *at = nullptr;
    size_t size = 0;
    uint32_t n(size_t from, uint32_t bytes) const { uint32_t v = 0; for (uint32_t i = 0; i < bytes; i++) v = v << 8 | (from + i < size ? at[from + i] : 0); return v; }
    std::string words(size_t from, size_t length) const { return from + length <= size ? std::string(reinterpret_cast<const char *>(at) + from, length) : std::string(); }
};
/// A list of things of any length in a CFF font.
struct Index {
    const Table &t;
    uint32_t count, wide = 1;
    size_t offsets, end;
    Index(const Table &t, size_t from) : t(t), count(t.n(from, 2)), offsets(from + 3), end(from + 2) {
        if (!count) return;
        wide = std::clamp(t.n(from + 2, 1), 1u, 4u);
        end = place(count);
    }
    size_t place(uint32_t i) const { return offsets + size_t(count + 1) * wide - 1 + t.n(offsets + size_t(i) * wide, wide); }
};
using Names = std::unordered_map<std::string, uint16_t>;

void namesOfPost(const Table &t, Names &names) {
    if (t.n(0, 4) != 0x00020000) return;
    const uint32_t count = t.n(32, 2);
    std::vector<std::string> own;
    for (size_t at = 34 + size_t(count) * 2; at < t.size;) { const uint32_t n = t.n(at, 1); own.push_back(t.words(at + 1, n)); at += n + 1; }
    // The first 258 are the Mac's, all of characters.
    for (uint32_t g = 0; g < count; g++) if (const uint32_t k = t.n(34 + size_t(g) * 2, 2); k >= 258 && k - 258 < own.size()) names.emplace(own[k - 258], uint16_t(g));
}
void namesOfCff(const Table &t, uint32_t glyphs, Names &names) {
    const Index fonts(t, t.n(2, 1)), tops(t, fonts.end), words(t, tops.end);
    if (!tops.count) return;
    // Where the charset is, among operands and operators of the first font.
    size_t charset = 0, at = tops.place(0);
    const size_t end = tops.place(1);
    int32_t last = 0;
    while (at < end) {
        const uint32_t b = t.n(at++, 1);
        if (b <= 21) { if (b == 12) at++; else if (b == 15) charset = size_t(std::max(last, 0)); }
        else if (b == 28) { last = int16_t(t.n(at, 2)); at += 2; }
        else if (b == 29) { last = int32_t(t.n(at, 4)); at += 4; }
        else if (b == 30) { while (at < end && (t.n(at, 1) & 15) != 15) at++; at++; }
        else if (b >= 32 && b <= 246) last = int32_t(b) - 139;
        else if (b >= 247 && b <= 250) last = (int32_t(b) - 247) * 256 + int32_t(t.n(at++, 1)) + 108;
        else if (b >= 251 && b <= 254) last = -(int32_t(b) - 251) * 256 - int32_t(t.n(at++, 1)) - 108;
    }
    if (charset < 3) return; // one of the three every font has, all of characters
    const uint32_t how = t.n(charset, 1);
    at = charset + 1;
    // The first 391 names are every font's own.
    auto note = [&](uint32_t g, uint32_t sid) { if (sid >= 391 && sid - 391 < words.count) { const size_t a = words.place(sid - 391), b = words.place(sid - 390); if (b > a) names.emplace(t.words(a, b - a), uint16_t(g)); } };
    for (uint32_t g = 1; g < glyphs && at < t.size;) {
        const uint32_t sid = t.n(at, 2);
        at += 2;
        uint32_t more = 0;
        if (how == 1) more = t.n(at++, 1); else if (how == 2) { more = t.n(at, 2); at += 2; }
        for (uint32_t i = 0; i <= more && g < glyphs; i++) note(g++, sid + i);
    }
}
struct Face {
    Com<IDWriteFontFace> face;
    bool there = false; // the family asked for, and not another in its place
    bool read = false;
    Names names;
    uint16_t named(const std::string &name) {
        if (!read) {
            read = true;
            auto table = [&](uint32_t tag, const std::function<void(const Table &)> &use) {
                const void *bits = nullptr;
                UINT32 size = 0;
                void *held = nullptr;
                BOOL has = FALSE;
                if (FAILED(face->TryGetFontTable(tag, &bits, &size, &held, &has)) || !has) return;
                use({static_cast<const uint8_t *>(bits), size});
                face->ReleaseFontTable(held);
            };
            table(DWRITE_MAKE_OPENTYPE_TAG('p', 'o', 's', 't'), [&](const Table &t) { namesOfPost(t, names); });
            if (names.empty()) table(DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', ' '), [&](const Table &t) { namesOfCff(t, face->GetGlyphCount(), names); });
        }
        auto i = names.find(name);
        return i == names.end() ? uint16_t(0) : i->second;
    }
};
Face &faceOf(std::string_view family, float size) {
    static auto &all = *new std::map<std::pair<std::string, std::wstring>, Face>;
    auto [name, collection] = text::family(family, false, size);
    Face &f = all[{std::string(family), name}];
    if (f.face) return f;
    Com<IDWriteFontCollection> from = collection;
    Com<IDWriteFontFamily> fonts;
    Com<IDWriteFont> font;
    UINT32 at = 0;
    BOOL has = FALSE;
    if (!from) gfx().dwrite->GetSystemFontCollection(&from);
    if (from && SUCCEEDED(from->FindFamilyName(name.c_str(), &at, &has)) && has && SUCCEEDED(from->GetFontFamily(at, &fonts))
        && SUCCEEDED(fonts->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font))) font->CreateFontFace(&f.face);
    f.there = CompareStringOrdinal(name.c_str(), -1, wide(family).c_str(), -1, TRUE) == CSTR_EQUAL;
    return f;
}
}

void drawGlyph(ID2D1DeviceContext *dc, std::string_view family, std::string_view name, float size, Point p, D2D1_COLOR_F ink) {
    if (family.empty() || name.empty() || !(size > 0) || ink.a <= 0) return;
    Face &f = faceOf(family, size);
    if (!f.face) return;
    const std::wstring w = wide(name);
    const bool pair = w.size() == 2 && IS_HIGH_SURROGATE(w[0]) && IS_LOW_SURROGATE(w[1]);
    uint16_t glyph = 0;
    if (w.size() == 1 || pair) {
        const UINT32 one = pair ? 0x10000 + ((UINT32(w[0]) - 0xD800) << 10) + (UINT32(w[1]) - 0xDC00) : w[0];
        f.face->GetGlyphIndices(&one, 1, &glyph);
        if (!glyph) {
            // The system's, for a character the family lacks.
            text::Words words;
            words.text = w; words.size = size; words.lines = 1;
            words.style.family = std::string(family);
            const text::Page page = text::set(words, 1e4f, -1);
            if (page.layout) dc->DrawTextLayout({p.x, p.y - page.baseline()}, page.layout.Get(), brush(ink), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            return;
        }
    } else glyph = f.named(std::string(name));
    if (!glyph) {
        if (!f.there) notYet("the glyphs of " + std::string(family) + ", which is not in Windows: put the font in the app's folder `fonts`");
        return;
    }
    const FLOAT advance = 0;
    const DWRITE_GLYPH_RUN run{f.face.Get(), size, 1, &glyph, &advance, nullptr, FALSE, 0};
    dc->DrawGlyphRun(at(p), &run, brush(ink), DWRITE_MEASURING_MODE_NATURAL);
}
}
