// What the Blood of this folder uses of its C++.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

// icon
/// The pixels of a picture in a file, at most `longest` pixels each way: their width and height, then their rows, premultiplied
/// blue, green, red and alpha. With a width and height of 0 the reason follows. Until the next call. picture/decode.cpp
plain::Reader VeinPixelsOfFile(const char *path, uint64_t length, uint32_t longest);

}
}
