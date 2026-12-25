// What a control opens beside it that is no menu: a calendar, a color picker, a list of suggestions. It is written in flyout.blood; this
// is what C++ asks of it.
#pragma once
#include "../host.h"

extern "C" bool VeinFlyoutClosedBy(vein::Window *w, POINT at);

namespace vein::controls::flyout {
/// Whether a press at a point of the window, in its pixels, does nothing but close it.
inline bool closedBy(Window &w, POINT at) { return VeinFlyoutClosedBy(&w, at); }
}
