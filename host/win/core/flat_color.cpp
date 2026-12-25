// The C++ side of color.blood: what it asks of app.cpp, and host.h's colors, which are its.
#include "blood.h"
#include "core.h"

using namespace vein;

extern "C" uint32_t VeinChosenDark() { const auto own = chosenDark(); return own ? 1 + *own : 0; }

namespace vein {
bool dark() { return VeinDark(); }
bool contrast() { return VeinContrast(); }
uint32_t contrastColor(int which) { return VeinContrastColor(which); }
bool translucent() { return VeinTranslucent(); }
uint32_t argb(VeinColor c) { return VeinColorArgb(c.light, c.dark); }
uint32_t argb(VeinColor c, bool dark) { return VeinColorArgbIn(c.light, c.dark, dark); }
D2D1_COLOR_F color(VeinColor c) { const uint32_t n = VeinColorArgb(c.light, c.dark); return {(n >> 16 & 255) / 255.f, (n >> 8 & 255) / 255.f, (n & 255) / 255.f, (n >> 24) / 255.f}; }
}
