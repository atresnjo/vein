// What the rich editor uses of parts that are C++ still, where host/win/blood.h and host/win/code/blood.h have nothing for it.
#pragma once
#include "../blood.h"

namespace vein {

// ---- The editor's node

/// How a stretch of the text looks, for `WordsCalls::type`: what `access::Type` has besides texts. `size` is in points as Blood has
/// them, `heading` the level of one.
struct RichType { float size; uint32_t weight, heading; bool mono, italic, underlined, struck, bullet, misspelled; VeinColor fg, bg; };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// The font is the first of `families` there is.
void VeinRichType(access::Type *type, const RichType *how, const char *families, uint64_t familiesLength, const char *link, uint64_t linkLength);
/// What the node says of itself is something else now.
void VeinSaysChanged(Node *n);
/// Shows where a link goes after a moment, a title after a line break; "" and no node for none.
void VeinShowLink(Node *n, const char *link, uint64_t length);
}
#pragma clang diagnostic pop
}
