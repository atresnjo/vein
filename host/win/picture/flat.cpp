// The C++ side of blood.h: the pixels and pictures that C++ keeps and what it hands them to draw, for pixels.blood and
// easel.blood; and what svg.blood uses, and what others call of it.
#include "blood.h"
#include "inside.h"
#include <d2d1_1helper.h>

namespace vein {
using pics::Pixels;
using pics::Pic;

extern "C" Pixels *VeinPixelsNew(uint32_t w, uint32_t h) {
    auto *p = new (std::nothrow) Pixels(w, h);
    if (p && !p->bits) { delete p; return nullptr; }
    return p;
}
extern "C" void VeinPixelsDrop(Pixels *p) { delete p; }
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


using namespace vein;

struct vein::HeldPixels { std::shared_ptr<pics::Pixels> it; };

static HeldPixels *held(std::shared_ptr<pics::Pixels> p) { return p ? new HeldPixels{std::move(p)} : nullptr; }

extern "C" {
HeldPixels *VeinEaselPaint(uint32_t w, uint32_t h, void (*draw)(ID2D1DeviceContext *, ID2D1Device *, ID2D1Factory1 *, IUnknown *), IUnknown *state) {
    pics::Easel e;
    return e ? held(e.paint(w, h, [&] { draw(e.dc, e.device, e.factory, state); })) : nullptr;
}
HeldPixels *VeinPixelsRead(const uint8_t *file, uint64_t length) {
    const std::string_view bytes(reinterpret_cast<const char *>(file), size_t(length));
    std::string why;
    const auto head = pics::headOf(bytes, why);
    if (!head || !head->w || !head->h) return nullptr;
    return held(pics::shrunk(bytes, std::min(1.0, double(pics::LONGEST) / std::max(head->w, head->h)), why));
}
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h) { *w = p->it->w; *h = p->it->h; return p->it->bits.get(); }
void VeinPixelsFree(HeldPixels *p) { delete p; }

// What svg.blood has.
IUnknown *VeinSvgRead(const char *xml, uint64_t length, Size *size);
HeldPixels *VeinSvgDraw(IUnknown *svg, uint32_t w, uint32_t h);
ID2D1PathGeometry *VeinSvgPath(ID2D1Factory *factory, const char *d, uint64_t length);
}

namespace vein::pics {
std::unique_ptr<Svg> Svg::read(std::string_view xml) {
    auto s = std::make_unique<Svg>();
    s->code.Attach(VeinSvgRead(xml.data(), xml.size(), &s->size));
    return s->code ? std::move(s) : nullptr;
}
std::shared_ptr<Pixels> Svg::draw(uint32_t w, uint32_t h) {
    const std::unique_ptr<HeldPixels> p(VeinSvgDraw(code.Get(), w, h));
    return p ? p->it : nullptr;
}
Com<ID2D1PathGeometry> svgPath(ID2D1Factory *factory, std::string_view d) {
    Com<ID2D1PathGeometry> g;
    g.Attach(VeinSvgPath(factory, d.data(), d.size()));
    return g;
}
}
