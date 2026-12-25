// The C++ side of blood.h, until `Draw` and nodes are Blood.
#include "blood.h"

namespace vein {
extern "C" {
void VeinArtInto(Draw *d, ID2D1DeviceContext *dc, bool picture) { d->dc = dc; d->picture = picture; }
bool VeinArtBegins(const Draw *d, const Node *n) { return d->sheet < 0 || d->sheet == n->last.from; }
bool VeinArtKnown(const Node *n) { return n->last.known; }
}
}
