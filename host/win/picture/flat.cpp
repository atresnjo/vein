// The C++ side of pixels.blood and easel.blood: the pixels and pictures that C++ keeps, and what it hands them to draw. It
// goes when the last of the C++ that uses them is Blood.
#include "blood.h"
#include <d2d1_1helper.h>

namespace vein {
using pics::Pixels;
using pics::Pic;

extern "C" Pixels *VeinPixelsNew(uint32_t w, uint32_t h) {
    auto *p = new (std::nothrow) Pixels(w, h);
    if (p && !p->bits) { delete p; return nullptr; }
    return p;
}
extern "C" void VeinPixelsFree(Pixels *p) { delete p; }
extern "C" uint8_t *VeinPixelsBits(const Pixels *p, uint32_t *w, uint32_t *h) {
    *w = p ? p->w : 0;
    *h = p ? p->h : 0;
    return p ? p->bits.get() : nullptr;
}

extern "C" uint64_t VeinPicFrames(const Pic *p) { return p->frames.size(); }
extern "C" const Pixels *VeinPicFrame(const Pic *p, uint64_t i) { return i < p->frames.size() ? p->frames[i].get() : nullptr; }

extern "C" Draw *VeinPictureDraw(ID2D1DeviceContext *dc, float scale) { return new (std::nothrow) Draw{dc, nullptr, scale, 1, D2D1::Matrix3x2F::Identity(), true}; }
extern "C" void VeinPictureDrawFree(Draw *d) { delete d; }
extern "C" void VeinPicturePaint(Draw *d, const void *paint) {
    try { (*static_cast<const std::function<void(Draw &)> *>(paint))(*d); } catch (...) {}
}
extern "C" void VeinPictureRun(const void *run) {
    try { (*static_cast<const std::function<void()> *>(run))(); } catch (...) {}
}
}
