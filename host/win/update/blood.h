// What Blood uses of the C++ of updates.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

// trust.blood
/// `WINTRUST_ACTION_GENERIC_VERIFY_V2`, which win/api cannot have: softpub.h makes it of braces.
const GUID *VeinTrustAction();

// update_win.blood
/// Whether this is the program for ARM64, and not the one for x64.
bool VeinIsArm();

}
}
