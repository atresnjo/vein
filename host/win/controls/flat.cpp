// The C++ side of blood.h.
#include "blood.h"
#include "../core/core.h"
#include "../picture/picture.h"
#include "../system/dialogs.h"
#include "../text/layout.h"
#include "../access/access.h"

using namespace vein;

namespace {
/// Something of C++ that Blood holds.
template <class T> struct Kept final : IUnknown {
    template <class... A> explicit Kept(A &&...from) : value(std::forward<A>(from)...) {}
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
text::Page &paged(IUnknown *page) { return static_cast<Kept<text::Page> *>(page)->value; }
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
void VeinCtlPageDraw(IUnknown *page, Draw *d, plain::Point at, uint32_t argb) { paged(page).draw(*d, at, same(argb)); }
void VeinCtlPageChosen(IUnknown *page, Draw *d, plain::Point at, uint32_t argb, uint32_t from, uint32_t to) {
    const text::Page::Chosen c{from, to};
    paged(page).draw(*d, at, same(argb), &c);
}
float VeinCtlPageHigh(IUnknown *page) { const auto &l = paged(page).lines(); return l.empty() ? 0 : l[0].height; }
uint32_t VeinCtlPageHit(IUnknown *page, plain::Point p, bool *upper) { return paged(page).hit(p, upper); }
void VeinCtlPageCaret(IUnknown *page, uint32_t at, bool upper, Rect *out) { *out = paged(page).caret(at, upper); }
plain::Reader VeinCtlPageRects(IUnknown *page, uint32_t at, uint32_t length) {
    const std::vector<Rect> all = paged(page).rects(at, length);
    return lend(std::string(reinterpret_cast<const char *>(all.data()), all.size() * sizeof(Rect)));
}
bool VeinCtlHasSymbol(const char *name, uint64_t n) { return pics::hasSymbol({name, n}); }
plain::Size VeinCtlSymbolSize(const char *name, uint64_t n, float size, uint32_t weight) { return plain::of(pics::symbolSize({name, n}, size, weight)); }
void VeinCtlDrawSymbol(Draw *d, const char *name, uint64_t n, const Rect *box, float size, uint32_t weight, uint32_t argb, bool mirrored) { pics::drawSymbol(*d, {name, n}, *box, size, weight, ink(argb), mirrored); }

bool VeinCtlOnPaper() { return onPaper(); }
void VeinCtlChanged(Node *n) { access::changed(n); }
void VeinCtlFocusMoved(Node *n) { access::focusMoved(n); }
void VeinCtlHighlighted(Node *n, uint32_t part) { access::highlighted(n, part); }
bool VeinCtlAsked() { return access::asked(); }

void VeinCtlShare(Window *w, const char *text, uint64_t n, const char *link, uint64_t linkLength) {
    try {
        sys::Sharing what;
        what.text.assign(text, n);
        what.link.assign(link, linkLength);
        const Window *over = w ? hostOf(w) : nullptr;
        sys::share(over ? over->hwnd() : nullptr, std::move(what), [](int32_t, const std::string &) {});
    } catch (const std::exception &) {}
}
void VeinCtlOpenColors(uint32_t now, void (*to)(bool there, uint32_t argb)) {
    try { sys::openColors(now, [to](std::optional<uint32_t> c) { to(c.has_value(), c.value_or(0)); }); } catch (const std::exception &) {}
}
void VeinCtlCloseColors() { sys::closeColors(); }
void VeinCtlOpenFonts(const char *family, uint64_t n, float size, void (*to)(plain::Reader family, float size)) {
    try { sys::openFonts(std::string(family, n), size, [to](const std::string &family, float size) { to(lend(family), size); }); } catch (const std::exception &) {}
}
void VeinCtlCloseFonts() { sys::closeFonts(); }
}
#pragma clang diagnostic pop
}
