// What a window shows is paint.blood. This is what it asks of the C++ in blood.h, and what a node does of it: it is drawn
// again, and when it is destroyed no window knows it any more. A `Node` and its destructor are C++ for as long as nodes are.
#include "blood.h"
#include "core.h"

using namespace vein;

namespace vein {
void Node::redraw() { if (Window *w = window()) w->redraw(*this); }
Node::~Node() {
    if (last.known) VeinPaintEnds(this);
    VeinNodeForgotten(this);
}
}

extern "C" {
uint32_t VeinDecorCount(const Node *n) { return uint32_t(n->decors.size()); }
float VeinDecorsRead(Node *n) {
    float reads = -1;
    for (Decor *one : n->decors) reads = std::max(reads, one->reads(*n));
    return reads;
}
bool VeinDecorsTop(Node *n, const Rect *part) {
    for (Decor *d : n->decors) if (d->tops(*n, *part)) return true;
    return false;
}
}
