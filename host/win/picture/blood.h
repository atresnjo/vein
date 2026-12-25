// What the Blood of other parts and of this folder still uses of this folder's C++: thin entries over the Blood of pic.blood and
// bits.blood for what has not moved yet, a `Draw` for drawing into a picture, and the queue of system.h. flat.cpp has the bodies,
// each with what it waits for.
#pragma once
#include "../blood.h"

namespace vein {
namespace pics { struct Pixels; } // the old handle of pixels, which is the bits object now
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

/// For desktop/icon.blood until it calls `bits.drawn`: pixels of `pixels.drawn` under their old handle, which is the bits object.
uint8_t *VeinPixelsBits(const pics::Pixels *p, uint32_t *w, uint32_t *h);
void VeinPixelsDrop(pics::Pixels *p);

/// What a node draws with, for a picture drawn with `dc` at `scale` pixels a point: no window, opacity 1, 0, 0 at the top left.
/// The caller frees it. For bits.blood's `drawn`, until core gives a way to make a `Draw` in Blood.
Draw *VeinPictureDraw(ID2D1DeviceContext *dc, float scale);
void VeinPictureDrawFree(Draw *d);
/// Runs what `pics::drawn` was given, a `const std::function<void(Draw &)> *`, for as long as desktop's C++ calls that.
void VeinPicturePaint(Draw *d, const void *paint);

/// For web_win.blood: runs `f` with `data` off the main thread, after all that was given to it before: the kept files are written
/// so. The app waits for it when it ends. From the main thread. It is `sys::Queue` of system.h, which is C++ still.
void VeinPicClerk(void (*f)(uint64_t data), uint64_t data);

// The clipboard and drags: drop/board.blood, carry.blood, until they call bits.blood themselves.
/// A bits object of bits.blood, which who gets it frees with `VeinPixelsFree`.
struct HeldPixels;
/// The picture in a file at its own size; null for none, and `why`, which is lent. Any thread that has COM.
HeldPixels *VeinPixelsOf(const uint8_t *file, uint64_t length, plain::Reader *why);
/// Where its pixels are, as bits.blood has them, and its size.
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h);
void VeinPixelsFree(HeldPixels *p);
/// They as a file, of no bytes when that fails. Any thread that has COM.
plain::Reader VeinPixelsPng(const HeldPixels *p);
/// `image` drawn as `bits.of_image` and made a bitmap as `bits.hbitmap`, with its size in pixels. Null when that fails; the caller
/// deletes it.
HBITMAP VeinImageBitmap(ID2D1Image *image, plain::Size size, float scale, SIZE *px);
}
#pragma clang diagnostic pop
}
