// The C++ side of blood.h.
#include "blood.h"
#include <algorithm>

extern "C" {
void VeinDriveLookAgain();
}

namespace vein {
namespace {
/// Of a scroll view: its id.
struct Called : Extra {
    uint64_t id = 0;
    void gone(Node &) override { VeinDriveLookAgain(); }
};
}

extern "C" {
void VeinScrollCall(Node *n, uint64_t id) { n->ensure<Called>().id = id; }
uint64_t VeinScrollId(const Node *n) { const Called *c = n->get<Called>(); return c ? c->id : 0; }
void VeinMotionDraws(Node *n, uint64_t key, bool on) {
    for (auto &e : n->extras) if (uint64_t(e.first) == key) {
        auto &all = n->decors;
        const auto it = std::find(all.begin(), all.end(), dynamic_cast<Decor *>(e.second.get()));
        if (on == (it != all.end())) return;
        if (!on) { n->undecorate(e.second.get()); return; }
        n->decorate(e.second.get());
        std::rotate(all.begin(), all.end() - 1, all.end());
        return;
    }
}
bool VeinMotionFirstSheet(const Draw *d, const Node *n) { return d->sheet < 0 || d->sheet == n->last.from; }
}
}
