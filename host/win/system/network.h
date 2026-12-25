// What the network files ask of each other about how the computer reaches the network. network.blood
#pragma once
#include "system.h"

extern "C" bool VeinOffline();
namespace vein::sys {
/// Windows knows that there is no way out. It looks from the first time it is asked, so ask when something starts, and
/// again when that failed.
inline bool offline() { return VeinOffline(); }
}
