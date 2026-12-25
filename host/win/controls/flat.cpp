// The C++ side of blood.h.
#include "blood.h"
#include "../core/core.h"
#include "../picture/picture.h"
#include "../text/layout.h"
#include <map>

using namespace vein;

namespace {
/// Something of C++ that Blood holds.
template <class T> struct Kept final : IUnknown {
    explicit Kept(T v) : value(std::move(v)) {}
    T value;
    ULONG count = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) ? this : nullptr;
        if (!*o) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
};
VeinColor same(uint32_t c) { return c >> 24 ? VeinColor{c, c} : VeinColor{0, 0}; }
D2D1_COLOR_F ink(uint32_t c) { return {(c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f, (c >> 24) / 255.f}; }
}

namespace vein {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

IUnknown *VeinCtlPage(const char *s, uint64_t n, const char *family, uint64_t familyLength, float size, uint32_t weight, uint32_t align, uint32_t lines, bool digits, float width, plain::Size *takes) {
    text::Words w;
    w.text = wide({s, n});
    w.size = size * textScale();
    w.weight = weight;
    w.align = align;
    w.lines = lines;
    w.style.family = std::string(family, familyLength);
    if (digits) w.style.flags |= text::T_TABULAR;
    auto *page = new Kept<text::Page>(text::set(w, width, -1));
    *takes = n ? plain::of(page->value.used()) : plain::Size{};
    return page;
}
void VeinCtlPageDraw(IUnknown *page, Draw *d, plain::Point at, uint32_t argb) { static_cast<Kept<text::Page> *>(page)->value.draw(*d, at, same(argb)); }
IDWriteTextFormat *VeinCtlGlyphs(float size) {
    static std::map<float, Com<IDWriteTextFormat>> all;
    auto &f = all[size];
    if (f) return f.Get();
    static const auto font = text::family("Segoe Fluent Icons, Segoe MDL2 Assets", false, 16);
    if (FAILED(gfx().dwrite->CreateTextFormat(font.first.c_str(), font.second.Get(), DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f))) return nullptr;
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return f.Get();
}
bool VeinCtlHasSymbol(const char *name, uint64_t n) { return pics::hasSymbol({name, n}); }
plain::Size VeinCtlSymbolSize(const char *name, uint64_t n, float size, uint32_t weight) { return plain::of(pics::symbolSize({name, n}, size, weight)); }
void VeinCtlDrawSymbol(Draw *d, const char *name, uint64_t n, const Rect *box, float size, uint32_t weight, uint32_t argb, bool mirrored) { pics::drawSymbol(*d, {name, n}, *box, size, weight, ink(argb), mirrored); }

bool VeinCtlOnPaper() { return onPaper(); }
ID2D1LinearGradientBrush *VeinCtlShine(uint32_t strong, uint32_t weak) {
    const D2D1_GRADIENT_STOP stops[] = {{0.33f, ink(strong)}, {1, ink(weak)}};
    Com<ID2D1GradientStopCollection> c;
    Com<ID2D1LinearGradientBrush> b;
    const D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES along{{0, 0}, {0, 3}};
    if (SUCCEEDED(gfx().dc->CreateGradientStopCollection(stops, 2, &c))) gfx().dc->CreateLinearGradientBrush(along, c.Get(), &b);
    return b.Detach();
}

void VeinCtlChanged(Node *n) { access::changed(n); }
void VeinCtlFocusMoved(Node *n) { access::focusMoved(n); }
void VeinCtlHighlighted(Node *n, uint32_t part) { access::highlighted(n, part); }
bool VeinCtlAsked() { return access::asked(); }
}
#pragma clang diagnostic pop
}
