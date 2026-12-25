// What is C++ of `vein dev` (dev.blood) for as long as loop.cpp and window.cpp are: what loop.cpp calls in place of the app's code,
// and where window.cpp says the app is. Only what bin/vein builds with --dev has this file.
#include "../core.h"

extern "C" {
bool VeinDevInstead();
uint64_t VeinDevOpen();
uint64_t VeinDevSend(uint64_t app, const uint8_t *events, uint64_t length);
uint64_t VeinDevTake(uint64_t app, uint8_t *out, uint64_t length);
uint64_t VeinDevNow();
uint64_t VeinDevWork(uint64_t code, const uint8_t *said, uint64_t length);
void VeinTellWhere() { vein::event(EV_ENV, 0, 0, 0, vein::environment()); }
}
namespace vein {
VEIN_LOAD {
    code = {VeinDevOpen, VeinDevSend, VeinDevTake, VeinDevNow, VeinDevWork, true};
    hooks().instead = VeinDevInstead;
}
}
