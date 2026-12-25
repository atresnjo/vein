// The C++ side of what work.blood uses in blood.h: the app's code as loop.cpp or dev.cpp have it.
#include "blood.h"
#include "core.h"

using namespace vein;

extern "C" {
uint64_t VeinCodeNow() { return code.now(); }
uint64_t VeinCodeWork(uint64_t with, const uint8_t *said, uint64_t length) { return code.work(with, said, length); }
bool VeinCodeKept() { return code.kept; }
}
