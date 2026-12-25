// The C++ side of blood.h.
#include "blood.h"
#include "../access/access.h"
#include "../system/system.h"

namespace vein {
extern "C" plain::Reader VeinNameOf(Node *n) { return lend(access::nameOf(n)); }
extern "C" plain::Reader VeinMediaRealPath(const char *path, uint64_t n) { return lend(narrow(sys::realPath(wide({path, n})))); }
extern "C" bool VeinMediaMoveOver(const char *from, uint64_t n, const char *to, uint64_t size) { return sys::moveOver(wide({from, n}), wide({to, size})); }
}
