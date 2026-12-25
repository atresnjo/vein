// The C++ side of blood.h.
#include "blood.h"
#include "touch.h"

namespace vein {
extern "C" bool VeinTouching() { return touch::touching(); }
}
