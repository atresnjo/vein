// The focus, keys and shortcuts are focus.blood and keys.blood. This is what they use in blood.h.
#include "blood.h"
#include "core.h"

using namespace vein;

extern "C" {
Key *VeinKeyNew(uint32_t vk, uint32_t scan, bool down, bool repeat, uint32_t mods, const char *chord, uint64_t length) {
    return new Key{vk, scan, down, repeat, mods, std::string(chord, length)};
}
void VeinKeyFree(Key *k) { delete k; }
}
