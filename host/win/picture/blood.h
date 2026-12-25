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


/// Pictures by their source, for Blood: an object that holds one decoded picture, which the caller releases. `source` is what
/// `put_src` of vein/image.blood writes; `px` the box in pixels as `fit.bucket` gives it, 0, 0 for its own size; `fit`, `blur`,
/// `page`, `frames` and `screen` as `fit.Want` has them. For the main thread.
/// The one in memory already, or null.
IUnknown *VeinPicCached(const uint8_t *source, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen);
/// The same, and one that needs no download is read and decoded at once, for a drawing that cannot wait. Null for one of the
/// web that is not here yet.
IUnknown *VeinPicAtOnce(const uint8_t *source, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen);
/// Loads it off the main thread, together with others who want the same; `urgent` ones, which are on the screen, go first.
/// `got` hears once, later, on the main thread: the picture, or null and why. It holds nothing of `pic`: `win.own` it to keep
/// it. The load is called off when what this answers is released, and `got` is not called then; `data` is held until one of
/// the two.
IUnknown *VeinPicLoad(const uint8_t *source, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen, bool urgent,
                      void (*got)(IUnknown *data, IUnknown *pic, plain::Reader error), IUnknown *data);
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
/// Grows when a site has other headers: what came from the web is asked for again. `again` hears it then, on the main thread,
/// for as long as the app runs, and `data` is held as long.
uint32_t VeinPicEdition();
void VeinPicOnAgain(void (*again)(IUnknown *data), IUnknown *data);

/// For the component `image` (image_node.blood). The placeholder of a ThumbHash, else of a BlurHash: `got` hears on the main
/// thread, at once when it is kept, and not at all when the hash is none. It holds nothing of `pic`; `data` is held until then.
void VeinPicHashed(const char *thumb, uint64_t thumbLength, const char *blur, uint64_t blurLength, void (*got)(IUnknown *data, IUnknown *pic), IUnknown *data);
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

/// For web_win.blood. Runs `f` with `data` on a worker of load.cpp, the urgent ones first.
void VeinPicWork(bool urgent, void (*f)(uint64_t data), uint64_t data);
/// Runs `f` with `data` off the main thread, after all that was given to it before: the kept files are written so. The app waits
/// for it when it ends. From the main thread.
void VeinPicClerk(void (*f)(uint64_t data), uint64_t data);
/// Tells what `pics::fetch` was given, which `got` holds: the bytes, or none and why.
void VeinPicFetched(IUnknown *got, const uint8_t *bytes, uint64_t size, const char *error, uint64_t length);
/// Runs what `pics::clearDisk` was given, which `done` holds.
void VeinPicDone(IUnknown *done);
}
}
