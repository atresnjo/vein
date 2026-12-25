// The C++ side of blood.h.
#include "blood.h"
#include <softpub.h>

namespace vein {

// trust.blood
extern "C" const GUID *VeinTrustAction() { static const GUID how = WINTRUST_ACTION_GENERIC_VERIFY_V2; return &how; }

// update_win.blood
extern "C" bool VeinIsArm() {
#ifdef _M_ARM64
    return true;
#else
    return false;
#endif
}

}
