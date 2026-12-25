// What script.blood asks of C++, a line each.
#include "core.h"
#include "blood.h"

namespace vein {

static plain::Reader lent(Bytes &b) { return lend(std::move(b.b)); }

extern "C" {

bool VeinWindowShows(const Window *w) { Win *one = w ? winOf(w->hwnd()) : nullptr; return one && one->visible; }

plain::Reader VeinWordsType(access::Words *w, uint32_t at) {
    access::Type y;
    const access::Range r = w->type(at, y);
    Bytes b;
    b.u32(r.at); b.u32(r.length);
    b.str(narrow(y.family)); b.f32(y.size); b.u32(y.weight);
    b.u32(y.italic | y.underlined << 1 | y.struck << 2 | y.bullet << 3 | y.misspelled << 4);
    b.u32(y.fg.light); b.u32(y.fg.dark); b.u32(y.bg.light); b.u32(y.bg.dark);
    b.u32(y.heading); b.str(y.link);
    return lent(b);
}

}
}
