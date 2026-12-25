// What input methods (input.blood) and the C++ that is typed in say to each other: `TypedTextCalls` is a `text::Typed` as Blood
// asks it, and `Shown` and `Composed` cross as plain twins that point into them. input.h has the rest.
#pragma once
#include "../blood.h"

namespace vein {

/// `Typed::Shown`: the text lies at `text`, `units` long, until the next call.
struct ShownGiven { const wchar_t *text; uint64_t units; uint32_t base, from, to; bool backwards; };
/// `Clause`: `line` is a `Clause::Line`, and `colors` says which of the three there are: 1 ink, 2 back, 4 rule.
struct ClauseGiven { uint32_t at, length, line; bool bold; uint32_t colors; D2D1_COLOR_F ink, back, rule; };
/// `Composed`, for the length of the call.
struct ComposedGiven {
    uint32_t at, length;
    const wchar_t *text;
    uint64_t units;
    uint32_t from, to;
    bool composing;
    uint32_t start, count;
    const ClauseGiven *clauses;
    uint64_t clauseCount;
};

/// The methods of `text::Typed`. Not code/blood.h's `TypedCalls`, which is for nodes in Blood that still go through a C++ `Typed`
/// (`VeinTypedMake`), and asks with the node in place of `shownIn`.
MIDL_INTERFACE("1a8a926c-725c-4d42-a706-5a5a13ee9c13") TypedTextCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE shown(ShownGiven *out) = 0;
    virtual void STDMETHODCALLTYPE type(const ComposedGiven *c) = 0;
    virtual void STDMETHODCALLTYPE boxOf(uint32_t from, uint32_t to, Rect *out) = 0;
    virtual void STDMETHODCALLTYPE box(Rect *out) = 0;
    virtual uint32_t STDMETHODCALLTYPE placeOf(plain::Point inWindow) = 0;
    virtual Window *STDMETHODCALLTYPE shownIn() = 0;
    /// A `Typed::Takes`: 0 all, 1 letters, 2 nothing.
    virtual uint32_t STDMETHODCALLTYPE takes() = 0;
    virtual int32_t STDMETHODCALLTYPE scope() = 0;
};

extern "C" {
/// Whether one of the host's menus is open or the menu bar shows, which hear the keys while the text keeps the focus.
bool VeinTypingMenus();
/// A key with Alt went to an input method, so letting go of Alt opens no menu.
void VeinTypingAltUsed();
/// `access::composes`.
void VeinTypingComposes(Window *w, const wchar_t *words, uint64_t units, uint32_t at, uint32_t count, uint32_t targetAt, uint32_t targetLength, bool done);
}
}
