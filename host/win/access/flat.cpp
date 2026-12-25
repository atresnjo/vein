// What blood.h beside declares: the pieces of a node as bytes, and an `About` of its own.
#include "blood.h"

using namespace vein;

namespace {
template <class T> std::string bytesOf(const T *at, size_t n) { return std::string(reinterpret_cast<const char *>(at), n * sizeof(T)); }
}

namespace vein {
extern "C" {

// ---- access

plain::Reader VeinAccessPieces(SpeaksCalls *s, Node *n, uint32_t part) {
    std::vector<access::Piece> pieces;
    s->axPieces(n, part, out(pieces));
    std::string all;
    for (const access::Piece &p : pieces) {
        const uint32_t head[2] = {p.part, 0};
        all += bytesOf(head, 2);
        all += bytesOf(&p.node, 1);
    }
    return lend(std::move(all));
}
access::About *VeinAccessAboutMake() { return new access::About; }
void VeinAccessAboutFree(access::About *a) { delete a; }
}
}
