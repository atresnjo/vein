// What drop.blood uses of the drags that are C++ still, and of the parts that take what is dropped by `takes` of drag.h.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

/// Whether a part takes what is dropped on this node, and what it says to it. `what` is good during the call.
bool VeinTakes(Node *n);
uint32_t VeinTakerOver(Node *n, IDataObject *what, plain::Point at, uint32_t allowed, uint32_t mods);
void VeinTakerLeft(Node *n);
uint32_t VeinTakerDropped(Node *n, IDataObject *what, plain::Point at, uint32_t allowed, uint32_t mods);

/// A press at `at` in pixels may begin a drag: it comes from the mouse, and does not only close a menu.
bool VeinDragMayBegin(Window *w, POINT at);
void VeinDragPressed(Window *w, plain::Point p);
bool VeinDragStepped(Window *w, plain::Point p);
void VeinDragLetGo();

}
}
