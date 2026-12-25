// The C++ side of blood.h: thin entries over bits.blood for the Blood of drop, until it calls bits.blood itself.
#include "blood.h"
#include <d2d1_1helper.h>

// bits.blood's
namespace vein::pics {
extern "C" {
/// Where the pixels of a bits object are, and its size; null for none. They are there for as long as it is.
uint8_t const *VeinBitsAt(IUnknown *bits, uint32_t *w, uint32_t *h);
/// The first picture of any file Windows can read, upright, no side longer than `longest` (0 for no limit), as a bits object, which
/// the caller releases; null and `why` when it cannot. Any thread that has COM.
IUnknown *VeinBitsDecoded(const char *file, uint64_t length, uint32_t longest, OutText *why);
/// A PNG of them into `out`, nothing when that fails. Any thread that has COM.
void VeinBitsPng(IUnknown *bits, OutText *out);
/// An image drawn into `size` points at `scale` pixels a point, as a bits object, which the caller releases; null when that fails.
IUnknown *VeinBitsOfImage(ID2D1Image *image, plain::Size size, float scale);
/// A bitmap of them for the shell's drag image, the caller's to delete; null when that fails.
HBITMAP VeinBitsBitmap(IUnknown *bits);
}
}

using namespace vein;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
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
