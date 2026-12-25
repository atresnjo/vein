// What the core's Blood uses of the core's C++ and of the parts it uses, which ../blood.h does not have. The functions are
// in flat_*.cpp beside it.
#pragma once
#include "../blood.h"
#include "crash.h"

namespace vein {
extern "C" {

// ---- main.blood and time.blood

/// Runs each `VEIN_LOAD`.
void VeinLoads();

// ---- monitor.blood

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

/// The end of any node; `VeinNodeNew` is below, for windows.
void VeinNodeDelete(Node *n);
/// `Node::children`: one in at a place, one out, and all of them anew.
void VeinNodePutChild(Node *n, uint32_t at, Node *child);
void VeinNodeTakeChild(Node *n, Node *child);
void VeinNodeSetChildren(Node *n, const uint64_t *all, uint64_t count);
/// Tells what the parts keep on a node that it leaves.
void VeinExtrasGone(Node *n);
// And what others ask of it.

/// A node without a slot that is destroyed is found no more.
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
/// `vein dev` puts itself between the host and the app's code, which without it is called as it is. `send` and `take` answer ~0 when the
/// app cannot go on. `now` is the code that knows a job which is asked for now, and `work` that code at work with one, on any thread: what
/// it made, or ~0 for nothing. `kept`: events are heard again after a trap, so what they name has to stay.
void VeinUseCode(uint64_t (*open)(), uint64_t (*send)(uint64_t app, uint64_t events, uint64_t length), uint64_t (*take)(uint64_t app, uint64_t out, uint64_t length), uint64_t (*now)(),
                 uint64_t (*work)(uint64_t code, uint64_t said, uint64_t length), bool kept);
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

// ---- window.blood

/// A window of the core's, `Win` of core.h, field for field as window.blood reads and writes it: all of it at once, put back before
/// anything else is called, or what changed in between is lost. `pixels` of its client area, `dots` pixels a point.
struct WinFields {
    HWND window;
    Node *content, *tools, *page;
    Window *below;
    float dots;
    SIZE pixels;
    bool dirty, visible, main, floats, aside, key, bare, ownBar, hidesButtons, dragsAnywhere, wasPlaced, glass, viewed, flat, everywhere, full;
    uint32_t slot, cannot, level, behind;
    int32_t seeing, over, held;
    float bar, toolsHeight, sheer;
    Size minimum, said;
    WINDOWPLACEMENT before;
    int64_t beforeStyle;
};
void VeinWinFields(const Window *w, WinFields *out);
/// All but `key` and `seeing`, which focus.blood and `seeThrough` count.
void VeinWinSetFields(Window *w, const WinFields *in);
/// The name its place is kept under.
plain::Reader VeinWinName(const Window *w);
void VeinWinSetName(Window *w, const char *name, uint64_t length);
/// A window of the core's without one of Windows' yet, and its end. C++ for as long as `Window` of host.h is a class.
Window *VeinWinNew();
void VeinWinFree(Window *w);
/// Its painter, lent.
IUnknown *VeinWinPainter(Window *w);
/// A node of no kind of its own: the content of a window, the page of a view's window.
Node *VeinNodeNew();
/// Moves `n`, which is among its parent's children, to just before `before` there; to the end for null. C++ for as long as the
/// children of a node are.
void VeinNodePutBefore(Node *n, Node *before);
/// Whether anybody answers WM_GETOBJECT. Where nobody does, Windows does.
bool VeinObjectHeard();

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
