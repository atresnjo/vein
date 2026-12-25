// What the Blood of touch/ uses of what is still C++ here: slide.cpp, and a menu that is open.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// `touch::settle`: `first` runs with `data` once it is held, before the call returns.
void VeinTouchSettle(Node *scroll, void (*first)(IUnknown *data), IUnknown *data);
/// `menu::isOpen` of overlay/menu.h.
bool VeinMenuOpen();
}
}
