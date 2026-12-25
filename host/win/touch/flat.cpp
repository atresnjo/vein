// The C++ side of blood.h.
#include "blood.h"
#include "touch.h"
#include "../drop/drag.h"

namespace vein {
extern "C" void VeinTouchSettle(Node *scroll, void (*first)(IUnknown *), IUnknown *data) { touch::settle(scroll, [&] { first(data); }); }
extern "C" bool VeinTouching() { return touch::touching(); }
extern "C" bool VeinDragStandsIn() { return drag::standsIn(); }
}
