// Nodes are node.blood. This is what it uses in blood.h, and the methods of `Node` that the C++ calls, a line
// each. The constructor stays here, for `Node` is a class of C++ still.
#include "blood.h"
#include "core.h"

namespace vein {
extern "C" {
// Exports of node.blood that only C++ calls.
Window *VeinNodeWindow(const Node *n);
void VeinNodeSetFrame(Node *n, plain::Rect r, bool animate);
void VeinNodeSetPaint(Node *n, const VeinPaint *p);
bool VeinNodeHits(Node *n, plain::Point p);
}
}

using namespace vein;

extern "C" {
bool VeinDecorReaches(Decor *decor, Node *n, plain::Point p) { return decor->reaches(*n, p); }
}

namespace vein {
static uint64_t lastId;
Node::Node() : id(++lastId) { paint.opacity = 1; }
void Node::setFrame(Rect r, bool animate) { VeinNodeSetFrame(this, plain::of(r), animate); }
void Node::setPaint(const VeinPaint &p) { VeinNodeSetPaint(this, &p); }
bool Node::hits(Point p) { return VeinNodeHits(this, plain::of(p)); }
Window *Node::window() const { return VeinNodeWindow(this); }
}
