// What C++ of other parts still uses of pictures: pixels as desktop/flat.cpp takes them, over a bits object of bits.blood, until it
// calls bits.blood itself. All the rest of pictures is Blood.
#pragma once
#include "../host.h"
#include "../blood.h"

namespace vein { struct OutText; }

namespace vein::pics {

// ---- Pixels: bits.blood. They wait for desktop/flat.cpp to call bits.blood.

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

/// Blue, green, red and alpha, a byte each, premultiplied, sRGB; rows without gaps, the top one first. It holds the bits object,
/// and never changes.
struct Pixels {
    /// What `bits.get()` and `if (p->bits)` ask of.
    struct Bits {
        const uint8_t *at = nullptr;
        const uint8_t *get() const { return at; }
        explicit operator bool() const { return at != nullptr; }
    };
    uint32_t w = 0, h = 0;
    Bits bits;
    /// Takes `bits`.
    explicit Pixels(IUnknown *bits) { it.Attach(bits); if (bits) this->bits.at = VeinBitsAt(bits, &w, &h); }
    size_t row() const { return size_t(w) * 4; }
    size_t size() const { return row() * h; }
private:
    Com<IUnknown> it;
};
using PixelsRef = std::shared_ptr<const Pixels>;
/// Pixels of a bits object, which they take; null for none.
inline PixelsRef pixelsOf(IUnknown *bits) {
    if (!bits) return nullptr;
    try { return std::make_shared<Pixels>(bits); } catch (...) { bits->Release(); return nullptr; }
}

/// Decodes the first picture of any file Windows can read, upright, no side longer than `longest` (0 for no limit). Null
/// when it cannot; `why` then says it. Any thread that has COM.
inline PixelsRef decoded(std::string_view file, uint32_t longest = 0, std::string *why = nullptr) {
    std::string words;
    PixelsRef p = pixelsOf(VeinBitsDecoded(file.data(), file.size(), longest, reinterpret_cast<OutText *>(&words)));
    if (!p && why) *why = words;
    return p;
}
}
