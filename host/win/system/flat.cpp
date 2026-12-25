// The C++ side of blood.h.
#include "blood.h"
#include "system.h"

namespace vein {
extern "C" bool VeinMakeFolder(const char *path, uint64_t n) { return sys::makeFolder(wide({path, n})); }
extern "C" plain::Reader VeinFileOf(const char *path, uint64_t n) { return lend(narrow(sys::fileOf({path, n}))); }
extern "C" plain::Reader VeinUniqueName() { return lend(narrow(sys::uniqueName())); }

// update/trust.blood
extern "C" plain::Reader VeinFailureWords(uint32_t error) { return lend(sys::failure(error).words); }
}
