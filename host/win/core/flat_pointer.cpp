// The pointer is pointer.blood. These are the functions of host.h that the C++ calls, a line each. core.h has its own.
#include "blood.h"
#include "core.h"

using namespace vein;

namespace vein {
uint32_t mods() { return VeinMods(); }
POINT pointerAt() { return VeinPointerAt(); }
void cursorChanged(Node *n) { VeinCursorChanged(n); }
}
