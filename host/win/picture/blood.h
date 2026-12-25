// What Blood uses of the pictures' C++.
#pragma once
#include "../blood.h"

namespace vein {
/// Pixels as they go through Blood: who gets one frees it.
struct HeldPixels;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// What `draw` draws with an `Easel`, `w` by `h` pixels; null when that fails.
HeldPixels *VeinEaselPaint(uint32_t w, uint32_t h, void (*draw)(ID2D1DeviceContext *dc, ID2D1Device *device, ID2D1Factory1 *factory, IUnknown *state), IUnknown *state);
/// The picture in a file of pixels, no side longer than `LONGEST`; null for none. Any thread that has COM.
HeldPixels *VeinPixelsRead(const uint8_t *file, uint64_t length);
/// Where the pixels are, as `Pixels` has them.
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h);
void VeinPixelsFree(HeldPixels *p);

// The clipboard and drags: drop/board.blood, carry.blood
/// The picture in a file at its own size; null for none, and `why`, which is lent. Any thread that has COM.
HeldPixels *VeinPixelsOf(const uint8_t *file, uint64_t length, plain::Reader *why);
/// They as a file, of no bytes when that fails. Any thread that has COM.
plain::Reader VeinPixelsPng(const HeldPixels *p);
/// `drawn` of an image as `bitmapOf` has it, with its size in pixels. Null when that fails; the caller deletes it.
HBITMAP VeinImageBitmap(ID2D1Image *image, plain::Size size, float scale, SIZE *px);
}
#pragma clang diagnostic pop
}
