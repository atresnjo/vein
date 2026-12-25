// What blood.h beside declares: the answers of `Speaks` and `Words` that come back in C++'s own containers, as bytes.
#include "blood.h"
#include "../system/system.h"

using namespace vein;

namespace {
template <class T> std::string bytesOf(const T *at, size_t n) { return std::string(reinterpret_cast<const char *>(at), n * sizeof(T)); }
}

namespace vein {
extern "C" {

// ---- access

void VeinAccessLooks(access::Type *t, const LetterLooks *how, const char *family, uint64_t length, const char *link, uint64_t linkLength) {
    t->family = wide({family, size_t(length)});
    t->link.assign(link, size_t(linkLength));
    t->size = how->size; t->weight = how->weight; t->heading = how->heading;
    t->italic = how->italic; t->underlined = how->underlined; t->struck = how->struck; t->bullet = how->bullet; t->misspelled = how->misspelled;
    t->fg = how->fg; t->bg = how->bg;
}
void VeinPutUnits(OutWide *o, const wchar_t *text, uint64_t units) { reinterpret_cast<std::wstring *>(o)->assign(text, size_t(units)); }
plain::Reader VeinAccessPieces(Node *n, uint32_t part) {
    std::string all;
    if (access::Speaks *k = access::speaker(n)) for (const access::Piece &p : k->axPieces(part)) {
        const uint32_t head[2] = {p.part, 0};
        all += bytesOf(head, 2);
        all += bytesOf(&p.node, 1);
    }
    return lend(std::move(all));
}
plain::Reader VeinAccessSlice(access::Words *w, uint32_t at, uint32_t length) { const std::wstring s = w->slice({at, length}); return lend(bytesOf(s.data(), s.size())); }
plain::Reader VeinAccessRects(access::Words *w, uint32_t at, uint32_t length) { const std::vector<Rect> all = w->rects({at, length}); return lend(bytesOf(all.data(), all.size())); }
plain::Reader VeinAccessType(access::Words *w, uint32_t at, AccessType *seen) {
    access::Type t;
    const access::Range r = w->type(at, t);
    *seen = {r.at, r.length, t.size, t.weight, t.heading, t.fg, t.bg, t.italic, t.underlined, t.struck, t.bullet, t.misspelled};
    return lend(bytesOf(t.family.data(), t.family.size()));
}
access::About *VeinAccessAboutMake() { return new access::About; }
void VeinAccessAboutFree(access::About *a) { delete a; }
void VeinAccessTake(access::About *a, const Says *s) {
    a->role = s->role; a->checked = s->checked; a->expanded = s->expanded; a->level = s->level;
    a->selected = s->selected; a->disabled = s->disabled; a->busy = s->busy; a->invalid = s->invalid; a->popup = s->popup;
    a->presses = s->presses; a->one = s->one; a->sets = s->sets; a->steps = s->steps;
    a->min = s->min; a->max = s->max; a->now = s->now; a->step = s->step;
    a->row = s->row; a->col = s->col; a->rows = s->rows; a->cols = s->cols;
}
void VeinAccessHearSettings(void (*f)()) {
    for (UINT message : {UINT(WM_SETTINGCHANGE), UINT(WM_SYSCOLORCHANGE)}) sys::onMessage(message, [f](WPARAM, LPARAM) -> std::optional<LRESULT> { f(); return std::nullopt; });
}
}
}
