// Words in SVG, set by DirectWrite and drawn as outlines.
#include "svg.h"
#include <dwrite_2.h>
#pragma comment(lib, "dwrite.lib")

namespace vein::pics::svg {

namespace {
/// Outlines into a path, moved.
class Outline final : public IDWriteGeometrySink {
public:
    Outline(Path &to, P by) : to(to), by(by) {}
    STDMETHODIMP QueryInterface(REFIID id, void **out) noexcept override {
        if (id != __uuidof(IUnknown) && id != __uuidof(ID2D1SimplifiedGeometrySink)) { *out = nullptr; return E_NOINTERFACE; }
        *out = this;
        return S_OK;
    }
    // It lives on the stack.
    STDMETHODIMP_(ULONG) AddRef() noexcept override { return 1; }
    STDMETHODIMP_(ULONG) Release() noexcept override { return 1; }
    STDMETHODIMP_(void) SetFillMode(D2D1_FILL_MODE) noexcept override {}
    STDMETHODIMP_(void) SetSegmentFlags(D2D1_PATH_SEGMENT) noexcept override {}
    STDMETHODIMP_(void) BeginFigure(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN) noexcept override { to.move(at(p)); }
    STDMETHODIMP_(void) AddLines(const D2D1_POINT_2F *p, UINT32 n) noexcept override { for (UINT32 i = 0; i < n; i++) to.line(at(p[i])); }
    STDMETHODIMP_(void) AddBeziers(const D2D1_BEZIER_SEGMENT *b, UINT32 n) noexcept override { for (UINT32 i = 0; i < n; i++) to.curve(at(b[i].point1), at(b[i].point2), at(b[i].point3)); }
    STDMETHODIMP_(void) EndFigure(D2D1_FIGURE_END) noexcept override { to.close(); }
    STDMETHODIMP Close() noexcept override { return S_OK; }
private:
    Path &to;
    P by;
    P at(D2D1_POINT_2F p) const { return {p.x + by.x, p.y + by.y}; }
};
void outline(const DWRITE_GLYPH_RUN &r, P at, Path &to) {
    Outline o(to, at);
    if (r.fontFace) r.fontFace->GetGlyphRunOutline(r.fontEmSize, r.glyphIndices, r.glyphAdvances, r.glyphOffsets, r.glyphCount, r.isSideways, r.bidiLevel & 1, &o);
}

/// Takes the glyphs of a layout.
class Taker final : public IDWriteTextRenderer {
public:
    Taker(Set &to, double line) : to(to), line(line) {}
    STDMETHODIMP QueryInterface(REFIID id, void **out) noexcept override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IDWritePixelSnapping) && id != __uuidof(IDWriteTextRenderer)) { *out = nullptr; return E_NOINTERFACE; }
        *out = this;
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() noexcept override { return 1; }
    STDMETHODIMP_(ULONG) Release() noexcept override { return 1; }
    STDMETHODIMP IsPixelSnappingDisabled(void *, BOOL *off) noexcept override { *off = TRUE; return S_OK; }
    STDMETHODIMP GetCurrentTransform(void *, DWRITE_MATRIX *m) noexcept override { *m = {1, 0, 0, 1, 0, 0}; return S_OK; }
    STDMETHODIMP GetPixelsPerDip(void *, FLOAT *n) noexcept override { *n = 1; return S_OK; }
    STDMETHODIMP DrawGlyphRun(void *, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE mode, const DWRITE_GLYPH_RUN *run, const DWRITE_GLYPH_RUN_DESCRIPTION *words, IUnknown *) noexcept override {
        Com<IDWriteFactory2> f;
        Com<IDWriteColorGlyphRunEnumerator> layers;
        gfx().dwrite->QueryInterface(IID_PPV_ARGS(&f));
        if (!f || FAILED(f->TranslateColorGlyphRun(x, y, run, words, mode, nullptr, 0, &layers))) { outline(*run, {x, y - line}, to.path); return S_OK; }
        for (BOOL more = FALSE; SUCCEEDED(layers->MoveNext(&more)) && more;) {
            const DWRITE_COLOR_GLYPH_RUN *c = nullptr;
            if (FAILED(layers->GetCurrentRun(&c))) break;
            Set::Layer l{{}, {c->runColor.r, c->runColor.g, c->runColor.b, c->runColor.a}, c->paletteIndex == 0xffff};
            outline(c->glyphRun, {c->baselineOriginX, c->baselineOriginY - line}, l.path);
            to.colored.push_back(std::move(l));
        }
        return S_OK;
    }
    STDMETHODIMP DrawUnderline(void *, FLOAT, FLOAT, const DWRITE_UNDERLINE *, IUnknown *) noexcept override { return S_OK; }
    STDMETHODIMP DrawStrikethrough(void *, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH *, IUnknown *) noexcept override { return S_OK; }
    STDMETHODIMP DrawInlineObject(void *, FLOAT, FLOAT, IDWriteInlineObject *, BOOL, BOOL, IUnknown *) noexcept override { return S_OK; }
private:
    Set &to;
    double line;
};
}

Font fontOf(const Look &s) {
    Font out;
    IDWriteFactory *f = gfx().dwrite;
    Com<IDWriteFontCollection> all;
    if (FAILED(f->GetSystemFontCollection(&all))) return out;
    std::wstring name;
    UINT32 index = 0;
    int weight = std::clamp(s.weight, 1, 999);
    auto there = [&](const std::wstring &n) { BOOL yes = FALSE; return !n.empty() && SUCCEEDED(all->FindFamilyName(n.c_str(), &index, &yes)) && yes; };
    for (size_t at = 0; at < s.family.size() && name.empty();) {
        const size_t to = std::min(s.family.find(',', at), s.family.size());
        Text one = trim(s.family.substr(at, to - at));
        at = to + 1;
        while (!one.empty() && (one.front() == '"' || one.front() == '\'')) one.remove_prefix(1);
        while (!one.empty() && (one.back() == '"' || one.back() == '\'')) one.remove_suffix(1);
        if (one.empty() || one == "sans-serif" || one == "system-ui" || one == "ui-sans-serif" || starts(one, "-apple")) break;
        // What other systems have, by what stands for it here.
        static const std::pair<Text, const wchar_t *> instead[] = {{"serif", L"Times New Roman"}, {"ui-serif", L"Times New Roman"}, {"times", L"Times New Roman"}, {"monospace", L"Consolas"}, {"ui-monospace", L"Consolas"},
            {"menlo", L"Consolas"}, {"monaco", L"Consolas"}, {"courier", L"Courier New"}, {"helvetica", L"Arial"}, {"helvetica neue", L"Arial"}, {"cursive", L"Comic Sans MS"}, {"emoji", L"Segoe UI Emoji"}};
        const std::wstring own = wide(one);
        if (there(own)) { name = own; break; }
        // The name of one font of a family, such as `Helvetica-Bold`.
        std::string family = sys::lower(one);
        if (const size_t dash = family.find('-'); dash != family.npos) {
            const std::string face = family.substr(dash + 1);
            family.resize(dash);
            if (face.find("bold") != face.npos) weight = 700;
            if (family == "arial" || there(wide(family))) { name = wide(family); break; }
        }
        for (auto &[from, to] : instead) if (family == from && there(to)) { name = to; break; }
    }
    if (name.empty()) { name = L"Segoe UI"; there(name); }
    const auto slant = s.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
    const float size = float(std::clamp(s.size, 0.01, 20000.0));
    if (FAILED(f->CreateTextFormat(name.c_str(), nullptr, DWRITE_FONT_WEIGHT(weight), slant, DWRITE_FONT_STRETCH_NORMAL, size, L"", &out.format))) return out;
    out.format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    Com<IDWriteFontFamily> family;
    Com<IDWriteFont> font;
    if (there(name) && SUCCEEDED(all->GetFontFamily(index, &family)) && SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT(weight), DWRITE_FONT_STRETCH_NORMAL, slant, &font))) {
        DWRITE_FONT_METRICS m;
        font->GetMetrics(&m);
        const double k = s.size / std::max<UINT16>(m.designUnitsPerEm, 1);
        out.up = m.ascent * k; out.down = m.descent * k; out.x = m.xHeight * k;
    }
    return out;
}

Set setWords(const std::wstring &words, const Look &s, const Font &f) {
    Set out;
    Com<IDWriteTextLayout> l;
    if (!f.format || FAILED(gfx().dwrite->CreateTextLayout(words.data(), UINT32(words.size()), f.format.Get(), 1e6f, 1e6f, &l))) return out;
    if (Com<IDWriteTextLayout1> one; s.spacing != 0 && SUCCEEDED(l.As(&one))) one->SetCharacterSpacing(0, float(s.spacing), 0, {0, UINT32(words.size())});
    DWRITE_LINE_METRICS line{};
    UINT32 n = 0;
    l->GetLineMetrics(&line, 1, &n);
    DWRITE_TEXT_METRICS m{};
    l->GetMetrics(&m);
    out.advance = m.widthIncludingTrailingWhitespace;
    Taker t(out, line.baseline);
    l->Draw(nullptr, &t, 0, 0);
    return out;
}
}
