// What the Blood here uses of a `Draw` and a node, which are C++ still: the bodies are in flat.cpp.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// What is drawn with `d` goes into `dc` from here on. `picture`: into a picture, not into the window.
void VeinArtInto(Draw *d, ID2D1DeviceContext *dc, bool picture);
/// The node begins on the sheet that `d` is for, or `d` is for all of them: what lies under and behind it is drawn there alone.
bool VeinArtBegins(const Draw *d, const Node *n);
/// The node was drawn in the window already.
bool VeinArtKnown(const Node *n);
}
}
