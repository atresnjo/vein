// What select.blood asks of the C++ of host/win/text: what a text that can be selected answers (`text::Selectable`), who
// selects otherwise (the diff view, as `text::selectOtherwise` was told), and the menu. flat_select.cpp has the bodies. The
// clipboard is code/blood.h's `VeinBoardCopyText`.
#pragma once
#include "../blood.h"

namespace vein {

/// The methods of `text::Selectable`, with the node in front, for any node: one that is none cannot be selected and has no
/// words. Places are UTF-16 units of the text as it was given.
MIDL_INTERFACE("1d007935-e659-417d-b4c9-1fc49664934f") SelectableCalls : public IUnknown {
    virtual bool STDMETHODCALLTYPE selectable(Node *n) = 0;
    /// How many UTF-16 units its words have.
    virtual uint32_t STDMETHODCALLTYPE units(Node *n) = 0;
    /// Its words, lent: how many UTF-16 units and those units, as bytes with padding to four; then how many views and pictures
    /// stand among them, and of each its place, how many units it takes, and how many it stands for when it is copied and those.
    virtual void STDMETHODCALLTYPE said(Node *n, plain::Reader *out) = 0;
    virtual uint32_t STDMETHODCALLTYPE placeAt(Node *n, plain::Point p, bool *upper) = 0;
    virtual void STDMETHODCALLTYPE caretAt(Node *n, uint32_t at, bool upper, Rect *out) = 0;
    virtual void STDMETHODCALLTYPE lineAt(Node *n, uint32_t at, bool upper, uint32_t *from, uint32_t *to) = 0;
    virtual void STDMETHODCALLTYPE chosen(Node *n, uint32_t from, uint32_t to) = 0;
};

extern "C" {
/// For any node; it is there for good.
SelectableCalls *VeinAnySelectable();
/// Who selects otherwise: the `text::Acts` it answers for a text, or for the window without one, as a number; 0 for none. It
/// is there for good. `act` is a `text::Act`.
uint64_t VeinSelectOther(Window *w, Node *text);
bool VeinSelectOtherCan(uint64_t acts, uint32_t act);
void VeinSelectOtherAct(uint64_t acts, uint32_t act);
/// Opens the menu of a text at a point of the screen, tidied: how many entries, and of each its kind (`menu::ITEM` or
/// `menu::LINE`), its title as Blood writes one, its chord, and whether it is off. `chosen` hears the number of the entry
/// that was chosen, after the menu closed, with `data`, which the menu holds until then.
void VeinSelectMenu(Window *over, POINT at, const uint8_t *items, uint64_t length, void (*chosen)(uint32_t n, IUnknown *data), IUnknown *data);
/// Calls select.blood's export `VeinSelectLoad`, for its `load`: only an export can give the layer that the selection asks the
/// nodes with, and the hooks and facets that it registers there need that layer.
void VeinSelectStart();
}
}
