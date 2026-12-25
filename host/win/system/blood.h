// What Blood uses of system.h.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
plain::Reader VeinLongPath(const char *path, uint64_t length);
bool VeinIsWhole(const char *path, uint64_t length);
bool VeinMakeFolder(const char *path, uint64_t length);
}
}
