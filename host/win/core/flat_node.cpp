// Nodes are node.blood. This is what it uses in blood.h, and the methods of `Node` and the functions of host.h that the C++
// calls, a line each. What a node is in C++ for as long as `Node` is a class, its constructor among it, is in flat.cpp.
#include "blood.h"
#include "core.h"

namespace vein {
extern "C" {
// Exports of node.blood that only C++ calls. Those that Blood calls too are in ../blood.h.
D2D1_MATRIX_3X2_F VeinPosed(const Pose *p, float w, float h);
D2D1_MATRIX_3X2_F VeinPlaced(const Node *n, bool drawn);
D2D1_MATRIX_3X2_F VeinToWindow(const Node *n);
}
}

using namespace vein;

extern "C" {
bool VeinRunWanted(uint64_t f, Node *n, IUnknown *data) { return reinterpret_cast<bool (*)(Node *, IUnknown *)>(f)(n, data); }
}

namespace vein {
Window *Node::window() const { return VeinNodeWindow(this); }
Matrix Node::toWindow() const { return VeinToWindow(this); }
Point Node::local(Point p) const { return VeinNodeLocal(this, plain::of(p)); }
Com<ID2D1Geometry> Node::outline(float inset) const { Com<ID2D1Geometry> g; g.Attach(VeinNodeOutline(this, inset)); return g; }
bool Node::rounded() const { return VeinNodeRounded(this); }
Node *Node::outward() const { return VeinNodeOutward(this); }

Matrix poseMatrix(const Pose &p, Size size) { return VeinPosed(&p, size.w, size.h); }
Matrix placeOf(const Node &n) { return VeinPlaced(&n, false); }
Matrix drawnAt(const Node &n) { return VeinPlaced(&n, true); }
bool rightToLeft(const Node *n) { return VeinRightToLeft(n); }
bool isIn(const Node *n, const Node *around) { return VeinIsIn(n, around); }
Node *under(Window &w, Point p) { return VeinUnder(&w, plain::of(p)); }
/// The function goes as the data: Blood only hands it back, during the call.
Node *under(Window &w, Point p, const std::function<bool(Node &)> &wanted) {
    using Wanted = std::function<bool(Node &)>;
    return VeinUnderWhere(&w, plain::of(p), [](Node *n, IUnknown *f) { return (*reinterpret_cast<const Wanted *>(f))(*n); }, reinterpret_cast<IUnknown *>(const_cast<Wanted *>(&wanted)));
}
Rect seenOf(const Node &n) { const plain::Rect r = VeinSeenOf(&n); return {r.x, r.y, r.w, r.h}; }
bool tint(const Node *n, VeinColor &out) { return VeinTint(n, &out); }
Com<ID2D1Geometry> shape(Rect r, const float corners[4], bool smooth) {
    const Corners c{{corners[0], corners[1], corners[2], corners[3]}};
    Com<ID2D1Geometry> g;
    g.Attach(VeinShape(&r, &c, smooth));
    return g;
}
bool clips(const Node &n) { return VeinClips(&n); }
}
