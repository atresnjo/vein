// What C++ still takes of settings_hello.blood: desktop/app.cpp names the app's mutex with a digest.
#pragma once
#include "system.h"
#include "../blood.h"

extern "C" {
void VeinDigest(const uint8_t *bytes, uint64_t length, vein::OutText *out);
}

namespace vein::sys {

/// SHA-256, 32 bytes. Any thread.
inline std::string digest(std::string_view bytes) {
    std::string s;
    VeinDigest(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), out(s));
    return s;
}
inline std::string hexed(std::string_view bytes) {
    std::string s;
    for (char c : bytes) { s += "0123456789abcdef"[uint8_t(c) >> 4]; s += "0123456789abcdef"[c & 15]; }
    return s;
}

}
