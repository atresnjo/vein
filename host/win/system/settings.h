// What settings.cpp keeps and what settings_hello.cpp asks of the user, for each other and for who else needs it.
#pragma once
#include "system.h"

namespace vein::sys {

/// SHA-256, 32 bytes. Any thread.
std::string digest(std::string_view bytes);
std::string hexed(std::string_view bytes);
/// So many bytes nobody can guess.
std::string randomBytes(size_t n);

/// Encrypts so that only Windows Hello opens it again, on this computer: the key comes out of what the user's own key of
/// Windows signs, which it does only once the user showed a face, a finger or the PIN. It asks here too. Off the main thread;
/// nothing, and why, when the user or Windows says no.
std::optional<std::string> lockedToOwner(std::string_view open, Failure &why);
std::optional<std::string> openedByOwner(std::string_view locked, Failure &why);

}
