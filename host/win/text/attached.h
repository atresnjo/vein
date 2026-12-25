// Pictures among words: loaded once for all texts that show them, which hear when one is there (`ON_ATTACHED`).
#pragma once
#include "../picture/picture.h"

namespace vein::text {
/// What there is now of a picture for a box of `size` points, or null. The text in `slot` hears when it loaded; 0 only looks.
pics::PicRef attached(const pics::Source &src, Size size, uint32_t slot);
}
