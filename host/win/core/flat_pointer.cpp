// The pointer is pointer.blood. This is what it asks of the C++ in blood.h, and the functions of host.h that the C++ calls,
// a line each. core.h has its own.
#include "blood.h"
#include "core.h"

using namespace vein;

extern "C" {
bool VeinPointerHasLooks(const Node *n) { return hasLooks(*n); }
bool VeinPointerOnBar(Window *w, float y) { const Win &v = static_cast<const Win &>(*w); return v.dragsAnywhere || (v.buttons() && y < v.titleBar()); }
}

namespace vein {
uint32_t mods() { return VeinMods(); }
POINT pointerAt() { return VeinPointerAt(); }
void cursorChanged(Node *n) { VeinCursorChanged(n); }
}
