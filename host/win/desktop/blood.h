// What the Blood of this folder uses of its C++.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

// icon
/// The pixels of the picture in the bytes of a file, at most `longest` pixels each way: their width and height, then their rows,
/// premultiplied blue, green, red and alpha. With a width and height of 0 the reason follows. Until the next call. pics::decoded
plain::Reader VeinPixelsOfBytes(const uint8_t *file, uint64_t length, uint32_t longest);

}
}
