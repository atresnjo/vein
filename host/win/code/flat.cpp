// The C++ side of blood.h. Each goes when the part it calls is Blood.
#include "blood.h"
#include "../access/access.h"
#include "../overlay/menu.h"
#include "../overlay/words.h"
#include "../text/input.h"
#include "../text/layout.h"
#include "../text/select.h"

using namespace vein;

namespace {
/// Asks the object of a node what `Typing` asks of a `Typed`.
struct BloodTyped final : IUnknown, text::Typed {
    BloodTyped(Node *n, TypedCalls *w) : node(n), who(w), typing(*this) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) ? static_cast<IUnknown *>(this) : nullptr;
        if (*o) AddRef();
        return *o ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&held)); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&held); if (!n) { who = nullptr; delete this; } return ULONG(n); }

    Shown shown() override {
        Shown s;
        TypedAt at{};
        if (who) who->shown(node, out(s.text), &at);
        s.base = at.base; s.from = at.from; s.to = at.to; s.backwards = at.backwards;
        return s;
    }
    void type(const text::Composed &c) override {
        std::vector<TypedClause> all;
        for (const text::Clause &k : c.clauses)
            all.push_back({k.at, k.length, k.line, k.bold, k.ink.has_value(), k.back.has_value(), k.rule.has_value(), k.ink.value_or(D2D1_COLOR_F{}), k.back.value_or(D2D1_COLOR_F{}), k.rule.value_or(D2D1_COLOR_F{})});
        const TypedStep s{c.at, c.length, c.text.data(), c.text.size(), c.from, c.to, c.composing, c.start, c.count, all.data(), all.size()};
        if (who) who->type(node, &s);
    }
    Rect boxOf(uint32_t from, uint32_t to) override { Rect r; if (who) who->boxOf(node, from, to, &r); return r; }
    Rect box() override { Rect r; if (who) who->box(node, &r); return r; }
    uint32_t placeOf(Point p) override { return who ? who->placeOf(node, plain::of(p)) : 0; }
    Window *shownIn() override { return who ? node->window() : nullptr; }
    Takes takes() override { return who ? Takes(who->takes(node)) : Takes::Nothing; }
    int scope() override { return who ? who->scope(node) : 0; }

    Node *const node;
    TypedCalls *who;
    LONG held = 1;
    text::Typing typing;
};
text::Typing &typing(IUnknown *t) { return static_cast<BloodTyped *>(t)->typing; }

menu::Item entry(Reader &r, const Ref &n, void (*chosen)(Node *, uint32_t)) {
    if (r.u32() == menu::LINE) { r.str(); r.str(); r.u32(); r.u32(); return menu::line(); }
    const std::string title(r.str()), chord(r.str());
    const bool off = r.flag();
    menu::Item one = menu::item(title, chord, [n, chosen, number = r.u32()] { if (Node *still = n.get()) chosen(still, number); });
    one.off = off;
    return one;
}
plain::Reader maybe(std::optional<std::string> s, bool *there) { *there = s.has_value(); return lend(std::move(s).value_or(std::string())); }
std::string_view view(const char *s, uint64_t n) { return {s, size_t(n)}; }
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

IUnknown *VeinTypedMake(Node *n, TypedCalls *who) { return static_cast<IUnknown *>(new BloodTyped(n, who)); }
void VeinTypedFocus(IUnknown *t, bool on) { typing(t).focus(on); }
void VeinTypedChanged(IUnknown *t) { typing(t).changed(); }
void VeinTypedPlaced(IUnknown *t) { typing(t).placed(); }
bool VeinTypedComposing(IUnknown *t) { return typing(t).composing(); }
void VeinTypedFinish(IUnknown *t) { typing(t).finish(); }
void VeinTypedRenewed(IUnknown *t) { typing(t).renewed(); }
void VeinTypedMessage(IUnknown *t, uint32_t message) { typing(t).message(message); }

void VeinHidePointer() { text::hidePointer(); }
void VeinActMenu(Node *n, plain::Point at, bool byKey) { if (auto *a = dynamic_cast<text::Acts *>(n)) text::actMenu(*n, *a, at, byKey); }
plain::Reader VeinActEntries(Node *n) {
    auto *a = dynamic_cast<text::Acts *>(n);
    const auto all = a ? text::actItems(*n, *a) : std::vector<menu::Item>();
    Bytes b;
    b.u32(uint32_t(all.size()));
    uint32_t act = 0; // they come in the order of `text::Act`
    for (const menu::Item &one : all) {
        const bool line = one.kind == menu::LINE;
        b.u32(line);
        b.str(one.symbol.empty() ? one.title : one.symbol + "|" + one.title);
        b.str(one.chord);
        b.u32(one.off);
        b.u32(line ? 0 : act++);
    }
    return lend(std::move(b.b));
}
void VeinOpenMenu(Node *n, plain::Point at, bool byKey, const uint8_t *entries, uint64_t length, void (*chosen)(Node *, uint32_t)) {
    Window *w = n->window();
    if (!w) return;
    std::vector<menu::Item> items;
    Reader r{entries, entries + length};
    for (uint32_t left = r.u32(); left && r.at < r.end; left--) items.push_back(entry(r, Ref(n), chosen));
    menu::tidy(items);
    const Matrix m = n->toWindow();
    const POINT p = w->screen({at.x * m._11 + at.y * m._21 + m._31, at.x * m._12 + at.y * m._22 + m._32});
    menu::Where where;
    where.over = w;
    where.anchor = {p.x, p.y, p.x, p.y};
    where.byKey = byKey;
    menu::open(std::move(items), std::move(where));
}
plain::Reader VeinOwnWord(uint32_t which) { return lend(std::string(which < words::COUNT ? words::own(words::Own(which)) : "")); }

void VeinWordsChanged(Node *n) { access::wordsChanged(n); }
void VeinSelectionChanged(Node *n) { access::selectionChanged(n); }

void VeinDropTakes(Node *n, TakesCalls *how) {
    // The node holds `how` for as long as it has this.
    drag::takes(n, {[how](Node &n, const drag::Over &o) { return how->over(&n, plain::of(o.at), &o.what, o.allowed, o.mods, const_cast<Node *>(o.from)); },
                    [how](Node &n) { how->left(&n); },
                    [how](Node &n, const drag::Over &o) { return how->dropped(&n, plain::of(o.at), &o.what, o.allowed, o.mods, const_cast<Node *>(o.from)); }});
}
bool VeinDropFilesWanted(const Node *n) { return drag::wantsFiles(n); }
void VeinCarryText(Node *from, const char *text, uint64_t length, const char *html, uint64_t htmlLength, const char *kind, uint64_t kindLength,
                   const char *own, uint64_t ownLength, uint32_t allowed, void (*done)(Node *, uint32_t)) {
    drag::Carry c;
    c.what.text = view(text, length);
    c.what.html = view(html, htmlLength);
    if (ownLength) c.what.data.emplace_back(view(kind, kindLength), view(own, ownLength));
    c.allowed = allowed;
    c.done = [me = Ref(from), done](uint32_t how) { if (Node *n = me.get()) done(n, how); };
    drag::carry(from, std::move(c));
}

plain::Reader VeinBoardText(bool *there) { return maybe(board::text(), there); }
bool VeinBoardHasText() { return board::hasText(); }
bool VeinBoardCopyText(const char *text, uint64_t length) { return board::copy(view(text, length)); }
void VeinBoardRead(void (*use)(board::Held *, IUnknown *), IUnknown *data) { if (board::Now now; now) use(&now, data); }
bool VeinHeldHas(board::Held *what, const char *kind, uint64_t length) { return what->has(view(kind, length)); }
plain::Reader VeinHeldText(board::Held *what, bool *there) { return maybe(what->text(), there); }
plain::Reader VeinHeldHtml(board::Held *what, bool *there) { return maybe(what->html(), there); }
plain::Reader VeinHeldData(board::Held *what, const char *kind, uint64_t length, bool *there) { return maybe(what->data(view(kind, length)), there); }
plain::Reader VeinHeldFiles(board::Held *what) {
    std::vector<std::string> all;
    for (auto &f : what->files()) all.push_back(narrow(f));
    return lend(all);
}

plain::Reader VeinFontFamily(const char *families, uint64_t length, bool mono, float size, IDWriteFontCollection **in) {
    auto [name, from] = text::family(view(families, length), mono, size);
    *in = from.Detach();
    return lend(narrow(name));
}
void VeinPaintEmoji(IDWriteTextLayout *layout, const wchar_t *text, uint64_t units) { text::paintEmoji(layout, {text, size_t(units)}); }

// ---- What the diff view alone asks for

bool VeinSelectable(Node *n) { auto *t = dynamic_cast<text::Selectable *>(n); return t && t->selectable(); }
uint32_t VeinSelectableLength(Node *n) { auto *t = dynamic_cast<text::Selectable *>(n); return t ? uint32_t(t->said().text.size()) : 0; }
uint32_t VeinSelectablePlace(Node *n, plain::Point p) { auto *t = dynamic_cast<text::Selectable *>(n); bool upper = false; return t ? t->placeAt(p, &upper) : 0; }
bool VeinPressesText() { return text::pressesText(); }
void VeinClearSelection() { text::clearSelection(); }
void VeinSelectOtherwise(bool (*mine)(Window *, Node *), bool (*can)(Node *, uint32_t), void (*act)(Node *, uint32_t)) {
    struct Other final : text::Acts {
        bool (*may)(Node *, uint32_t);
        void (*does)(Node *, uint32_t);
        Ref text;
        bool can(text::Act a) override { return may(text.get(), uint32_t(a)); }
        void act(text::Act a) override { does(text.get(), uint32_t(a)); }
    };
    static Other other;
    other.may = can;
    other.does = act;
    text::selectOtherwise([mine](Window &w, Node *n) -> text::Acts * {
        other.text = n ? Ref(n) : Ref();
        return mine(&w, n) ? &other : nullptr;
    });
}
}
#pragma clang diagnostic pop
