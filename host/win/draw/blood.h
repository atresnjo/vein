// What Blood uses of draw.h.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// A linear gradient from `from` to `to`, as `art::linear` makes one. `stops` are five floats each: red, green, blue, alpha,
/// and where it lies from 0 to 1. Null for none; the caller releases it.
ID2D1Brush *VeinArtLinear(ID2D1DeviceContext *dc, const char *stops, uint64_t length, plain::Point from, plain::Point to);
}
}
