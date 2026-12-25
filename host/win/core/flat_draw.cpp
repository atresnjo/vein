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

// draw.blood makes a `Draw` as a `DrawGiven`.
#pragma clang diagnostic ignored "-Winvalid-offsetof"
#define SAME(a, b, field) static_assert(offsetof(a, field) == offsetof(b, field), #a "::" #field " is not where " #b " has it")
static_assert(sizeof(vein::DrawGiven) == sizeof(vein::Draw));
SAME(vein::Draw, vein::DrawGiven, dc); SAME(vein::Draw, vein::DrawGiven, window); SAME(vein::Draw, vein::DrawGiven, scale);
SAME(vein::Draw, vein::DrawGiven, opacity); SAME(vein::Draw, vein::DrawGiven, at); SAME(vein::Draw, vein::DrawGiven, picture);
SAME(vein::Draw, vein::DrawGiven, paper); SAME(vein::Draw, vein::DrawGiven, sheet); SAME(vein::Draw, vein::DrawGiven, layers);

namespace vein {
extern "C" {
// Exports of draw.blood that only these call.
Gfx const *VeinGfx();
ID2D1SolidColorBrush *VeinBrush(const D2D1_COLOR_F *c);
}
}

using namespace vein;

extern "C" {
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
}
