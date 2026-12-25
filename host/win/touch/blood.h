// What the Blood of touch/ uses of what is still C++ here: slide.cpp and finger.cpp, a menu that is open, and a drag.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// `touch::settle`: `first` runs with `data` once it is held, before the call returns.
void VeinTouchSettle(Node *scroll, void (*first)(IUnknown *data), IUnknown *data);
/// `menu::isOpen` of overlay/menu.h.
bool VeinMenuOpen();
/// `touch::touching` of finger.cpp: a finger or pen is down.
bool VeinTouching();
/// `drag::standsIn` of drop/drag.h: the message is one that a drag made up.
bool VeinDragStandsIn();
}
}
