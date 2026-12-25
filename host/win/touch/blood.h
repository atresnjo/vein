// What the Blood of touch/ uses of what is still C++ here: finger.cpp, and a drag.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// `touch::touching` of finger.cpp: a finger or pen is down.
bool VeinTouching();
/// `drag::standsIn` of drop/drag.h: the message is one that a drag made up.
bool VeinDragStandsIn();
}
}
