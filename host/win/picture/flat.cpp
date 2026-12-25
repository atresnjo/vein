// The C++ side of blood.h: thin entries over pic.blood and bits.blood for Blood of other parts that has not switched yet, a `Draw`
// for drawing into a picture, and the clerk of web_win.blood. Each says what it waits for.
#include "blood.h"
#include "picture.h"
#include "../system/system.h"
#include <d2d1_1helper.h>

using namespace vein;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
// Waits for core: a `Draw` made in Blood.
Draw *VeinPictureDraw(ID2D1DeviceContext *dc, float scale) { return new (std::nothrow) Draw{dc, nullptr, scale, 1, D2D1::Matrix3x2F::Identity(), true}; }
void VeinPictureDrawFree(Draw *d) { delete d; }
// Waits for desktop: `pics::drawn` in its C++.
void VeinPicturePaint(Draw *d, const void *paint) {
    try { (*static_cast<const std::function<void(Draw &)> *>(paint))(*d); } catch (...) {}
}

// Waits for system: its queue in Blood.
void VeinPicClerk(void (*f)(uint64_t data), uint64_t data) {
    static auto &clerk = *new sys::Queue; // a queue of its own: what is kept waits for no other file work, nor holds it up
    clerk.run([f, data] { f(data); });
}

// Wait for drop (board.blood, carry.blood) to call bits.blood. A `HeldPixels` is a bits object.
HeldPixels *VeinPixelsOf(const uint8_t *file, uint64_t length, plain::Reader *why) {
    std::string words;
    IUnknown *b = pics::VeinBitsDecoded(reinterpret_cast<const char *>(file), length, 0, out(words));
    if (!b) *why = lend(words);
    return reinterpret_cast<HeldPixels *>(b);
}
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h) {
    *w = *h = 0;
    return p ? pics::VeinBitsAt(reinterpret_cast<IUnknown *>(const_cast<HeldPixels *>(p)), w, h) : nullptr;
}
void VeinPixelsFree(HeldPixels *p) { if (p) reinterpret_cast<IUnknown *>(p)->Release(); }
plain::Reader VeinPixelsPng(const HeldPixels *p) {
    std::string file;
    if (p) pics::VeinBitsPng(reinterpret_cast<IUnknown *>(const_cast<HeldPixels *>(p)), out(file));
    return lend(std::move(file));
}
HBITMAP VeinImageBitmap(ID2D1Image *image, plain::Size size, float scale, SIZE *px) {
    Com<IUnknown> b;
    b.Attach(pics::VeinBitsOfImage(image, size, scale));
    if (!b) return nullptr;
    uint32_t w = 0, h = 0;
    pics::VeinBitsAt(b.Get(), &w, &h);
    *px = {LONG(w), LONG(h)};
    return pics::VeinBitsBitmap(b.Get());
}
}
#pragma clang diagnostic pop

// For desktop/icon.blood until it calls `bits.drawn`: the handle is the bits object.
extern "C" uint8_t *vein::VeinPixelsBits(const pics::Pixels *p, uint32_t *w, uint32_t *h) {
    *w = *h = 0;
    return p ? const_cast<uint8_t *>(pics::VeinBitsAt(reinterpret_cast<IUnknown *>(const_cast<pics::Pixels *>(p)), w, h)) : nullptr;
}
extern "C" void vein::VeinPixelsDrop(pics::Pixels *p) { if (p) reinterpret_cast<IUnknown *>(p)->Release(); }
