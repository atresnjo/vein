// The C++ side of blood_input.h, and what input.h hands to input.blood.
#include "input.h"
#include "../access/access.h"
#include "../overlay/menu.h"

namespace vein {
extern "C" bool VeinTypingMenus() { return menu::isOpen() || menu::barShows(); }
extern "C" void VeinTypingAltUsed() { menu::altUsed(); }
extern "C" void VeinTypingComposes(Window *w, const wchar_t *words, uint64_t units, uint32_t at, uint32_t count, uint32_t targetAt, uint32_t targetLength, bool done) {
    access::composes(w, units ? std::wstring_view(words, size_t(units)) : std::wstring_view(), {at, count}, {targetAt, targetLength}, done);
}
}

namespace vein::text {
// Blood is no place for an exception: what fails is logged, and the input method sees nothing then.
void Typing::Asked::shown(ShownGiven *out) {
    try {
        last = t.shown();
        *out = {last.text.data(), last.text.size(), last.base, last.from, last.to, last.backwards};
    } catch (const std::exception &e) { log("input methods: %s", e.what()); }
}
void Typing::Asked::type(const ComposedGiven *g) try {
    Composed c;
    c.at = g->at; c.length = g->length;
    if (g->units) c.text.assign(g->text, size_t(g->units));
    c.from = g->from; c.to = g->to;
    c.composing = g->composing; c.start = g->start; c.count = g->count;
    for (uint64_t i = 0; i < g->clauseCount; i++) {
        const ClauseGiven &k = g->clauses[i];
        Clause one{k.at, k.length, Clause::Line(k.line), k.bold, {}, {}, {}};
        if (k.colors & 1) one.ink = k.ink;
        if (k.colors & 2) one.back = k.back;
        if (k.colors & 4) one.rule = k.rule;
        c.clauses.push_back(one);
    }
    t.type(c);
} catch (const std::exception &e) { log("input methods: %s", e.what()); }
}
