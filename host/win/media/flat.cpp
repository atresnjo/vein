// The C++ side of blood.h.
#include "blood.h"
#include "../access/access.h"
#include "../overlay/words.h"
#include "../system/system.h"

namespace vein {
extern "C" plain::Reader VeinNameOf(Node *n) { return lend(access::nameOf(n)); }
// As host/win/media/use/video_screen.blood has them.
static_assert(words::FullScreen == 29 && words::Close == 30);
extern "C" plain::Reader VeinMediaRealPath(const char *path, uint64_t n) { return lend(narrow(sys::realPath(wide({path, n})))); }
extern "C" bool VeinMediaMoveOver(const char *from, uint64_t n, const char *to, uint64_t size) { return sys::moveOver(wide({from, n}), wide({to, size})); }
}
