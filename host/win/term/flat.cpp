// The C++ side of blood.h. Each goes when the part it calls is Blood.
#include "blood.h"
#include "../access/access.h"

using namespace vein;

extern "C" {

// ---- The terminal and assistive technology

void VeinTypeLooks(access::Type *t, const char *family, uint64_t length, const LooksGiven *l) {
    t->family = wide({family, size_t(length)});
    t->size = l->size; t->weight = l->weight;
    t->italic = l->italic; t->underlined = l->underlined; t->struck = l->struck;
    t->fg = l->fg; t->bg = l->bg;
}
void VeinPutUnits(OutWide *o, const wchar_t *text, uint64_t units) { reinterpret_cast<std::wstring *>(o)->assign(text, size_t(units)); }
}
