// What the code editor, the terminal and rich text use of parts that are C++ still: input methods, menus, the clipboard, drags
// and what is told to assistive technology.
#pragma once
#include "../blood.h"
#include "../drop/drag.h"

namespace vein {

// ---- text::Typed and text::Typing

/// What `Typed::shown` answers besides the text.
struct TypedAt { uint32_t base, from, to; bool backwards; };
/// A `text::Clause`; `inked`, `backed` and `ruled` tell which of the colors it has.
struct TypedClause { uint32_t at, length, line; bool bold, inked, backed, ruled; D2D1_COLOR_F ink, back, rule; };
/// A `text::Composed`. Its text and clauses are good during the call.
struct TypedStep {
    uint32_t at, length;
    const wchar_t *text;
    uint64_t units;
    uint32_t from, to;
    bool composing;
    uint32_t start, count;
    const TypedClause *clauses;
    uint64_t clauseCount;
};
/// The methods of `Typed`, for a node made in Blood; it shows in the node's window.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10021") TypedCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE shown(Node *n, OutWide *text, TypedAt *at) = 0;
    virtual void STDMETHODCALLTYPE type(Node *n, const TypedStep *step) = 0;
    virtual void STDMETHODCALLTYPE boxOf(Node *n, uint32_t from, uint32_t to, Rect *out) = 0;
    virtual void STDMETHODCALLTYPE box(Node *n, Rect *out) = 0;
    virtual uint32_t STDMETHODCALLTYPE placeOf(Node *n, plain::Point inWindow) = 0;
    /// 0 everything, 1 letters only, 2 nothing.
    virtual uint32_t STDMETHODCALLTYPE takes(Node *n) = 0;
    /// An `InputScope`.
    virtual int STDMETHODCALLTYPE scope(Node *n) = 0;
};

// ---- drag::Takes and drag::Carry

/// How a node made in Blood takes what is dragged over it. `what` is good during the call; the answers are `drag::COPY` and the like.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10022") TakesCalls : public IUnknown {
    virtual uint32_t STDMETHODCALLTYPE over(Node *n, plain::Point at, board::Held *what, uint32_t allowed, uint32_t mods, Node *from) = 0;
    virtual void STDMETHODCALLTYPE left(Node *n) = 0;
    virtual uint32_t STDMETHODCALLTYPE dropped(Node *n, plain::Point at, board::Held *what, uint32_t allowed, uint32_t mods, Node *from) = 0;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

/// A `Typing` for a node, which the caller releases. `who` is not held: it is what the node holds, and this is in its state.
IUnknown *VeinTypedMake(Node *n, TypedCalls *who);
void VeinTypedFocus(IUnknown *typing, bool on);
void VeinTypedChanged(IUnknown *typing);
void VeinTypedPlaced(IUnknown *typing);
bool VeinTypedComposing(IUnknown *typing);
void VeinTypedFinish(IUnknown *typing);
void VeinTypedRenewed(IUnknown *typing);
void VeinTypedMessage(IUnknown *typing, uint32_t message);

void VeinHidePointer();
/// `text::actMenu` for a node that is a `text::Acts`.
void VeinActMenu(Node *n, plain::Point at, bool byKey);
/// `text::actItems` as `VeinOpenMenu` takes them: how many, and of each 0 for an entry or 1 for a line, its title, its chord,
/// whether it is off, and its number, here a `text::Act`.
plain::Reader VeinActEntries(Node *n);
/// Opens a menu at a point of a node. `chosen` hears the number of an entry, unless the node is gone by then.
void VeinOpenMenu(Node *n, plain::Point at, bool byKey, const uint8_t *entries, uint64_t length, void (*chosen)(Node *n, uint32_t number));
/// One of Windows' own words, a `words::Own`.
plain::Reader VeinOwnWord(uint32_t which);

void VeinWordsChanged(Node *n);
void VeinSelectionChanged(Node *n);

/// While the node is there it takes what is dropped on it.
void VeinDropTakes(Node *n, TakesCalls *how);
bool VeinDropFilesWanted(const Node *n);
/// Carries text away, and HTML and `own` under the name `kind` where they are not empty. `done` hears what became of it, unless
/// the node is gone by then.
void VeinCarryText(Node *from, const char *text, uint64_t length, const char *html, uint64_t htmlLength, const char *kind, uint64_t kindLength,
                   const char *own, uint64_t ownLength, uint32_t allowed, void (*done)(Node *n, uint32_t how));

/// What is on the clipboard: none when `there` is false.
plain::Reader VeinBoardText(bool *there);
bool VeinBoardHasText();
bool VeinBoardCopyText(const char *text, uint64_t length);
/// `use` is called with the clipboard open, or not at all when another app keeps it to itself.
void VeinBoardRead(void (*use)(board::Held *what, IUnknown *data), IUnknown *data);
bool VeinHeldHas(board::Held *what, const char *kind, uint64_t length);
plain::Reader VeinHeldText(board::Held *what, bool *there);
plain::Reader VeinHeldHtml(board::Held *what, bool *there);
plain::Reader VeinHeldData(board::Held *what, const char *kind, uint64_t length, bool *there);
/// A list of whole paths.
plain::Reader VeinHeldFiles(board::Held *what);

/// The first of `families` there is, and the collection it is in, which the caller releases; null for the system's.
plain::Reader VeinFontFamily(const char *families, uint64_t length, bool mono, float size, IDWriteFontCollection **in);
void VeinPaintEmoji(IDWriteTextLayout *layout, const wchar_t *text, uint64_t units);

// ---- What the diff view alone asks for

/// A `text::Selectable` whose text can be selected now; how many units it has; and the one nearest to a point of the node.
bool VeinSelectable(Node *n);
uint32_t VeinSelectableLength(Node *n);
uint32_t VeinSelectablePlace(Node *n, plain::Point p);
/// `text::pressesText` and `clearSelection`.
bool VeinPressesText();
void VeinClearSelection();
/// `text::selectOtherwise`: whether a selection of another kind is meant by a text, or null for the window; and its `Acts`, which hear
/// of the text they were asked for last, null once that is gone.
void VeinSelectOtherwise(bool (*mine)(Window *w, Node *text), bool (*can)(Node *text, uint32_t act), void (*act)(Node *text, uint32_t act));
}
#pragma clang diagnostic pop
}
