// What the Blood of this folder uses of its C++: the pixels and pictures of picture.h, which C++ keeps, and a `Draw` for drawing
// into a picture. flat.cpp has the bodies.
#pragma once
#include "../blood.h"

namespace vein {
namespace pics { struct Pixels; class Pic; } // picture.h, whose own exports are Blood's and not for bind to read
extern "C" {

/// New pixels, not cleared; null when there is no memory. They go back to C++ as they are, or to `VeinPixelsDrop`.
pics::Pixels *VeinPixelsNew(uint32_t w, uint32_t h);
void VeinPixelsDrop(pics::Pixels *p);
/// Where its bytes are, null for none; and its size.
uint8_t *VeinPixelsBits(const pics::Pixels *p, uint32_t *w, uint32_t *h);

/// How many frames a picture has, and one of them. The picture keeps them.
uint64_t VeinPicFrames(const pics::Pic *p);
const pics::Pixels *VeinPicFrame(const pics::Pic *p, uint64_t i);

/// What a node draws with, for a picture drawn with `dc` at `scale` pixels a point: no window, opacity 1, 0, 0 at the top left.
/// The caller frees it.
Draw *VeinPictureDraw(ID2D1DeviceContext *dc, float scale);
void VeinPictureDrawFree(Draw *d);
/// Runs what `pics::drawn` was given, a `const std::function<void(Draw &)> *`; and what `Easel::paint` was, a
/// `const std::function<void()> *`.
void VeinPicturePaint(Draw *d, const void *paint);
void VeinPictureRun(const void *run);


/// Pixels as they go through Blood to svg.blood: who gets one frees it.
struct HeldPixels;
/// What `draw` draws with an `Easel`, `w` by `h` pixels; null when that fails.
HeldPixels *VeinEaselPaint(uint32_t w, uint32_t h, void (*draw)(ID2D1DeviceContext *dc, ID2D1Device *device, ID2D1Factory1 *factory, IUnknown *state), IUnknown *state);
/// The picture in a file of pixels, no side longer than `LONGEST`; null for none. Any thread that has COM.
HeldPixels *VeinPixelsRead(const uint8_t *file, uint64_t length);
/// Where the pixels are, as `Pixels` has them.
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h);
void VeinPixelsFree(HeldPixels *p);
}
}
