// What the core's Blood uses of the core's C++ and of the parts it uses, which ../blood.h does not have. The functions are
// in flat_*.cpp beside it.
#pragma once
#include "../blood.h"
#include "crash.h"

namespace vein {
extern "C" {

// ---- monitor.blood

/// Of the environment, UTF-8; empty when there is none.
plain::Reader VeinVariable(const char *name, uint64_t length);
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

// ---- paint.blood

/// `Node::last`: what a node covered in its window when it was drawn last, with all in it and by itself; the sheets it
/// begins and ends in; whether it asked to be drawn, was ever marked, draws anything, and has a border or decorations to
/// draw last.
struct Covered { Rect all, own; uint32_t from, to; bool touched, known, paints, edged; };
void VeinCoveredOf(const Node *n, Covered *out);
void VeinSetCovered(Node *n, const Covered *c);
/// How a node is drawn now, `around` being the matrix it lies in (`stand` of draw.cpp): false when neither it nor anything in it
/// is. Its matrix to the window, its own opacity, how far it draws outside; and of how it looks the width of its border and
/// ring and how opaque its fill is.
struct Stood { Matrix at; float own, reach, width, ring, fill; };
bool VeinStandOf(Node *n, const Matrix *around, Stood *out);
/// Its decorations: how many; how far around it the farthest reads what lies below, -1 for none; whether one draws over
/// `part` (its own points) last.
uint32_t VeinDecorCount(const Node *n);
float VeinDecorsRead(Node *n);
bool VeinDecorsTop(Node *n, const Rect *part);
/// What a window of the core's is for its painter: pixels of its client area, how many views see through it, the system's
/// backdrop behind it and in a view, whether it has buttons of its own and where they are, and whether a node in it asked
/// for the backdrop.
struct Painted { SIZE pixels; int32_t seeing; bool glass, viewed, buttons, wantsGlass; Rect strip; };
void VeinWinPainted(Window *w, Painted *out);
/// It draws at the next frame; it has the system draw its backdrop.
void VeinWinWake(Window *w);
void VeinWinBackdrop(Window *w);
/// Draws a window's tree into `part` of what `gfx().dc` draws on, at `dots` pixels a point, for `sheet` of it (-1 for all of
/// it); with the buttons of its title bar over it.
void VeinPaintTree(Window *w, float dots, int32_t sheet, plain::Rect part, bool buttons);
/// The device is gone: all of them are made again (`lostDevice` of draw.cpp).
void VeinLostDevice(HRESULT why);
/// A window is being drawn from `true` to `false` (`Drawing` of core.h): what Blood hears waits until it is done.
void VeinDrawingBusy(bool on);
}
}
