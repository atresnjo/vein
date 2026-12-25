// What the Blood of this folder uses of its C++.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

// taskbar
/// An icon `side` pixels square that `draw` paints into, a pixel for a point, on nothing; null when nothing was painted. The
/// caller destroys it. `data` is lent for the call. icon.cpp
HICON VeinIconDrawn(int32_t side, void (*draw)(Draw *d, IUnknown *data), IUnknown *data);
/// A few letters in the middle of `box`, smaller when they do not fit. icon.cpp
void VeinLettersIn(Draw *d, const char *text, uint64_t length, const Rect *box, float size, const D2D1_COLOR_F *ink);

// notices: system/notices_win.blood
/// `desk::toFront`, `shows`, `openedAgain` and `iconToFile` of desktop.h.
void VeinToFront();
bool VeinShows();
void VeinOpenedAgain();
bool VeinIconToFile(int32_t side, const char *path, uint64_t length);

}
}
