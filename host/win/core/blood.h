// What the files of the core offer each other, beside what ../blood.h has for all. crash.h is of the host's one file in C++.
#pragma once
#include "../blood.h"
#include "crash.h"

namespace vein {
extern "C" {

// ---- script.blood

/// Writes to where the log goes, without its "vein: ".
void VeinSayPlainly(const char *text, uint64_t length);
bool VeinQuitting();
/// The app's first window, null before it is there.
Window *VeinMainWindow();

// ---- loop.blood

/// `f` with its data, once nothing is under way that may still be at work with what it ends.
void VeinWhenIdle(void (*f)(IUnknown *data), IUnknown *data);
/// Does the verb of a script that was registered with `host.on_verb`; false when none has that name. `words` is a list, the verb first.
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

// ---- app.blood

/// Draws every window again, when the app chose to look light or dark; and their title bars follow.
void VeinRedrawAll();
void VeinTitleBarsFollow();

// ---- draw.blood

/// What a `Draw` is: draw.blood makes one for each node it draws. `dc` works in points (its DPI is the window's) and its transform puts
/// 0, 0 at the node's top left; push and pop clips and layers in pairs. A decoration may put a `dc` of its own there from its `push` to
/// its `pop`, to take what is drawn. `scale` is pixels a point, `opacity` the node's with its ancestors', `at` the node's points to the
/// window's. `picture`: drawn into a picture, not into the window, and nothing outside of `dc` is moved for it. `paper`: for a printer,
/// so no scroll bars, shadows, focus or materials. `sheet`: which one of the window this is for, -1 for all of it; `layers`: how many it
/// is pushed into. The numbers in node.blood say where each lies.
struct DrawGiven { ID2D1DeviceContext *dc; Window *window; float scale, opacity; D2D1_MATRIX_3X2_F at; bool picture, paper; int32_t sheet, layers; };
/// How a node looks now (`shown` of node.blood): its colors and border, its opacity and scale, and its ring.
struct NodeShown { D2D1_COLOR_F bg, border; float width, opacity, scale, ringWidth; VeinColor ringColor; uint32_t ringLine; float ringGap; };
}
}
