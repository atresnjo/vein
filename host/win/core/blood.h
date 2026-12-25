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

// ---- loop.blood. First what it asks of the C++

/// The `VEIN_LOAD`s of the host's C++, which only registered until now, one after the other.
void VeinLoads();
/// A plain box, and the end of any node.
Node *VeinNodeNew();
void VeinNodeDelete(Node *n);
/// `Node::children`: one in at a place, one out, and all of them anew.
void VeinNodePutChild(Node *n, uint32_t at, Node *child);
void VeinNodeTakeChild(Node *n, Node *child);
void VeinNodeSetChildren(Node *n, const uint64_t *all, uint64_t count);
/// Tells what the parts keep on a node that it leaves.
void VeinExtrasGone(Node *n);
/// `n` goes out of a window of the core's: what lies there draws again.
void VeinWinLeft(Window *w, Node *n);
/// What Blood is told of where it is; the title of the app's first window; and windows that changed in this batch are shown.
plain::Reader VeinEnvironment();
void VeinSetTitle(const char *title, uint64_t length);
void VeinWindowsCommitted();

// And what others ask of it.

/// How many nodes there are; and a node without a slot that is destroyed is found no more.
uint64_t VeinNodeCount();
void VeinNodeForgotten(const Node *n);
/// `f` with its data, once nothing is under way that may still be at work with what it ends.
void VeinWhenIdle(void (*f)(IUnknown *data), IUnknown *data);
/// As those in ../blood.h, for C++: `data` comes last, and stays.
void VeinOnFacetHeld(uint32_t id, void (*f)(uint32_t slot, Node *n, plain::Reader bytes, void *data), void *data);
void VeinOnKindHeld(uint32_t kind, Node *(*make)(uint32_t slot, uint32_t parent, void *data), void *data);
void VeinOnCallHeld(const char *name, uint64_t length, void (*f)(uint32_t request, plain::Reader args, void *data), void *data);
void VeinOnSourceHeld(const char *name, uint64_t length, IUnknown *(*start)(uint32_t slot, plain::Reader args, void *data), void (*stop)(IUnknown *data), void *data);
/// `make` and `size` get the same `data`; `size` may be null. `words` is a list, the verb first.
void VeinOnNativeHeld(const char *name, uint64_t length, Node *(*make)(void *data), plain::Size (*size)(plain::Reader args, float maxW, void *data), void *data);
void VeinOnVerbHeld(const char *name, uint64_t length, void (*f)(plain::Reader words, void *data), void *data);
/// Does the verb of a script that was registered with `onVerb` or `host.on_verb`; false when none has that name. `words` is a list, the verb first.
bool VeinScriptVerb(const uint8_t *words, uint64_t length);
/// The app's code that knows a job which is asked for now, and that code at work with one, on any thread: what it made, or
/// ~0 for nothing. `vein dev` puts itself in between. A trap in the app's code is seen to in there.
uint64_t VeinCodeNow();
uint64_t VeinCodeWork(uint64_t code, const uint8_t *said, uint64_t length);
/// Events are heard again after a trap, so what they name has to stay.
bool VeinCodeKept();

// ---- scroll.blood

/// Calls `f(data)`: a callback `void (*)(IUnknown *)` that C++ handed over with its state, kept as a number.
void VeinRunHeld(uint64_t f, IUnknown *data);

// ---- app.blood

/// Draws every window again, when the app chose to look light or dark; and their title bars follow.
void VeinRedrawAll();
void VeinTitleBarsFollow();

// ---- pointer.blood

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
/// Draws the buttons of a window's own title bar, over what is drawn.
void VeinWinDrawButtons(Window *w, Draw *d);

// ---- draw.blood

/// What `Draw` of host.h has, as a plain struct: draw.blood makes one for each node it draws. flat_draw.cpp holds the two
/// against each other.
struct DrawGiven { ID2D1DeviceContext *dc; Window *window; float scale, opacity; D2D1_MATRIX_3X2_F at; bool picture, paper; int32_t sheet, layers; };
/// How a node looks now (`shown` of node.blood): its colors and border, its opacity and scale, and its ring.
struct NodeShown { D2D1_COLOR_F bg, border; float width, opacity, scale, ringWidth; VeinColor ringColor; uint32_t ringLine; float ringGap; };
/// What a decoration is asked to do, in the order it is asked.
enum { DECOR_PUSH, DECOR_UNDER, DECOR_FILL, DECOR_FILLED, DECOR_OVER, DECOR_EDGE, DECOR_POP };

/// The decorations of a node in the order they draw, there until they change; and what one of them does, DECOR_*. True where
/// `fill` or `edge` drew by itself.
Decor *const *VeinNodeDecors(const Node *n, uint32_t *count);
bool VeinDecorDoes(Decor *decor, uint32_t what, Node *n, Draw *d);
float VeinDecorReach(Decor *decor, Node *n);
/// A node in a window of the core's would show the system's backdrop: the window has it drawn from the next frame on. Whether
/// it is drawn now.
bool VeinWinWantsGlass(Window *w);

// ---- node.blood

/// Whether a decoration leaves `p`, a point of the node's own, to be met: a cut or a hole answers no.
bool VeinDecorReaches(Decor *decor, Node *n, plain::Point p);
/// Calls `f(n, data)`: a function `bool (*)(Node *, IUnknown *)` that C++ handed over with its data, kept as a number.
bool VeinRunWanted(uint64_t f, Node *n, IUnknown *data);
}
}
