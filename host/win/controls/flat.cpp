// The C++ side of blood.h.
#include "blood.h"
#include "../system/dialogs.h"

using namespace vein;

namespace vein {
extern "C" {
void VeinCtlOpenColors(uint32_t now, void (*to)(bool there, uint32_t argb)) {
    try { sys::openColors(now, [to](std::optional<uint32_t> c) { to(c.has_value(), c.value_or(0)); }); } catch (const std::exception &) {}
}
void VeinCtlCloseColors() { sys::closeColors(); }
void VeinCtlOpenFonts(const char *family, uint64_t n, float size, void (*to)(plain::Reader family, float size)) {
    try { sys::openFonts(std::string(family, n), size, [to](const std::string &family, float size) { to(lend(family), size); }); } catch (const std::exception &) {}
}
void VeinCtlCloseFonts() { sys::closeFonts(); }
}
}
