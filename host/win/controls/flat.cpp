// The C++ side of blood.h.
#include "blood.h"
#include "../core/core.h"
#include "../picture/picture.h"
#include "../system/dialogs.h"
#include "../text/layout.h"
#include "entry.h"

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
controls::Entry &line(IUnknown *e) { return static_cast<Kept<controls::Entry> *>(e)->value; }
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

IUnknown *VeinCtlEntry(Node *of, void (*changed)(Node *)) {
    auto *e = new Kept<controls::Entry>(*of);
    e->value.changed = [of, changed] { changed(of); };
    return e;
}
void VeinCtlEntryHint(IUnknown *e, const char *text, uint64_t n) { line(e).hint.assign(text, n); }
void VeinCtlEntryStyle(IUnknown *e, float size, bool enabled) { line(e).style(size, enabled); }
void VeinCtlEntryScope(IUnknown *e, int scope) { line(e).scoped = scope; }
void VeinCtlEntryRoom(IUnknown *e, const Rect *room) { line(e).room = *room; }
void VeinCtlEntryGive(IUnknown *e, const char *text, uint64_t n) { line(e).give({text, size_t(n)}); }
void VeinCtlEntryPut(IUnknown *e, const char *text, uint64_t n, bool all) { line(e).put({text, size_t(n)}, all); }
plain::Reader VeinCtlEntrySaid(IUnknown *e) { return lend(line(e).said()); }
bool VeinCtlEntryAtStart(IUnknown *e) { return line(e).atStart(); }
bool VeinCtlEntryComposes(IUnknown *e) { return line(e).composes(); }
plain::Point VeinCtlEntryBelow(IUnknown *e) { return plain::of(line(e).below()); }
void VeinCtlEntryTell(IUnknown *e, uint32_t slot, uint32_t code) { line(e).tell(slot, code); }
void VeinCtlEntryDraw(IUnknown *e, Draw *d, uint32_t ink, uint32_t faint) { line(e).draw(*d, ink, faint); }
void VeinCtlEntryFocus(IUnknown *e, bool on, uint32_t how) { line(e).focus(on, Focused(how)); }
bool VeinCtlEntryKey(IUnknown *e, const Key *k) { return line(e).key(*k); }
bool VeinCtlEntryMessage(IUnknown *e, uint32_t message, WPARAM w, LPARAM l, LRESULT *result) { return line(e).message(message, w, l, *result); }
void VeinCtlEntryDown(IUnknown *e, const Press *p) { line(e).down(*p); }
void VeinCtlEntryMoved(IUnknown *e, const Press *p) { line(e).moved(*p); }
bool VeinCtlEntryCan(IUnknown *e, uint32_t act) { return line(e).can(text::Act(act)); }
void VeinCtlEntryAct(IUnknown *e, uint32_t act) { line(e).act(text::Act(act)); }
bool VeinCtlEntryInsert(IUnknown *e, const wchar_t *text, uint64_t units, bool placed, plain::Point at) {
    const Point to = at;
    return line(e).insert({text, size_t(units)}, placed ? &to : nullptr);
}
access::Words *VeinCtlEntryWords(IUnknown *e) { return line(e).words(); }
}
#pragma clang diagnostic pop
}
