// What input methods (input.blood) and the texts that are typed in say to each other. `ShownGiven` and `ComposedGiven` point to
// their text. input.h has what the loop calls.
#pragma once
#include "../blood.h"

namespace vein {

/// What a text shows: all of it, or the paragraph around the caret where there is much; `base` is where that begins in the
/// whole. `from` and `to` are the selection, in the whole; when it is `backwards` the caret is at `from`. The text, `units`
/// long, is memory of `calloc` that who asks frees (`input.show`).
struct ShownGiven { const wchar_t *text; uint64_t units; uint32_t base, from, to; bool backwards; };
/// A part of what is being composed, in the whole text, and the line the input method wants under it: 0 none, 1 solid, 2 dotted,
/// 3 dashed, 4 wavy. `bold`: the one being converted. `colors` says which of the three there are: 1 ink, 2 back, 4 rule.
struct ClauseGiven { uint32_t at, length, line; bool bold; uint32_t colors; D2D1_COLOR_F ink, back, rule; };
/// One step of an input method, for the length of the call. Places are in the whole text; `from`, `to` and the composed range
/// count after the change.
struct ComposedGiven {
    uint32_t at, length; // what goes
    const wchar_t *text; // and what comes in its place; both can be nothing
    uint64_t units;
    uint32_t from, to;   // the selection, with the caret at `to`, which can be the lesser
    bool composing;      // the text from `start` on is not final yet
    uint32_t start, count;
    const ClauseGiven *clauses;
    uint64_t clauseCount;
};

/// A text that input methods type in. A node's object has this too; the methods do nothing once the node is gone.
MIDL_INTERFACE("1a8a926c-725c-4d42-a706-5a5a13ee9c13") TypedTextCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE shown(ShownGiven *out) = 0;
    virtual void STDMETHODCALLTYPE type(const ComposedGiven *c) = 0;
    /// A stretch of the text and the box it shows in, in the window's points.
    virtual void STDMETHODCALLTYPE boxOf(uint32_t from, uint32_t to, Rect *out) = 0;
    virtual void STDMETHODCALLTYPE box(Rect *out) = 0;
    /// The place nearest to a point of the window.
    virtual uint32_t STDMETHODCALLTYPE placeOf(plain::Point inWindow) = 0;
    virtual Window *STDMETHODCALLTYPE shownIn() = 0;
    /// What may go in: 0 everything; 1 letters only, for one that hides them (its `shown` then hides them too); 2 nothing.
    virtual uint32_t STDMETHODCALLTYPE takes() = 0;
    /// What it is for, an `InputScope` of InputScope.h; IS_DEFAULT is 0.
    virtual int32_t STDMETHODCALLTYPE scope() = 0;
};
}
