// What settings.cpp keeps and what settings_hello.blood asks of the user, for each other and for who else needs it.
#pragma once
#include "system.h"
#include "../blood.h"

extern "C" {
void VeinDigest(const uint8_t *bytes, uint64_t length, vein::OutText *out);
int32_t VeinLockedToOwner(const uint8_t *open, uint64_t length, vein::OutText *out, vein::OutText *why);
int32_t VeinOpenedByOwner(const uint8_t *locked, uint64_t length, vein::OutText *out, vein::OutText *why);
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

/// Encrypts so that only Windows Hello opens it again, on this computer: the key comes out of what the user's own key of
/// Windows signs, which it does only once the user showed a face, a finger or the PIN. It asks here too. Off the main thread;
/// nothing, and why, when the user or Windows says no.
inline std::optional<std::string> lockedToOwner(std::string_view open, Failure &why) {
    std::string s;
    why.outcome = VeinLockedToOwner(reinterpret_cast<const uint8_t *>(open.data()), open.size(), out(s), out(why.words));
    return why.outcome == DONE ? std::optional(std::move(s)) : std::nullopt;
}
inline std::optional<std::string> openedByOwner(std::string_view locked, Failure &why) {
    std::string s;
    why.outcome = VeinOpenedByOwner(reinterpret_cast<const uint8_t *>(locked.data()), locked.size(), out(s), out(why.words));
    return why.outcome == DONE ? std::optional(std::move(s)) : std::nullopt;
}

}
