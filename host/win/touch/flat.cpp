// The C++ side of blood.h.
#include "blood.h"
#include "touch.h"
#include "../overlay/menu.h"

namespace vein {
extern "C" void VeinTouchSettle(Node *scroll, void (*first)(IUnknown *), IUnknown *data) { touch::settle(scroll, [&] { first(data); }); }
extern "C" bool VeinMenuOpen() { return menu::isOpen(); }
}
