// Input methods, dictation, the emoji panel and the touch keyboard, through the Text Services Framework: input.blood.
// Plain typing does not come this way: it is WM_CHAR, in `Node::message`. On the UI thread.
#pragma once
#include <windows.h>

namespace vein::text {
extern "C" bool VeinTypingEats(const MSG *m);

/// Lets the input method have a key before anything else does. For the loop, with each message it got: true when that was all
/// there is to do with it.
inline bool eats(const MSG &m) { return VeinTypingEats(&m); }
}
