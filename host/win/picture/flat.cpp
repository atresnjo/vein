// The C++ side of blood.h, and what others call of svg.blood.
#include "blood.h"
#include "inside.h"

using namespace vein;

struct vein::HeldPixels { std::shared_ptr<pics::Pixels> it; };

static HeldPixels *held(std::shared_ptr<pics::Pixels> p) { return p ? new HeldPixels{std::move(p)} : nullptr; }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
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
HeldPixels *VeinPixelsOf(const uint8_t *file, uint64_t length, plain::Reader *why) {
    std::string words;
    auto p = pics::decoded({reinterpret_cast<const char *>(file), size_t(length)}, 0, &words);
    if (!p) *why = lend(words);
    return p ? new HeldPixels{std::const_pointer_cast<pics::Pixels>(p)} : nullptr;
}
plain::Reader VeinPixelsPng(const HeldPixels *p) { return lend(pics::png(*p->it)); }
HBITMAP VeinImageBitmap(ID2D1Image *image, plain::Size size, float scale, SIZE *px) {
    const auto p = pics::drawn(image, size, scale);
    if (!p) return nullptr;
    *px = {LONG(p->w), LONG(p->h)};
    return pics::bitmapOf(*p);
}

// What svg.blood has.
IUnknown *VeinSvgRead(const char *xml, uint64_t length, Size *size);
HeldPixels *VeinSvgDraw(IUnknown *svg, uint32_t w, uint32_t h);
ID2D1PathGeometry *VeinSvgPath(ID2D1Factory *factory, const char *d, uint64_t length);
}
#pragma clang diagnostic pop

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
