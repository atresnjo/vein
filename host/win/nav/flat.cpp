// The C++ side of blood.h.
#include "blood.h"
#include "../draw/effect.h"
#include "../system/system.h"
#include <algorithm>

namespace vein {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

bool VeinNavAbove(Node *n, const Node *under) {
    if (!n->parent || n->parent != under->parent) return false;
    auto &all = n->parent->children;
    const auto a = std::find(all.begin(), all.end(), n), b = std::find(all.begin(), all.end(), under);
    if (a >= b || b == all.end()) return false;
    std::rotate(a, a + 1, b + 1);
    return true;
}

void VeinNavImage(Draw *d, ID2D1Image *image) { d->dc->DrawImage(image); }
bool VeinNavPasses(Node *page) { return art::passes(*page); }
void VeinNavPassThrough(Node *page, Node *at, Node *without, bool back, void (*done)(IUnknown *), IUnknown *data) {
    art::passThrough(*page, *at, {without}, back, [done, data = Com<IUnknown>(data)] { done(data.Get()); });
}
void VeinNavEndPassage(Node *at) { art::endPassage(*at); }

plain::Reader VeinNavKept(const char *file, uint64_t length) {
    std::vector<std::string> all;
    for (auto &[name, value] : sys::keptPairs(wide({file, length}).c_str())) { all.push_back(name); all.push_back(value); }
    return lend(all);
}
void VeinNavKeep(const char *file, uint64_t length, const uint8_t *all, uint64_t size) {
    Reader r{all, all + size};
    sys::Pairs pairs;
    for (uint32_t n = r.u32() / 2; n > 0 && r.at < r.end; n--) {
        std::string name(r.str()), value(r.str());
        pairs.emplace_back(std::move(name), std::move(value));
    }
    sys::keepPairs(wide({file, length}).c_str(), std::move(pairs));
}

bool VeinNavCloses(const Window *w) {
    if (!w->root()) return false;
    const auto &all = w->root()->children;
    return std::any_of(all.begin(), all.end(), [](const Node *n) { return n->leaving && n->from.id; });
}
}
#pragma clang diagnostic pop
}
