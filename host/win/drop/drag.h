// Dragging for the C++ there is: carry.blood and drop.blood have it. It goes with touch/finger.cpp, touch/swipe.cpp and text/field.cpp.
#pragma once
#include "clipboard.h"

extern "C" {
void VeinDropTakes(vein::Node *n, vein::TakesCalls *how);
void VeinCarryText(vein::Node *from, const char *text, uint64_t length, uint32_t allowed);
bool VeinDragLifted(vein::Window *w, vein::plain::Point p);
void VeinDragFinger(vein::Window *w, vein::plain::Point p, bool down, bool lost);
bool VeinDragStandsIn();
}

namespace vein::drag {

/// What becomes of it, as OLE counts.
enum : uint32_t { NONE = 0, COPY = 1, MOVE = 2, LINK = 4 };

/// Something over a node: the arguments of `TakesCalls`.
struct Over { Point at; board::Held &what; uint32_t allowed, mods; const Node *from; };

/// A finger rested at `p`: carries the files that are offered there away. False when there are none.
inline bool lifted(Window &w, Point p) { return VeinDragLifted(&w, plain::of(p)); }
/// Where a finger or a pen is, each time it moves, for as long as it is `down`.
inline void finger(Window &w, Point p, bool down, bool lost = false) { VeinDragFinger(&w, plain::of(p), down, lost); }
/// The message comes from the mouse that stands in for a finger.
inline bool standsIn() { return VeinDragStandsIn(); }

}
