// What select.blood asks of the C++ of host/win/text: who selects otherwise (the diff view, as `text::selectOtherwise` was told),
// and the menu. flat_select.cpp has the bodies. The clipboard is code/blood.h's `VeinBoardCopyText`.
#pragma once
#include "../blood.h"

namespace vein {

extern "C" {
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
