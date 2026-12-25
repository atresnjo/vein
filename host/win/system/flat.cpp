// The C++ side of blood.h.
#include "blood.h"
#include "system.h"

namespace vein {
extern "C" plain::Reader VeinLongPath(const char *path, uint64_t n) { return lend(narrow(sys::longPath(wide({path, n})))); }
extern "C" bool VeinIsWhole(const char *path, uint64_t n) { return sys::isWhole(wide({path, n})); }
extern "C" bool VeinMakeFolder(const char *path, uint64_t n) { return sys::makeFolder(wide({path, n})); }
}
