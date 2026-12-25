// The C++ side of blood.h.
#include "blood.h"
#include "touch.h"

namespace vein {
extern "C" void VeinTouchSettle(Node *scroll, void (*first)(IUnknown *), IUnknown *data) { touch::settle(scroll, [&] { first(data); }); }
}
