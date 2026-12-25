// What the host's own Blood asks of the C++ around it; docs/windows-blood-host.md tells about both. Its runtime gives the
// memory of a thread back by itself when the thread ends.
#include "core.h"

using namespace vein;

extern "C" void VeinLog(const uint8_t *text, uint64_t n) { log("%.*s", int(n), reinterpret_cast<const char *>(text)); }

extern "C" void VeinPost(void (*f)(uint64_t), uint64_t data) { post([=] { f(data); }); }
