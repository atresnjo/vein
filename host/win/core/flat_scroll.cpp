// Scroll views are scroll.blood. This is what it uses in blood.h, and the functions of host.h and core.h that the C++ calls,
// a line each.
#include "blood.h"
#include "core.h"
#include <atomic>

namespace vein {
extern "C" {
// Exports of scroll.blood that only C++ calls. Those that Blood calls too are in ../blood.h.
void VeinReadingOrder(Node *n, OutNodes *out);
bool VeinWheel(Node *scroll, plain::Point delta, bool precise);
bool VeinScrollKey(Window *w, uint32_t vk, uint32_t mods);
void VeinScrollCommitted();
void VeinReveal(Node *scroll, float y);
void VeinScrollLetGo(Node *scroll);
}
}

using namespace vein;

namespace {
/// What `scrollHold` is told when the view is moved by something else, for Blood to hold.
struct Lost final : IUnknown {
    explicit Lost(std::function<void()> f) : f(std::move(f)) {}
    std::function<void()> f;
    std::atomic<ULONG> count{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override { *o = iid == __uuidof(IUnknown) ? this : nullptr; if (*o) AddRef(); return *o ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --count; if (!n) delete this; return n; }
    static void told(IUnknown *me) { if (auto &f = static_cast<Lost *>(me)->f) f(); }
};
}

extern "C" {
void VeinRepick() { repick(); }
bool VeinForFingers() { return forFingers(); }
bool VeinNodeInside(Node *n, plain::Point p) { return inside(*n, p); }
void VeinRunHeld(uint64_t f, IUnknown *data) { reinterpret_cast<void (*)(IUnknown *)>(f)(data); }
Node *const *VeinInReadingOrder(Node *n, uint32_t *count) {
    static std::vector<Node *> all;
    all = inReadingOrder(n);
    *count = uint32_t(all.size());
    return all.data();
}
}

namespace vein {
bool isScroll(const Node *n) { return VeinIsScroll(n); }
Node *scrollAround(Node *n) { return VeinScrollAround(n); }
Scrolled scrolled(Node *n) { const plain::Scrolled s = VeinScrolled(n); return {s.at, s.content, s.view, {s.inset[0], s.inset[1], s.inset[2], s.inset[3]}, s.zoom}; }
Point scrolledAlong(Node *n) { return VeinScrolledAlong(n); }
std::pair<bool, bool> scrollWays(Node *n) { const uint32_t w = VeinScrollWays(n); return {(w & 1) != 0, (w & 2) != 0}; }
std::vector<Node *> inReadingOrder(Node *n) { std::vector<Node *> all; VeinReadingOrder(n, out(all)); return all; }
void scrollTo(Node *n, Point to, bool animated) { VeinScrollTo(n, plain::of(to), animated); }
Scrolls scrolls(Node *n) { const plain::Scrolls s = VeinScrolls(n); return {s.flags, s.dismiss, s.slows, s.snaps}; }
void scrollHold(Node *n, std::function<void()> lost) { Com<IUnknown> l; l.Attach(new Lost(std::move(lost))); VeinScrollHold(n, Lost::told, l.Get()); }
void scrollPlace(Node *n, Point p) { VeinScrollPlace(n, plain::of(p)); }
void scrollFree(Node *n) { VeinScrollFree(n); }
Point scrollRest(Node *n, Point to, Point from) { return VeinScrollRest(n, plain::of(to), plain::of(from)); }
void scrollRoom(Node *n, float top) { VeinScrollRoom(n, top); }
void scrollZoom(Node *n, const Zoomed *z, Point of, Point in) { VeinScrollZoom(n, z, plain::of(of), plain::of(in)); }
bool isSticky(const Node &n) { return VeinIsSticky(&n); }
void scrollIntoView(Node *n) { VeinScrollIntoView(n); }
void showPart(Node *n, Rect r) { VeinShowPart(n, &r); }
bool scrollBy(Node *n, Point by) { return VeinScrollBy(n, plain::of(by)); }

bool wheel(Node *scroll, Point delta, bool precise) { return VeinWheel(scroll, plain::of(delta), precise); }
bool scrollKey(Win &w, UINT vk, uint32_t mods) { return VeinScrollKey(&w, vk, mods); }
void scrollCommitted() { VeinScrollCommitted(); }
void reveal(Node *scroll, float y) { VeinReveal(scroll, y); }
void scrollLetGo(Node *scroll) { VeinScrollLetGo(scroll); }
}
