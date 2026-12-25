// Selecting text that nobody types in: in one text, and across the texts of a view (`View.select_together`, facet 680, and a
// text view, facet 530). There is one selection in the app, and it needs no focus. On the UI thread. select.blood has it, and
// text.blood the texts; these are what C++ still calls of it.
#pragma once
#include "field.h"
#include "layout.h"
#include "../blood.h"
#include <functional>

namespace vein::text {

extern "C" {
bool VeinSelectPresses();
void VeinSelectClear();
void VeinSelectShowLink(Node *n, const char *link, uint64_t length);
}

/// Whether a press that a text took is still held. A finger's is taken only once it is known to select.
inline bool pressesText() { return VeinSelectPresses(); }
/// Takes the selection away. A press that is still held selects no further, and what lies under it is not pressed.
inline void clearSelection() { VeinSelectClear(); }
/// Who selects over texts in a way of its own (the diff view): answers with the `Acts` of its selection for a text, or
/// without one for the window, and null where that is not its own. They hear of Copy and Select All before the selection here.
/// What it answers has to be there for good. flat_select.cpp keeps it, as Blood cannot hold a `std::function`.
void selectOtherwise(std::function<Acts *(Window &w, Node *text)> who);

/// The pointer is over a link of a text of a text view, or over none (""): shows where it goes after a moment.
inline void showLink(Node *n, const std::string &link) { VeinSelectShowLink(n, link.data(), link.size()); }
}
