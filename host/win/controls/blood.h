// What the controls in Blood have of the parts that are C++ still, and the methods a control has beside those of a node.
#pragma once
#include "../blood.h"

namespace vein {

/// What a control has of its own: control.blood calls these. An object with `NodeCalls`, `SpeaksCalls` and these makes a control.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10101") ControlCalls : public IUnknown {
    /// Which part of it a point is on, -1 for none. A plain control is all part 0.
    virtual int STDMETHODCALLTYPE partAt(Node *n, plain::Point p) = 0;
    /// The user pressed a part and let go on it, or used a key or assistive technology.
    virtual void STDMETHODCALLTYPE act(Node *n, int part, uint32_t mods) = 0;
    /// Acts at once and again while it is held.
    virtual bool STDMETHODCALLTYPE repeats(Node *n, int part) = 0;
    /// The part that Space and Return press, and whether Return does.
    virtual int STDMETHODCALLTYPE chosen(Node *n) = 0;
    virtual bool STDMETHODCALLTYPE takesReturn(Node *n) = 0;
    /// Where the focus shows, and how round that is.
    virtual void STDMETHODCALLTYPE ringed(Node *n, Rect *out) = 0;
    virtual float STDMETHODCALLTYPE round(Node *n) = 0;
    /// False for one that only shows something.
    virtual bool STDMETHODCALLTYPE takesKeys(Node *n) = 0;
    /// Whether something in it moves by itself at `ms`: `run` has it drawn until this answers false.
    virtual bool STDMETHODCALLTYPE moves(Node *n, double ms) = 0;
    /// The part of it that its small label stands beside.
    virtual void STDMETHODCALLTYPE tipped(Node *n, Rect *out) = 0;
    /// For controls that follow the pointer themselves: where a press began, went and ended. `down` answers whether it is its own.
    virtual bool STDMETHODCALLTYPE down(Node *n, const Press *p) = 0;
    virtual void STDMETHODCALLTYPE moved(Node *n, const Press *p) = 0;
    virtual void STDMETHODCALLTYPE up(Node *n, const Press *p, bool cancelled) = 0;
    /// The user changed the text in its line, for one that is a field. It may be the end of the node.
    virtual void STDMETHODCALLTYPE typed(Node *n) = 0;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

// ---- Words and symbols

/// A short text that is set, for the caller to release, and what it takes. `align` is that of `text::Words`, `lines` 0 for as many as it
/// needs. The size is in points before the user's text size.
IUnknown *VeinCtlPage(const char *text, uint64_t length, const char *family, uint64_t familyLength, float size, uint32_t weight, uint32_t align, uint32_t lines, bool digits, float width, plain::Size *takes);
void VeinCtlPageDraw(IUnknown *page, Draw *d, plain::Point at, uint32_t argb);
/// The same with the letters between two places selected.
void VeinCtlPageChosen(IUnknown *page, Draw *d, plain::Point at, uint32_t argb, uint32_t from, uint32_t to);
/// For a line that is typed in, in points of the page: how high its first line is, the place nearest to a point, the caret's box at a
/// place, and the boxes of a stretch, four floats each.
float VeinCtlPageHigh(IUnknown *page);
uint32_t VeinCtlPageHit(IUnknown *page, plain::Point p, bool *upper);
void VeinCtlPageCaret(IUnknown *page, uint32_t at, bool upper, Rect *out);
plain::Reader VeinCtlPageRects(IUnknown *page, uint32_t at, uint32_t length);
bool VeinCtlHasSymbol(const char *name, uint64_t length);
plain::Size VeinCtlSymbolSize(const char *name, uint64_t length, float size, uint32_t weight);
void VeinCtlDrawSymbol(Draw *d, const char *name, uint64_t length, const Rect *box, float size, uint32_t weight, uint32_t argb, bool mirrored);

// ---- Drawing

bool VeinCtlOnPaper();

// ---- What assistive technology hears

void VeinCtlChanged(Node *n);
void VeinCtlFocusMoved(Node *n);
void VeinCtlHighlighted(Node *n, uint32_t part);
bool VeinCtlAsked();

// ---- The system's own panels

/// The share sheet with a text, a link or both, over the window that `w` belongs to.
void VeinCtlShare(Window *w, const char *text, uint64_t length, const char *link, uint64_t linkLength);
/// The panel of colors, of which there is one: opened again it shows another color and tells another. `to` hears each color that is
/// picked, 0xAARRGGBB, and once with `there` false that the user closed it.
void VeinCtlOpenColors(uint32_t now, void (*to)(bool there, uint32_t argb));
void VeinCtlCloseColors();
/// The panel of fonts, in the same way. A size of 0 says that the user closed it.
void VeinCtlOpenFonts(const char *family, uint64_t length, float size, void (*to)(plain::Reader family, float size));
void VeinCtlCloseFonts();
}
#pragma clang diagnostic pop
}
