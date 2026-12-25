// What the core's Blood uses of the core's C++ and of the parts it uses, which ../blood.h does not have. The functions are
// in flat_*.cpp beside it.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

// ---- main.blood and time.blood

/// What the parts of C++ that `run` starts are, in their order.
void VeinStartCrashReports();
bool VeinBegins();
void VeinStartDevices();
void VeinStartWindows();
void VeinOpenMain();
void VeinStartLoop();
void VeinShowMain();
void VeinCloseAll();
void VeinEnds();
/// A message is being handled from true to false: `Handling` of core.h.
void VeinHandling(bool begins);
bool VeinDrawWindows();

// ---- monitor.blood

/// How many nodes there are.
uint64_t VeinNodeCount();
/// For the performance monitor: what the Task Manager shows as the app's memory, and the screen's refreshes a second, 0
/// unknown. C++ until Blood can have the structs: DWM_TIMING_INFO is packed, and PROCESS_MEMORY_COUNTERS_EX2 goes where the
/// smaller PROCESS_MEMORY_COUNTERS is declared.
uint64_t VeinFootprint();
double VeinRefreshes();

// ---- script.blood

/// Writes to where the log goes, without its "vein: ".
void VeinSayPlainly(const char *text, uint64_t length);
bool VeinQuitting();
/// The app's first window, null before it is there.
Window *VeinMainWindow();
/// Whether a window of the core's was shown, even when it is minimized now.
bool VeinWindowShows(const Window *w);
/// What a window shows, as a PNG, without the visuals of other devices.
plain::Reader VeinWindowPicture(Window *w);
/// Does the verb of a script that was registered with `onVerb` or `host.on_verb`; false when none has that name. `words` is a
/// list, the verb first.
bool VeinScriptVerb(const uint8_t *words, uint64_t length);
/// What Blood said of a node and what it says itself, together (`access::aboutOf`), until the next call: `VeinAboutText` reads it.
const access::About *VeinAboutOf(Node *n);
/// What `axPieces` answers: how many, then of each its part and its node as two `u32`s, low first.
plain::Reader VeinPieces(Node *n, uint32_t part);
/// Of words: what a range has, in UTF-8; its rectangles, how many and then x, y, w, h of each; and how it looks at a place,
/// as `script.blood` reads it.
plain::Reader VeinWordsSlice(access::Words *w, uint32_t at, uint32_t length);
plain::Reader VeinWordsRects(access::Words *w, uint32_t at, uint32_t length);
plain::Reader VeinWordsType(access::Words *w, uint32_t at);
/// Every element of a window, a line each (`access::outlineOf`).
plain::Reader VeinOutlineOf(Window *w);
// ---- work.blood

/// The app's code that knows a job which is asked for now, and that code at work with one, on any thread: what it made, or
/// ~0 for nothing. `vein dev` puts itself in between. A trap in the app's code is seen to in there.
uint64_t VeinCodeNow();
uint64_t VeinCodeWork(uint64_t code, const uint8_t *said, uint64_t length);
/// Events are heard again after a trap, so what they name has to stay.
bool VeinCodeKept();

// ---- use/dev.blood, only with --dev: use/dev.cpp has these

/// The trap that `VeinAppTrap` told of is seen to: the app's code can be called again.
void VeinAppTrapOver();
/// Tells the app where it is once more, changed or not.
void VeinTellWhere();

// ---- scroll.blood

/// Whether the pointer meets `n` at `p`, in its own points, its slop included.
bool VeinNodeInside(Node *n, plain::Point p);
/// Calls `f(data)`: a callback `void (*)(IUnknown *)` that C++ handed over with its state, kept as a number.
void VeinRunHeld(uint64_t f, IUnknown *data);

// ---- app.blood

/// Draws every window again, when the app chose to look light or dark; and their title bars follow.
void VeinRedrawAll();
void VeinTitleBarsFollow();

// ---- pointer.blood

/// Whether a look of its own follows the pointer and shows its states, S_WITHIN among them (`hasLooks` of node.cpp).
bool VeinPointerHasLooks(const Node *n);
/// Whether a press `y` points down a window moves it, where nothing in it takes the press: it drags from anywhere, or
/// that is its own title bar with the buttons in it.
bool VeinPointerOnBar(Window *w, float y);

// ---- focus.blood and keys.blood

/// What has the keyboard in a window of the core's, null for none; and whether the window has it.
void VeinWinSetFocused(Window *w, Node *n);
void VeinWinSetKey(Window *w, bool on);
/// A key to hand on, until `VeinKeyFree`.
Key *VeinKeyNew(uint32_t vk, uint32_t scan, bool down, bool repeat, uint32_t mods, const char *chord, uint64_t length);
void VeinKeyFree(Key *k);
}
}
