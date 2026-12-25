// What select.blood asks of C++ (blood_select.h), and what C++ keeps of the selection that Blood cannot hold: who selects
// otherwise, which select.h is told as a `std::function`. And the menu of a text over acts.blood, at the end.
#include "select.h"
#include "blood_select.h"
#include "../overlay/menu.h"

using namespace vein;

namespace {

/// Who selects otherwise. What it answers is there for good: select.blood keeps it as a number, for the menu that opens later.
std::function<text::Acts *(Window &, Node *)> &other() { static auto &one = *new std::function<text::Acts *(Window &, Node *)>; return one; }

struct SelectableOf final : Standing<SelectableCalls> {
    static text::Selectable *of(Node *n) { return dynamic_cast<text::Selectable *>(n); }
    bool STDMETHODCALLTYPE selectable(Node *n) override { text::Selectable *s = of(n); return s && s->selectable(); }
    uint32_t STDMETHODCALLTYPE units(Node *n) override { text::Selectable *s = of(n); return s ? uint32_t(s->said().text.size()) : 0; }
    void STDMETHODCALLTYPE said(Node *n, plain::Reader *out) override {
        text::Selectable *s = of(n);
        Bytes b;
        if (!s) { b.u32(0); b.u32(0); *out = lend(std::move(b.b)); return; }
        const text::Words &w = s->said();
        put(b, w.text);
        uint32_t held = 0;
        for (const text::Span &x : w.spans) held += x.holds;
        b.u32(held);
        for (const text::Span &x : w.spans) {
            if (!x.holds) continue;
            b.u32(x.at);
            b.u32(x.length);
            put(b, wide(x.says));
        }
        *out = lend(std::move(b.b));
    }
    /// How many units, and the units, to four.
    static void put(Bytes &b, std::wstring_view s) {
        b.u32(uint32_t(s.size()));
        b.b.append(reinterpret_cast<const char *>(s.data()), s.size() * 2);
        while (b.b.size() % 4) b.b.push_back(0);
    }
    uint32_t STDMETHODCALLTYPE placeAt(Node *n, plain::Point p, bool *upper) override { text::Selectable *s = of(n); *upper = false; return s ? s->placeAt(p, upper) : 0; }
    void STDMETHODCALLTYPE caretAt(Node *n, uint32_t at, bool upper, Rect *out) override { text::Selectable *s = of(n); *out = s ? s->caretAt(at, upper) : Rect{}; }
    void STDMETHODCALLTYPE lineAt(Node *n, uint32_t at, bool upper, uint32_t *from, uint32_t *to) override {
        text::Selectable *s = of(n);
        const auto [a, b] = s ? s->lineAt(at, upper) : std::pair<uint32_t, uint32_t>{0, 0};
        *from = a;
        *to = b;
    }
    void STDMETHODCALLTYPE chosen(Node *n, uint32_t from, uint32_t to) override { if (text::Selectable *s = of(n)) s->chosen(from, to); }
};

}

namespace vein::text {
void selectOtherwise(std::function<Acts *(Window &w, Node *text)> who) { other() = std::move(who); }
}

namespace vein {
extern "C" {

SelectableCalls *VeinAnySelectable() { static SelectableOf all; return &all; }

void VeinSelectLoad();
void VeinSelectStart() { VeinSelectLoad(); }

uint64_t VeinSelectOther(Window *w, Node *text) { return w && other() ? reinterpret_cast<uint64_t>(other()(*w, text)) : 0; }
bool VeinSelectOtherCan(uint64_t acts, uint32_t act) { return acts && reinterpret_cast<text::Acts *>(acts)->can(text::Act(act)); }
void VeinSelectOtherAct(uint64_t acts, uint32_t act) { if (acts) reinterpret_cast<text::Acts *>(acts)->act(text::Act(act)); }

void VeinSelectMenu(Window *over, POINT at, const uint8_t *items, uint64_t length, void (*chosen)(uint32_t n, IUnknown *data), IUnknown *data) {
    Reader r{items, items + length};
    const Com<IUnknown> held(data);
    std::vector<menu::Item> all;
    const uint32_t count = r.u32();
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t kind = r.u32();
        const std::string title(r.str()), chord(r.str());
        const bool off = r.flag();
        if (kind == menu::LINE) { all.push_back(menu::line()); continue; }
        all.push_back(menu::item(title, chord, [chosen, held, i] { chosen(i, held.Get()); }));
        all.back().off = off;
    }
    if (!over || all.empty()) return;
    menu::tidy(all);
    menu::Where where;
    where.over = over;
    where.anchor = {at.x, at.y, at.x, at.y};
    menu::open(std::move(all), std::move(where));
}
}
}

// ---- field.h over acts.blood: the menu of a text opens here, as a field's own entries in front of it have C++ functions

namespace vein::text {
std::vector<menu::Item> actItems(Node &n, Acts &) {
    std::string all;
    VeinActsItems(&n, out(all));
    Reader r{reinterpret_cast<const uint8_t *>(all.data()), reinterpret_cast<const uint8_t *>(all.data() + all.size())};
    std::vector<menu::Item> items;
    for (uint32_t left = r.u32(); left-- && r.at < r.end;) {
        const bool line = r.flag();
        const std::string title(r.str()), chord(r.str());
        const bool off = r.flag();
        const Act act = Act(r.u32());
        if (line) { items.push_back(menu::line()); continue; }
        items.push_back(menu::item(title, chord, [me = Ref(&n), act] { if (auto *a = dynamic_cast<Acts *>(me.get())) a->act(act); }));
        items.back().off = off;
    }
    return items;
}
void actMenu(Node &n, Acts &a, Point at, bool byKey, std::vector<menu::Item> before) {
    Window *w = n.window();
    if (!w) return;
    if (!before.empty()) before.push_back(menu::line());
    for (menu::Item &i : actItems(n, a)) before.push_back(std::move(i));
    const Matrix m = n.toWindow();
    const POINT p = w->screen({at.x * m._11 + at.y * m._21 + m._31, at.x * m._12 + at.y * m._22 + m._32});
    menu::Where where;
    where.over = w;
    where.anchor = {p.x, p.y, p.x, p.y};
    where.byKey = byKey;
    menu::open(std::move(before), std::move(where));
}
std::vector<std::string> pastedFiles() {
    std::string all;
    VeinActsPasted(out(all));
    Reader r{reinterpret_cast<const uint8_t *>(all.data()), reinterpret_cast<const uint8_t *>(all.data() + all.size())};
    std::vector<std::string> paths;
    for (uint32_t left = r.u32(); left-- && r.at < r.end;) paths.emplace_back(r.str());
    return paths;
}
}
