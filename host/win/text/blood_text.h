// What text.blood uses of what is not its own: the exports of select.blood, which only an export can give its `Nodes`, so
// text.blood reaches them through C.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// The left button went down in a text: 1 click begins a selection there, with Shift it extends the one there is, 2 select a
/// word, 3 the paragraph.
void VeinPressText(Node *n, plain::Point p, uint32_t clicks, uint32_t mods);
/// Selects in one text alone, for assistive technology.
void VeinSelectText(Node *n, uint32_t from, uint32_t to);
/// The right button went down: Copy and Select All, after a link's own; false when there is nothing to offer for this text
/// here. The menu opens when it is up again, `VeinOpenTextMenu`.
bool VeinTextMenu(Node *n, plain::Point p, const char *link, uint64_t length);
void VeinOpenTextMenu();
/// A text, or what holds texts, is another one or somewhere else: the selection is found again after the batch.
void VeinTextsChanged();
}
}
