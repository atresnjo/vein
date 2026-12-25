// Windows are window.blood. This is what it asks of the C++ in blood.h, and the functions of host.h and core.h that the C++ calls,
// a line each. A window is C++, `Win` of core.h, for as long as `Window` of host.h is a class: an object with the address of its
// state in Blood, made and freed here.
#include "blood.h"
#include "core.h"

// window.blood reads the address of a window's state right after the table of virtual methods.
#pragma clang diagnostic ignored "-Winvalid-offsetof"
static_assert(offsetof(vein::Win, state) == 8, "Win::state is not where window.blood reads it");

namespace vein {
extern "C" {
// Exports of window.blood that only C++ calls.
Window *VeinMainWindow();
Window *VeinWindowOf(HWND h);
Window *VeinOpenPanel(Window *over, bool aside, bool frosted);
void VeinPlacePanel(Window *panel, const RECT *to, float scale);
void VeinHidePanel(Window *panel);
void VeinClosePanel(Window *panel);
void VeinEnvironment(OutText *out);
}
}

using namespace vein;

extern "C" {
Window *VeinWinShell(uint64_t state) { return new Win(state); }
void VeinWinShellFree(Window *w) { delete static_cast<Win *>(w); }
Node *VeinNodeNew() { return new Node; }
bool VeinObjectHeard() { return bool(hooks().object); }
}

namespace vein {
Win *winOf(HWND h) { return static_cast<Win *>(VeinWindowOf(h)); }
Win *mainWindow() { return static_cast<Win *>(VeinMainWindow()); }
std::string environment() { std::string s; VeinEnvironment(out(s)); return s; }
Window *openPanel(Window *over, bool aside, bool frosted) { return VeinOpenPanel(over, aside, frosted); }
void placePanel(Window *panel, const RECT &to, float scale) { VeinPlacePanel(panel, &to, scale); }
void hidePanel(Window *panel) { VeinHidePanel(panel); }
void closePanel(Window *panel) { VeinClosePanel(panel); }
}
