// The pointer is pointer.blood. This is what it asks of the C++ in blood.h, and the functions of host.h that the C++ calls,
// a line each. core.h has its own.
#include "blood.h"
#include "core.h"

using namespace vein;

extern "C" {
bool VeinPointerHasLooks(const Node *n) { return hasLooks(*n); }
bool VeinPointerTakesRows(Node *n, Window *w) { return takesRows(*n, static_cast<Win &>(*w)); }
void VeinPointerClicked() { clicked(); }
bool VeinPointerOnBar(Window *w, float y) { const Win &v = static_cast<const Win &>(*w); return v.dragsAnywhere || (v.buttons() && y < v.titleBar()); }
}

namespace vein {
uint32_t mods() { return VeinMods(); }
void cancelPress() { VeinCancelPress(); }
void pressTaken() { VeinPressTaken(); }
bool askMenu(Node *under) { return VeinAskMenu(under); }
POINT pointerAt() { return VeinPointerAt(); }
void cursorChanged(Node *n) { VeinCursorChanged(n); }
Node *underFinger(Window &w, Point p) { return VeinUnderFinger(&w, plain::of(p)); }
void handDown(Window &w, Point p, Node *under, uint32_t hand, uint32_t button, bool waits) { VeinHandDown(&w, plain::of(p), under, hand, button, waits); }
void handMoved(Window &w, Point p, bool up) { VeinHandMoved(&w, plain::of(p), up); }
void handDrags() { VeinHandDrags(); }
bool handSelects() { return VeinHandSelects(); }
void penHovers(Window *w, Point p) { VeinPenHovers(w, plain::of(p)); }
uint32_t dragWays(Node &n, Point at) { return VeinDragWays(&n, plain::of(at)); }
bool hearsHold(const Node &n) { return VeinHearsHold(&n); }
}
