// What the Blood of this folder uses of its C++: the pixels and pictures of picture.h, which C++ keeps, and a `Draw` for drawing
// into a picture. flat.cpp has the bodies.
#pragma once
#include "../blood.h"
#include "picture.h"

namespace vein {
extern "C" {

/// New pixels, not cleared; null when there is no memory. They go back to C++ as they are, or to `VeinPixelsFree`.
pics::Pixels *VeinPixelsNew(uint32_t w, uint32_t h);
void VeinPixelsFree(pics::Pixels *p);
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

}
}
