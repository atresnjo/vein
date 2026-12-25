// The pointer is pointer.blood. This is what it asks of the C++ in blood.h. core.h has what the C++ calls.
#include "blood.h"
#include "core.h"

using namespace vein;

extern "C" {
bool VeinPointerOnBar(Window *w, float y) { const Win &v = static_cast<const Win &>(*w); return v.dragsAnywhere || (v.buttons() && y < v.titleBar()); }
}
