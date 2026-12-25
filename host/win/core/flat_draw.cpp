// The devices and drawing are draw.blood. This is what it uses in blood.h, and the functions of host.h that the C++ calls, a
// line each.
#include "blood.h"
#include "core.h"
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

// draw.blood makes a `Draw` as a `DrawGiven`, and reads `Shown` as its twin.
#pragma clang diagnostic ignored "-Winvalid-offsetof"
#define SAME(a, b, field) static_assert(offsetof(a, field) == offsetof(b, field), #a "::" #field " is not where " #b " has it")
static_assert(sizeof(vein::DrawGiven) == sizeof(vein::Draw));
SAME(vein::Draw, vein::DrawGiven, dc); SAME(vein::Draw, vein::DrawGiven, window); SAME(vein::Draw, vein::DrawGiven, scale);
SAME(vein::Draw, vein::DrawGiven, opacity); SAME(vein::Draw, vein::DrawGiven, at); SAME(vein::Draw, vein::DrawGiven, picture);
SAME(vein::Draw, vein::DrawGiven, paper); SAME(vein::Draw, vein::DrawGiven, sheet); SAME(vein::Draw, vein::DrawGiven, layers);

namespace vein {
extern "C" {
// The same as in ../blood.h, written so that tools/windows/exports.pl can read it.
Gfx const *VeinGfx();
}
}

using namespace vein;

namespace {
NodeShown flat(const Shown &s) { return {s.bg, s.border, s.width, s.opacity, s.scale, s.ring.width, s.ring.color, s.ring.line, s.ring.gap}; }
}

extern "C" {
void VeinNodeShown(Node *n, NodeShown *out) { *out = flat(shown(*n)); }
Decor *const *VeinNodeDecors(const Node *n, uint32_t *count) { *count = uint32_t(n->decors.size()); return n->decors.data(); }
bool VeinDecorDoes(Decor *decor, uint32_t what, Node *n, Draw *d) {
    switch (what) {
        case DECOR_PUSH: decor->push(*d, *n); return false;
        case DECOR_UNDER: decor->under(*d, *n); return false;
        case DECOR_FILL: return decor->fill(*d, *n);
        case DECOR_FILLED: decor->filled(*d, *n); return false;
        case DECOR_OVER: decor->over(*d, *n); return false;
        case DECOR_EDGE: return decor->edge(*d, *n);
        case DECOR_POP: decor->pop(*d, *n); return false;
    }
    return false;
}
float VeinDecorReach(Decor *decor, Node *n) { return decor->reach(*n); }
bool VeinWinWantsGlass(Window *w) { Win &one = *static_cast<Win *>(w); one.painter.wantsGlass = true; return one.glass; }
}

namespace vein {
const Gfx &gfx() { return *VeinGfx(); }
ID2D1SolidColorBrush *brush(D2D1_COLOR_F c) { return VeinBrush(&c); }
void enter(Draw &d, const D2D1_LAYER_PARAMETERS1 &how) { VeinEnterLayer(&d, &how); }
void enter(Draw &d, const D2D1_RECT_F &clip) { VeinEnterClip(&d, &clip); }
void leave(Draw &d) { VeinLeave(&d); }
/// The function goes as the data: Blood only hands it back, during the call.
void outside(Draw &d, const std::function<void()> &fn) { VeinOutside(&d, [](IUnknown *f) { (*reinterpret_cast<const std::function<void()> *>(f))(); }, reinterpret_cast<IUnknown *>(const_cast<std::function<void()> *>(&fn))); }
bool punch(Draw &d, Node &n) { return VeinPunch(&d, &n); }
Com<ID2D1Image> picture(Node &n) { Com<ID2D1Image> p; p.Attach(VeinPicture(&n)); return p; }
void drawForPaper(ID2D1DeviceContext *dc, Window &w) { VeinDrawForPaper(dc, &w); }
}
