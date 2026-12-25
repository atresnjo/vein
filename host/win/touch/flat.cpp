// The C++ side of blood.h.
#include "blood.h"
#include "touch.h"
#include "../drop/drag.h"

namespace vein {
extern "C" bool VeinTouching() { return touch::touching(); }
extern "C" bool VeinDragStandsIn() { return drag::standsIn(); }
}
