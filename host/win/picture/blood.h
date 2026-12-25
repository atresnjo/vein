// What the Blood of this folder uses of its C++: the pixels and pictures of picture.h, which C++ keeps, and a `Draw` for drawing
// into a picture. flat.cpp has the bodies.
#pragma once
#include "../blood.h"

namespace vein {
namespace pics { struct Pixels; class Pic; } // picture.h, whose own exports are Blood's and not for bind to read
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

/// New pixels, not cleared; null when there is no memory. They go back to C++ as they are, or to `VeinPixelsDrop`.
pics::Pixels *VeinPixelsNew(uint32_t w, uint32_t h);
void VeinPixelsDrop(pics::Pixels *p);
/// Where its bytes are, null for none; and its size.
uint8_t *VeinPixelsBits(const pics::Pixels *p, uint32_t *w, uint32_t *h);

/// How many frames a picture has, and one of them. The picture keeps them.
uint64_t VeinPicFrames(const pics::Pic *p);
const pics::Pixels *VeinPicFrame(const pics::Pic *p, uint64_t i);

/// A picture that decode.blood makes, `pixels` its source's own size, `scale` its pixels a point, `whole` when no larger one is
/// to be had; `duration` of a round and `loops` rounds (0 for ever) of an animation, 0 and 0 for a still one. Null when there is
/// no memory. It goes to `VeinPicHeld` when its frames are in.
pics::Pic *VeinPicMake(plain::Size pixels, float scale, bool whole, double duration, uint32_t loops);
/// Its next frame, which it takes, and when that begins: below 0 for a still one, which has no starts.
void VeinPicPut(pics::Pic *p, pics::Pixels *frame, double start);
/// The picture as an object, as `VeinPicCached` answers one; it takes `p`. The caller releases it; null when there is no memory.
IUnknown *VeinPicHeld(pics::Pic *p);

/// What the head of a bitmap's file says of its picture, for `pics::headOf`: its size upright, its frames, whether it moves, and
/// whether it is of a kind that is decoded at a part of its size.
struct HeadSeen { uint32_t w, h, frames; bool moves, lossy; };

/// What a node draws with, for a picture drawn with `dc` at `scale` pixels a point: no window, opacity 1, 0, 0 at the top left.
/// The caller frees it.
Draw *VeinPictureDraw(ID2D1DeviceContext *dc, float scale);
void VeinPictureDrawFree(Draw *d);
/// Runs what `pics::drawn` was given, a `const std::function<void(Draw &)> *`; and what `Easel::paint` was, a
/// `const std::function<void()> *`.
void VeinPicturePaint(Draw *d, const void *paint);
void VeinPictureRun(const void *run);


/// A decoded picture for Blood: an object that holds one `Pic`, which C++ keeps, as loading.blood and decode.blood make them. The
/// caller releases it. For the main thread but where it says otherwise.
/// Its own size, in pixels and in points; the bytes of its frames.
plain::Size VeinPicPixels(IUnknown *pic);
plain::Size VeinPicPoints(IUnknown *pic);
uint64_t VeinPicCost(IUnknown *pic);
/// Whether nothing holds the picture but this object, and nothing holds the object but its one reference: no cache and no
/// one else.
bool VeinPicAlone(IUnknown *pic);
/// The frame to show so many seconds after it began, 0 for a still one.
uint64_t VeinPicFrameAt(IUnknown *pic, double seconds);
/// What `VeinPicFrames` and `VeinPicFrame` read.
const pics::Pic *VeinPicOf(IUnknown *pic);
/// Draws a frame stretched into `to`, as `fit.placed` gives it, with the transform `dc` has. Nothing while it has no bitmap.
void VeinPicDraw(IUnknown *pic, ID2D1DeviceContext *dc, uint64_t frame, plain::Rect to, float opacity);

/// For the component `image` (image_node.blood).
/// Whether an address of the web is of that site.
bool VeinPicOfSite(const char *url, uint64_t urlLength, const char *site, uint64_t siteLength);
/// What it asks of a picture besides its size.
struct PicFacts {
    uint64_t frames;  // at least 1
    uint64_t starts;  // how many frames have a start
    double duration;  // of one round in seconds, 0 for a still one
    uint32_t loops;   // rounds, 0 for ever
    float scale;      // its pixels a point
    bool whole;       // decoded at its own size: no larger one is to be had
};
/// Fills `out`, and answers where the starts of its frames lie, in seconds: the picture keeps them. Null for no picture.
const double *VeinPicFacts(IUnknown *pic, PicFacts *out);

/// Pixels as they go through Blood to svg.blood: who gets one frees it.
struct HeldPixels;
/// What `draw` draws with an `Easel`, `w` by `h` pixels; null when that fails.
HeldPixels *VeinEaselPaint(uint32_t w, uint32_t h, void (*draw)(ID2D1DeviceContext *dc, ID2D1Device *device, ID2D1Factory1 *factory, IUnknown *state), IUnknown *state);
/// The picture in a file of pixels, no side longer than `LONGEST`; null for none. Any thread that has COM.
HeldPixels *VeinPixelsRead(const uint8_t *file, uint64_t length);
/// Where the pixels are, as `Pixels` has them.
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h);
void VeinPixelsFree(HeldPixels *p);
/// Its pixels as `VeinPixelsNew` gives them, without a copy; it takes `p`. Null for none.
pics::Pixels *VeinPixelsOut(HeldPixels *p);

/// For web_win.blood: runs `f` with `data` off the main thread, after all that was given to it before: the kept files are written
/// so. The app waits for it when it ends. From the main thread. It is `sys::Queue` of system.h, which is C++ still.
void VeinPicClerk(void (*f)(uint64_t data), uint64_t data);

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
