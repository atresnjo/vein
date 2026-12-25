// What Blood uses of the pictures' C++.
#pragma once
#include "../blood.h"

namespace vein {
/// Pixels as they go through Blood: who gets one frees it.
struct HeldPixels;
extern "C" {
/// What `draw` draws with an `Easel`, `w` by `h` pixels; null when that fails.
HeldPixels *VeinEaselPaint(uint32_t w, uint32_t h, void (*draw)(ID2D1DeviceContext *dc, ID2D1Device *device, ID2D1Factory1 *factory, IUnknown *state), IUnknown *state);
/// The picture in a file of pixels written in base64, no side longer than `LONGEST`; null for none. Any thread that has COM.
HeldPixels *VeinPixelsRead(const char *base64, uint64_t length);
/// Where the pixels are, as `Pixels` has them.
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h);
void VeinPixelsFree(HeldPixels *p);
}
}
