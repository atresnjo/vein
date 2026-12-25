// What Blood uses of draw.h.
#pragma once
#include "../blood.h"

namespace vein {
/// How one line of words measures, as `art::Said` has it: `lead` is how far in its layout begins.
struct ArtSaid { float width, height, base, lead; };

extern "C" {
/// A linear gradient from `from` to `to`, as `art::linear` makes one. `stops` are five floats each: red, green, blue, alpha,
/// and where it lies from 0 to 1. Null for none; the caller releases it.
ID2D1Brush *VeinArtLinear(ID2D1DeviceContext *dc, const char *stops, uint64_t length, plain::Point from, plain::Point to);
/// The same out from `middle`, as `art::radial` makes one.
ID2D1Brush *VeinArtRadial(ID2D1DeviceContext *dc, const char *stops, uint64_t length, plain::Point middle, float radius);
/// One line of words as `art::say` sets it, set as the texts around it are, with an ellipsis where it is wider than `most` unless
/// that is 0; null where it has no layout. The caller releases it; it is drawn at its place less `out->lead`.
IDWriteTextLayout *VeinArtSay(const char *words, uint64_t length, float size, uint32_t weight, bool mono, float most, ArtSaid *out);
/// One line of words in `family` as a text sets it, which the system's fonts help out with, and how far its baseline is from its
/// top; null where it has no layout. The caller releases it. glyph.blood
IDWriteTextLayout *VeinArtSayIn(const char *family, uint64_t familyLength, const char *words, uint64_t length, float size, float *baseline);
}
}
