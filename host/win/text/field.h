// What an Edit menu has, in the order of `ActsCalls::act` (../blood.h). The nodes that have one say so with `ActsCalls`, which
// access/speakers.blood finds.
#pragma once
#include "../host.h"

namespace vein::text {

/// What an Edit menu has.
enum class Act { Undo, Redo, Cut, Copy, Paste, Delete, SelectAll };
}
