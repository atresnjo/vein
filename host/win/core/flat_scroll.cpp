// Scroll views are scroll.blood. This is what the C++ asks of it, a line each.
#include "blood.h"
#include "core.h"

namespace vein {
extern "C" {
// Exports of scroll.blood that only C++ calls.
bool VeinIsScroll(const Node *n);
plain::Scrolled VeinScrolled(Node *scroll);
void VeinScrollTo(Node *scroll, plain::Point to, bool animated);
void VeinScrollCommitted();
void VeinReveal(Node *scroll, float y);
}
}

namespace vein {
bool isScroll(const Node *n) { return VeinIsScroll(n); }
Scrolled scrolled(Node *n) { const plain::Scrolled s = VeinScrolled(n); return {s.at, s.content, s.view, {s.inset[0], s.inset[1], s.inset[2], s.inset[3]}, s.zoom}; }
void scrollTo(Node *n, Point to, bool animated) { VeinScrollTo(n, plain::of(to), animated); }

void scrollCommitted() { VeinScrollCommitted(); }
void reveal(Node *scroll, float y) { VeinReveal(scroll, y); }
}
