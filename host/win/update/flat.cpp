// The C++ side of blood.h.
#include "blood.h"
#include <softpub.h>

namespace vein {

// trust.blood
extern "C" const GUID *VeinTrustAction() { static const GUID how = WINTRUST_ACTION_GENERIC_VERIFY_V2; return &how; }

}
