// Windows are window.blood. This is what it asks of the C++ in blood.h, and the functions of host.h and core.h that the C++ calls,
// a line each. A `Win` is C++ for as long as `Window` of host.h is a class: Blood reads and writes its fields here.
#include "blood.h"
#include "core.h"
#include <new>

namespace vein {
extern "C" {
// Exports of window.blood that only C++ calls. Those that Blood calls too are in ../blood.h and blood.h.
uint32_t VeinWindowCount();
Window *VeinWindowAt(uint32_t i);
void VeinEnvironment(OutText *out);
bool VeinWindowRender(Window *w);
plain::Rect VeinWindowStrip(const Window *w);
void VeinWindowResized(Window *w);
void VeinWindowLay(Window *w);
void VeinWindowButtons(Window *w, Draw *d);
void VeinWindowBackdrop(Window *w);
}
}

using namespace vein;

namespace {
/// `Handling` counts in its constructor and its destructor, and has nothing else: one room serves every message that is under way.
alignas(Handling) unsigned char handling[sizeof(Handling)];
}

extern "C" {
void VeinWinFields(const Window *w, WinFields *out) {
    const Win &v = static_cast<const Win &>(*w);
    *out = {v.window, v.content, v.tools, v.page, v.below, v.dots, v.pixels,
            v.dirty, v.visible, v.main, v.floats, v.aside, v.key, v.bare, v.ownBar, v.hidesButtons, v.dragsAnywhere, v.wasPlaced, v.glass, v.viewed, v.flat, v.everywhere, v.full,
            v.slot, v.cannot, v.level, v.behind, v.seeing, v.over, v.held, v.bar, v.toolsHeight, v.sheer, v.minimum, v.said, v.before, v.beforeStyle};
}
void VeinWinSetFields(Window *w, const WinFields *in) {
    Win &v = static_cast<Win &>(*w);
    v.window = in->window; v.content = in->content; v.tools = in->tools; v.page = in->page; v.below = static_cast<Win *>(in->below);
    v.dots = in->dots; v.pixels = in->pixels;
    v.dirty = in->dirty; v.visible = in->visible; v.main = in->main; v.floats = in->floats; v.aside = in->aside;
    v.bare = in->bare; v.ownBar = in->ownBar; v.hidesButtons = in->hidesButtons; v.dragsAnywhere = in->dragsAnywhere; v.wasPlaced = in->wasPlaced;
    v.glass = in->glass; v.viewed = in->viewed; v.flat = in->flat; v.everywhere = in->everywhere; v.full = in->full;
    v.slot = in->slot; v.cannot = in->cannot; v.level = in->level; v.behind = in->behind; v.over = in->over; v.held = in->held;
    v.bar = in->bar; v.toolsHeight = in->toolsHeight; v.sheer = in->sheer; v.minimum = in->minimum; v.said = in->said;
    v.before = in->before; v.beforeStyle = LONG_PTR(in->beforeStyle);
}
plain::Reader VeinWinName(const Window *w) { return lend(static_cast<const Win *>(w)->name); }
void VeinWinSetName(Window *w, const char *name, uint64_t length) { static_cast<Win *>(w)->name.assign(name, size_t(length)); }
Window *VeinWinNew() { return new Win; }
void VeinWinFree(Window *w) { delete static_cast<Win *>(w); }
IUnknown *VeinWinPainter(Window *w) { return static_cast<Win *>(w)->painter.object(); }
Node *VeinNodeNew() { return new Node; }
void VeinNodePutBefore(Node *n, Node *before) {
    auto &all = n->parent->children;
    all.erase(std::remove(all.begin(), all.end(), n), all.end());
    all.insert(std::find(all.begin(), all.end(), before), n);
}
void VeinHandlingBegin() { new (handling) Handling; }
void VeinHandlingEnd() { std::launder(reinterpret_cast<Handling *>(handling))->~Handling(); }
void VeinWhenIdle(void (*f)(IUnknown *), IUnknown *data) { whenIdle([f, data = Com<IUnknown>(data)] { f(data.Get()); }); }
void VeinMaybeQuit() { maybeQuit(); }
void VeinQuitNow() { quitNow(); }
uint64_t VeinNowMs() { return nowMs(); }
int32_t VeinZoneMinutes() { return zoneMinutes(); }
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

bool Win::render() { return VeinWindowRender(this); }
Rect Win::strip() const { const plain::Rect r = VeinWindowStrip(this); return {r.x, r.y, r.w, r.h}; }
void Win::resized() { VeinWindowResized(this); }
void Win::lay() { VeinWindowLay(this); }
void Win::setToolbar(Node *bar, float height) { VeinWindowSetToolbar(this, bar, height); }
void Win::drawButtons(Draw &d) { VeinWindowButtons(this, &d); }
void Win::showBackdrop() { VeinWindowBackdrop(this); }
}
