// What host/win/text/layout.blood uses of the C++: pictures among words, which attached.cpp loads. The exports of
// layout.blood are declared in layout.h; flat_layout.cpp has these bodies.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// The picture of a source (as text/style.blood reads one) for a box of `w` by `h` points: what there is of it now, for the
/// caller to release, or null. The text in `slot` hears when it has loaded (`ON_ATTACHED`); 0 only looks. `pixels` gets the
/// picture's own size, 0, 0 while there is none.
IUnknown *VeinTextAttached(const uint8_t *source, uint64_t length, float w, float h, uint32_t slot, plain::Size *pixels);
/// Draws a picture that `VeinTextAttached` gave as large as it fits in a box, in the middle.
void VeinTextPictureDraw(IUnknown *picture, ID2D1DeviceContext *dc, float x, float y, float w, float h);
}
}
