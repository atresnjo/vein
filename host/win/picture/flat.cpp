// The C++ side of blood.h: thin entries over bits.blood for the Blood of drop, until board.blood and carry.blood call bits.blood
// themselves. Then this file and blood.h go.
#include "blood.h"

using namespace vein;

// bits.blood: a bits object is an object of COM's that holds pixels, BGRA, premultiplied, rows without gaps, the top one first.
extern "C" {
uint8_t const *VeinBitsAt(IUnknown *bits, uint32_t *w, uint32_t *h);
IUnknown *VeinBitsDecoded(const char *file, uint64_t length, uint32_t longest, OutText *why);
void VeinBitsPng(IUnknown *bits, OutText *out);
IUnknown *VeinBitsOfImage(ID2D1Image *image, plain::Size size, float scale);
HBITMAP VeinBitsBitmap(IUnknown *bits);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
// Wait for drop (board.blood, carry.blood) to call bits.blood. A `HeldPixels` is a bits object.
HeldPixels *VeinPixelsOf(const uint8_t *file, uint64_t length, plain::Reader *why) {
    std::string words;
    IUnknown *b = VeinBitsDecoded(reinterpret_cast<const char *>(file), length, 0, out(words));
    if (!b) *why = lend(words);
    return reinterpret_cast<HeldPixels *>(b);
}
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h) {
    *w = *h = 0;
    return p ? VeinBitsAt(reinterpret_cast<IUnknown *>(const_cast<HeldPixels *>(p)), w, h) : nullptr;
}
void VeinPixelsFree(HeldPixels *p) { if (p) reinterpret_cast<IUnknown *>(p)->Release(); }
plain::Reader VeinPixelsPng(const HeldPixels *p) {
    std::string file;
    if (p) VeinBitsPng(reinterpret_cast<IUnknown *>(const_cast<HeldPixels *>(p)), out(file));
    return lend(std::move(file));
}
HBITMAP VeinImageBitmap(ID2D1Image *image, plain::Size size, float scale, SIZE *px) {
    Com<IUnknown> b;
    b.Attach(VeinBitsOfImage(image, size, scale));
    if (!b) return nullptr;
    uint32_t w = 0, h = 0;
    VeinBitsAt(b.Get(), &w, &h);
    *px = {LONG(w), LONG(h)};
    return VeinBitsBitmap(b.Get());
}
}
#pragma clang diagnostic pop
