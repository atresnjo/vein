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
// Exports of window.blood that only C++ calls. Those that Blood calls too are in ../blood.h and blood.h.
uint32_t VeinWindowCount();
Window *VeinWindowAt(uint32_t i);
void VeinEnvironment(OutText *out);
}
}

using namespace vein;

extern "C" {
Window *VeinWinShell(uint64_t state) { return new Win(state); }
void VeinWinShellFree(Window *w) { delete static_cast<Win *>(w); }
Node *VeinNodeNew() { return new Node; }
void VeinNodePutBefore(Node *n, Node *before) {
    auto &all = n->parent->children;
    all.erase(std::remove(all.begin(), all.end(), n), all.end());
    all.insert(std::find(all.begin(), all.end(), before), n);
}
bool VeinObjectHeard() { return bool(hooks().object); }
}

namespace vein {
/// A copy of window.blood's list, made again at each call, for C++ that goes through a vector.
const std::vector<Window *> &windows() {
    static std::vector<Window *> all;
    all.resize(VeinWindowCount());
    for (size_t i = 0; i < all.size(); i++) all[i] = VeinWindowAt(uint32_t(i));
    return all;
}
Window *Window::of(HWND h) { return VeinWindowOf(h); }
Win *winOf(HWND h) { return static_cast<Win *>(VeinWindowOf(h)); }
Window *hostOf(Window *w) { return VeinHostOf(w); }
Win *hostWin(Win *w) { return static_cast<Win *>(VeinHostOf(w)); }
Window *front() { return VeinFront(); }
Win *mainWindow() { return static_cast<Win *>(VeinMainWindow()); }
std::string environment() { std::string s; VeinEnvironment(out(s)); return s; }
float textScale() { return VeinTextScale(); }
Window *openPanel(Window *over, bool aside, bool frosted) { return VeinOpenPanel(over, aside, frosted); }
void placePanel(Window *panel, const RECT &to, float scale) { VeinPlacePanel(panel, &to, scale); }
void thawPanel(Window *panel) { VeinThawPanel(panel); }
void hidePanel(Window *panel) { VeinHidePanel(panel); }
void closePanel(Window *panel) { VeinClosePanel(panel); }
void actOnFront(uint32_t what) { VeinActOnFront(what); }
}
