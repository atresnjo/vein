// What navigation in Blood has of the parts that are C++ still.
#pragma once
#include "../blood.h"

namespace vein {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

// ---- Nodes

/// Has `n` drawn right over `under`, another node in the same one, unless it is above it already. Whether it moved.
bool VeinNavAbove(Node *n, const Node *under);

// ---- Drawing

/// All of a picture, at 0, 0.
void VeinNavImage(Draw *d, ID2D1Image *image);
/// `art::passes`, `art::passThrough` with one node to leave out, and `art::endPassage`: pages that change through a shader.
bool VeinNavPasses(Node *page);
void VeinNavPassThrough(Node *page, Node *at, Node *without, bool back, void (*done)(IUnknown *), IUnknown *data);
void VeinNavEndPassage(Node *at);

// ---- What is kept

/// The pairs of a file of `sys::keptPairs`, as a list: a name, what it keeps, the next name. The same goes back.
plain::Reader VeinNavKept(const char *file, uint64_t length);
void VeinNavKeep(const char *file, uint64_t length, const uint8_t *all, uint64_t size);

// ---- Windows

/// The page of a window of its own is on its way out.
bool VeinNavCloses(const Window *w);
}
#pragma clang diagnostic pop
}
