// Dragging for the C++ there is: carry.blood and drop.blood have it. It goes with text/field.cpp.
#pragma once
#include "clipboard.h"

extern "C" {
void VeinDropTakes(vein::Node *n, vein::TakesCalls *how);
void VeinCarryText(vein::Node *from, const char *text, uint64_t length, uint32_t allowed);
}

namespace vein::drag {

/// What becomes of it, as OLE counts.
enum : uint32_t { NONE = 0, COPY = 1, MOVE = 2, LINK = 4 };

/// Something over a node: the arguments of `TakesCalls`.
struct Over { Point at; board::Held &what; uint32_t allowed, mods; const Node *from; };

}
