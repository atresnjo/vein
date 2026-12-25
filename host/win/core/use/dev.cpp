// What stays C++ of `vein dev` (dev.blood): the end of a trap in the app's code, which only that code's own runtime knows, and what
// has to be there before the host's Blood is loaded. Only what bin/vein builds with --dev has this file.
#include "../core.h"

extern "C" {
void __blood_trap_guard_reset(void);
bool VeinDevInstead();
void VeinDevLaunched();
uint64_t VeinDevOpen();
uint64_t VeinDevSend(uint64_t app, const uint8_t *events, uint64_t length);
uint64_t VeinDevTake(uint64_t app, uint8_t *out, uint64_t length);
uint64_t VeinDevNow();
uint64_t VeinDevWork(uint64_t code, const uint8_t *said, uint64_t length);
void VeinAppTrapOver() { __blood_trap_guard_reset(); }
void VeinTellWhere() { vein::event(EV_ENV, 0, 0, 0, vein::environment()); }
}
namespace vein {
VEIN_LOAD {
    code = {VeinDevOpen, VeinDevSend, VeinDevTake, VeinDevNow, VeinDevWork, true};
    hooks().instead = VeinDevInstead;
    atLaunch([] { VeinDevLaunched(); return true; });
}
}
