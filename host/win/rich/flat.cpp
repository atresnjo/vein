// The C++ side of blood.h. Each goes when the part it calls is Blood.
#include "blood.h"
#include "../access/access.h"
#include "../overlay/words.h"
#include "../picture/picture.h"
#include "../system/system.h"
#include "../text/layout.h"
#include "../text/select.h"

using namespace vein;

// ---- The editor's node

namespace {
static_assert(words::PastePlain == 24); // node_hands.blood has it for `VeinOwnWord`
static_assert(uint32_t(text::Act::Undo) == 0 && uint32_t(text::Act::Redo) == 1 && uint32_t(text::Act::Cut) == 2 && uint32_t(text::Act::Copy) == 3 &&
              uint32_t(text::Act::Paste) == 4 && uint32_t(text::Act::Delete) == 5 && uint32_t(text::Act::SelectAll) == 6);

std::string_view view(const char *s, uint64_t n) { return {s, size_t(n)}; }
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

void VeinRichType(access::Type *t, const RichType *how, const char *families, uint64_t familiesLength, const char *link, uint64_t linkLength) {
    t->family = text::family(view(families, familiesLength), how->mono, how->size).first;
    t->size = how->size; t->weight = how->weight; t->heading = how->heading;
    t->italic = how->italic; t->underlined = how->underlined; t->struck = how->struck; t->bullet = how->bullet; t->misspelled = how->misspelled;
    t->fg = how->fg; t->bg = how->bg;
    t->link = view(link, linkLength);
}
void VeinSaysChanged(Node *n) { access::changed(n); }
void VeinShowLink(Node *n, const char *link, uint64_t length) { text::showLink(n, std::string(view(link, length))); }
}
#pragma clang diagnostic pop
