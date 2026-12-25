// The selection in texts, and across those of one view: which texts take part, where a point falls, what is selected of each and
// what Copy takes. It follows host/shared/across.blood and host/mac/prose.blood. Facets 530, 531, 680 and 681.
#include "select.h"
#include "edit.h"
#include "../access/access.h"
#include "../drop/clipboard.h"
#include "../overlay/words.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <unordered_map>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")

namespace vein::text {

// ---- What Blood says of views and texts

/// 1 for a text view, 2 for `select_together`; the slot that hears of the text view, and that of a list whose app copies all of it.
struct Together : Extra { uint32_t bits = 0, hears = 0, whole = 0; bool copies = false, waiting = false; };
struct RowOf : Extra { uint64_t key = 0; int64_t row = 0; };
/// What a text of a text view shows: its block, the byte of the block's words it starts at, whether it can be selected.
struct Tag : Extra { uint32_t block = 0, start = 0, selectable = 0; };

static Selectable *textIn(Node *n) {
    auto *s = dynamic_cast<Selectable *>(n);
    return s && s->selectable() ? s : nullptr;
}
/// The outermost view around `n` whose texts select together, else the text itself.
static Node *areaOf(Node *n) {
    Node *found = n;
    for (Node *v = n; v; v = v->parent) if (auto *t = v->get<Together>(); t && t->bits) found = v;
    return found;
}
static Node *groupOf(Node *n) {
    for (; n; n = n->parent) if (auto *t = n->get<Together>(); t && t->bits & 1) return n;
    return nullptr;
}

// ---- Places

/// Where a text is among those of the area: in which stretch between or in lists, which row of the list by its number and its
/// key, and which text of that.
struct Place { uint32_t part = 0; int64_t row = -1; uint64_t key = 0; uint32_t text = 0; };
static int order(const Place &a, const Place &b) {
    if (a.part != b.part) return a.part < b.part ? -1 : 1;
    if (a.row != b.row) return a.row < b.row ? -1 : 1;
    return a.text == b.text ? 0 : a.text < b.text ? -1 : 1;
}
/// Not a list's header, footer or empty slot, which do not move with its items.
static bool isItem(const Place &p) { return p.row > 0 && p.row < 0xFFFFFF00; }
/// A place between two characters of a text, which may have scrolled away.
struct Spot { Place place; uint32_t at = 0; Ref node; bool upper = false; };
/// A text that takes part now, its room in the area's points, and the row it is in.
struct Part { Place place; Node *node; Selectable *text; Rect frame; Node *item; };
using Parts = std::vector<Part>;
/// An item with a part selected, for when it has scrolled away: its texts, where they are in it, and how high it is.
struct Kept { Place place; std::vector<Words> texts; std::vector<Rect> frames; float height = 0; };
static const uint32_t END = UINT32_MAX;

static Point mapped(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }
static Rect boxIn(const Node &n, Rect r, const Node &area) {
    const Matrix m = n.toWindow();
    const Point a = area.local(mapped(m, {r.x, r.y})), b = area.local(mapped(m, {r.x + r.w, r.y + r.h}));
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)};
}

class Across final : public Acts {
public:
    // The selection: where it began and where it goes to. `whole`: Select All in a list whose app copies, where every item is
    // selected, also those without views, until an end is moved.
    Ref area;
    std::optional<Spot> from, to;
    bool whole = false;
    std::map<uint64_t, Kept> kept;
    std::vector<Ref> shown;     // the texts that show a part of it
    bool asked = false;
    float goal = -1;            // the x that Up and Down go back to
    // The press that is under way
    struct { bool down = false, moved = false; Point start, at; uint32_t unit = 1; Spot first, last; std::vector<Ref> scrolls; HWND window = nullptr; Timer timer = 0; } hold;

    Node *in() const { return area.get(); }
    bool any() const { return in() && (whole || (from && to && (order(from->place, to->place) || from->at != to->at))); }
    bool turned() const { const int o = order(from->place, to->place); return o > 0 || (!o && from->at > to->at); }
    const Spot &low() const { return turned() ? *to : *from; }
    const Spot &high() const { return turned() ? *from : *to; }

    // ---- The texts, in the order they are read

    static void walk(Node *v, Place &p, Node *item, Node *area, Parts &out) {
        // The views of a list are in no order: they go from item to item.
        if (!item) {
            std::vector<std::pair<const RowOf *, Node *>> items;
            for (Node *c : v->children) if (auto *r = c->get<RowOf>(); r && !c->hidden && !c->leaving) items.push_back({r, c});
            if (!items.empty()) {
                std::stable_sort(items.begin(), items.end(), [](auto &a, auto &b) { return a.first->row < b.first->row; });
                const uint32_t part = p.part + 1;
                for (auto &[r, c] : items) { Place in{part, r->row, r->key, 0}; visit(c, in, c, area, out); }
                p = {part + 1, -1, 0, 0};
                return;
            }
        }
        for (Node *c : v->children) if (!c->hidden && !c->leaving) visit(c, p, item, area, out);
    }
    static void visit(Node *n, Place &p, Node *item, Node *area, Parts &out) {
        // What is among the words of a text is copied with them, as the words it stands for.
        Selectable *t = textIn(n);
        if (!t) { walk(n, p, item, area, out); return; }
        out.push_back({p, n, t, boxIn(*n, {0, 0, n->frame.w, n->frame.h}, *area), item});
        p.text++;
    }
    Parts parts() const {
        Parts all;
        Place p;
        if (Node *a = in()) { if (textIn(a)) visit(a, p, nullptr, a, all); else walk(a, p, nullptr, a, all); }
        return all;
    }
    static Spot spot(const Part &p, uint32_t at, bool upper = false) { return {p.place, std::min(at, uint32_t(p.text->said().text.size())), Ref(p.node), upper}; }
    static const Part *find(const Parts &all, const Place &p) { for (auto &x : all) if (!order(x.place, p)) return &x; return nullptr; }
    /// The place nearest to a point of the window.
    std::optional<Spot> at(Point inWindow, const Parts &all) const {
        Node *a = in();
        if (!a || all.empty()) return {};
        const Point p = a->local(inWindow);
        const Part *on = nullptr, *above = nullptr;
        float nearest = FLT_MAX;
        for (auto &x : all) {
            const Rect &f = x.frame;
            if (p.y > f.y + f.h) { if (!above || f.y + f.h >= above->frame.y + above->frame.h - 0.5f) above = &x; continue; }
            if (p.y < f.y) continue;
            // On its lines: the nearest across, for cells side by side.
            const float dx = std::max({f.x - p.x, p.x - (f.x + f.w), 0.f});
            if (dx < nearest) { nearest = dx; on = &x; }
        }
        if (!on) return above ? spot(*above, END) : spot(all.front(), 0);
        bool upper = false;
        const uint32_t place = on->text->placeAt(on->node->local(inWindow), &upper);
        return spot(*on, place, upper);
    }
    /// What is selected of a text of `n` units.
    std::pair<uint32_t, uint32_t> range(const Place &p, uint32_t n) const {
        if (whole) return {0, n};
        if (!from || !to) return {0, 0};
        const Spot &a = low(), &b = high();
        const int x = order(p, a.place), y = order(p, b.place);
        if (x < 0 || y > 0) return {0, 0};
        const uint32_t start = x ? 0 : std::min(a.at, n), end = y ? n : std::min(b.at, n);
        return {start, std::max(start, end)};
    }

    // ---- Finding it again, and showing it

    /// Finds the ends again after the texts changed, and shows what is selected.
    Parts refresh() {
        Node *a = in();
        if (!a) { clear(); return {}; }
        Parts all = parts();
        if (whole && !all.empty()) { from = spot(all.front(), 0); to = spot(all.back(), END); }
        // Where the items are now that are still here. The others moved as far as the first of these did: items came or went
        // before them.
        std::unordered_map<uint64_t, Place> here;
        for (auto &x : all) if (x.item) here.emplace(x.place.key, x.place);
        struct { int64_t by = 0; int32_t parts = 0; bool found = false; } moved;
        auto look = [&](const Place &p) {
            if (moved.found || !isItem(p)) return;
            if (auto s = here.find(p.key); s != here.end()) moved = {s->second.row - p.row, int32_t(s->second.part) - int32_t(p.part), true};
        };
        if (from) look(from->place);
        if (to) look(to->place);
        for (auto &[key, k] : kept) look(k.place);
        auto now = [&](Place p) {
            if (p.row < 0) return p;
            if (auto s = here.find(p.key); s != here.end()) { p.row = s->second.row; p.part = s->second.part; }
            else { if (isItem(p)) p.row += moved.by; p.part = uint32_t(int32_t(p.part) + moved.parts); }
            return p;
        };
        for (auto *e : {&from, &to}) if (*e) {
            Spot &s = **e;
            s.place = now(s.place);
            // A text that others came before or left is still the same view.
            for (auto &x : all) if (x.node->id == s.node.id && x.place.key == s.place.key) { s.place = x.place; s.at = std::min(s.at, uint32_t(x.text->said().text.size())); break; }
        }
        for (auto &[key, k] : kept) k.place = now(k.place);
        show(all);
        keep(all);
        return all;
    }
    void show(const Parts &all) {
        std::vector<Ref> were = std::exchange(shown, {});
        for (auto &x : all) {
            const auto [a, b] = range(x.place, uint32_t(x.text->said().text.size()));
            const Ref r(x.node);
            const bool was = std::any_of(were.begin(), were.end(), [&](const Ref &o) { return o.id == r.id; });
            if (a < b) shown.push_back(r); else if (!was) continue;
            were.erase(std::remove_if(were.begin(), were.end(), [&](const Ref &o) { return o.id == r.id; }), were.end());
            choose(x.node, a, b);
        }
        for (Ref r : were) if (Node *n = r.get()) choose(n, 0, 0);
    }
    static void choose(Node *n, uint32_t a, uint32_t b);
    /// Keeps the words of the items the selection reaches, and forgets the others.
    void keep(const Parts &all) {
        if (whole || !any()) { kept.clear(); return; }
        Place a = low().place, b = high().place;
        a.text = 0; b.text = UINT32_MAX;
        for (size_t i = 0; i < all.size();) {
            size_t end = i + 1;
            if (!all[i].item) { i = end; continue; }
            while (end < all.size() && all[end].item == all[i].item) end++;
            const Place &p = all[i].place;
            if (order(p, a) >= 0 && order(p, b) <= 0) {
                Kept k;
                k.place = p;
                k.height = all[i].item->frame.h;
                const Rect o = boxIn(*all[i].item, {}, *in());
                for (size_t j = i; j < end; j++) { k.texts.push_back(all[j].text->said()); const Rect &f = all[j].frame; k.frames.push_back({f.x - o.x, f.y - o.y, f.w, f.h}); }
                kept[p.key] = std::move(k);
            }
            i = end;
        }
        for (auto i = kept.begin(); i != kept.end();) if (order(i->second.place, a) < 0 || order(i->second.place, b) > 0) i = kept.erase(i); else ++i;
    }

    void clear() {
        from.reset(); to.reset();
        whole = false;
        kept.clear();
        area = {};
        goal = -1;
        for (Ref r : std::exchange(shown, {})) if (Node *n = r.get()) choose(n, 0, 0);
    }
    void begin(Node *a) { if (area.id != a->id) { clear(); area = Ref(a); } }

    // ---- What Copy takes: cells of a line apart by tabs, lines by line breaks, paragraphs by empty lines

    std::wstring copied() {
        std::vector<Kept> groups;
        const Parts all = refresh();
        for (auto &[key, k] : kept) groups.push_back(k);
        // The texts outside lists are a group for each part, and so is every item.
        const size_t items = groups.size();
        for (auto &x : all) {
            if (x.item && !whole) continue;
            Kept *k = groups.size() > items ? &groups.back() : nullptr;
            if (!k || k->place.part != x.place.part || k->place.row != x.place.row) { groups.push_back({x.place, {}, {}, 0}); k = &groups.back(); if (x.item) k->height = x.item->frame.h; }
            Rect f = x.frame;
            if (x.item) { const Rect o = boxIn(*x.item, {}, *in()); f.x -= o.x; f.y -= o.y; }
            k->texts.push_back(x.text->said());
            k->frames.push_back(f);
        }
        std::stable_sort(groups.begin(), groups.end(), [](auto &a, auto &b) { return order(a.place, b.place) < 0; });
        std::wstring out;
        float y = 0, end = 0, over = 0; // where the last text is, and how much of its item is under it
        const Kept *last = nullptr;
        for (const Kept &k : groups) for (size_t i = 0; i < k.texts.size(); i++) {
            Place p = k.place;
            // Outside lists a group may begin later than its part.
            p.text += uint32_t(i);
            const auto [a, b] = range(p, uint32_t(k.texts[i].text.size()));
            if (a >= b) continue;
            const Rect &f = k.frames[i];
            const bool line = last == &k && std::abs(f.y - y) < 1;
            if (last) {
                const float gap = last == &k ? f.y - end : last->place.part == k.place.part && k.place.row >= 0 ? over + f.y : FLT_MAX;
                out += line ? L"\t" : gap < 10 ? L"\n" : L"\n\n";
            }
            out += text::copied(k.texts[i], a, b);
            last = &k;
            y = f.y;
            end = line ? std::max(f.y + f.h, end) : f.y + f.h;
            over = k.height - end;
        }
        return out;
    }

    // ---- As an Edit menu has it

    bool can(Act a) override { return a == Act::Copy ? any() : a == Act::SelectAll && in(); }
    void act(Act a) override {
        Node *n = in();
        if (!n) return;
        if (a == Act::SelectAll) { selectAll(); return; }
        if (a != Act::Copy || !any()) return;
        // Then the list is asked, and its app copies.
        if (auto *t = n->get<Together>(); whole && t && t->copies) { emit(t->whole, 5502); return; }
        if (const std::wstring s = copied(); !s.empty()) board::copy(narrow(s));
    }
    void selectAll() {
        const Parts all = parts();
        if (all.empty()) return;
        from = spot(all.front(), 0);
        to = spot(all.back(), END);
        auto *t = in()->get<Together>();
        whole = t && t->copies;
        refresh();
    }

    // ---- Keys: Shift moves the end that moved last

    Rect caretIn(const Part &p, const Spot &s) const { return boxIn(*p.node, p.text->caretAt(std::min(s.at, uint32_t(p.text->said().text.size())), s.upper), *in()); }
    bool extend(const Key &k) {
        const Parts all = refresh();
        const Part *on = to ? find(all, to->place) : nullptr;
        if (!on || all.empty()) return false;
        const bool ctrl = k.mods & M_CTRL, forth = k.vk == VK_DOWN || k.vk == VK_NEXT;
        const size_t i = size_t(on - all.data());
        const std::wstring &text = on->text->said().text;
        std::optional<Spot> next;
        if (k.vk == VK_UP || k.vk == VK_DOWN) {
            const Rect c = caretIn(*on, *to);
            if (goal < 0) goal = c.x;
            if (!ctrl) {
                const float step = std::max(c.h * 0.75f, 4.f), first = all.front().frame.y, last = all.back().frame.y + all.back().frame.h;
                Node *a = in();
                const Matrix m = a->toWindow();
                // The next line that is another, over the room between texts.
                for (float y = c.y + c.h / 2 + (forth ? step : -step); !next && y > first - step && y < last + step; y += forth ? step : -step) {
                    auto s = at(mapped(m, {goal, y}), all);
                    const Part *there = s ? find(all, s->place) : nullptr;
                    if (!there) break;
                    const Rect r = caretIn(*there, *s);
                    const float middle = r.y + r.h / 2;
                    if (forth ? middle > c.y + c.h : middle < c.y) next = s;
                }
            }
            if (!next) next = forth ? spot(all.back(), END) : spot(all.front(), 0);
        } else {
            goal = -1;
            if (k.vk == VK_HOME || k.vk == VK_END) {
                const bool end = k.vk == VK_END;
                if (ctrl) next = end ? spot(all.back(), END) : spot(all.front(), 0);
                else { const auto [a, b] = on->text->lineAt(to->at, to->upper); next = spot(*on, end ? b : a, end); }
            } else {
                // Forward is to the right where the text runs that way.
                const bool on_ = (k.vk == VK_RIGHT) != runsBack(text);
                const uint32_t p = to->at;
                if (on_ ? p >= text.size() : p == 0) {
                    if (on_ && i + 1 < all.size()) next = spot(all[i + 1], 0); else if (!on_ && i > 0) next = spot(all[i - 1], END);
                } else next = spot(*on, ctrl ? on_ ? bounds::nextWord(text, p) : bounds::prevWord(text, p) : on_ ? bounds::next(text, p) : bounds::prev(text, p));
            }
        }
        if (!next) return true;
        to = next;
        whole = false;
        const Parts again = refresh();
        if (const Part *p = to ? find(again, to->place) : nullptr) { Rect r = p->text->caretAt(to->at, to->upper); r.w = 2; showPart(p->node, r); }
        return true;
    }

    // ---- The pointer

    void press(Node &n, Point p, uint32_t clicks, uint32_t mods) {
        Window *w = n.window();
        Selectable *t = textIn(&n);
        if (!w || !t) return;
        // The keyboard is with this now. A list or a button that has it keeps it, so that its keys go on.
        if (Node *f = w->focused(); f && f->focusable()) w->focus(nullptr);
        Node *a = areaOf(&n);
        const Point in = mapped(n.toWindow(), p);
        const bool more = mods & M_SHIFT && area.id == a->id && from;
        if (!more) { clear(); area = Ref(a); }
        const Parts all = parts();
        const Part *on = nullptr;
        for (auto &x : all) if (x.node == &n) on = &x;
        if (!on) { clear(); return; }
        bool upper = false;
        Spot s = spot(*on, t->placeAt(p, &upper));
        s.upper = upper;
        stop();
        hold.down = true;
        hold.moved = more || clicks > 1;
        hold.start = hold.at = in;
        hold.unit = more ? 1 : (clicks - 1) % 3 + 1;
        hold.window = w->hwnd();
        for (Node *v = scrollAround(&n); v; v = scrollAround(v->parent)) hold.scrolls.push_back(Ref(v));
        whole = false;
        goal = -1;
        if (more) { hold.first = hold.last = *from; to = s; }
        else { hold.first = hold.last = s; spread(hold.first, hold.last, *t); from = hold.first; to = hold.last; }
        refresh();
    }
    /// Both ends to those of the word or the paragraph they are in.
    void spread(Spot &a, Spot &b, Selectable &t) const {
        const std::wstring &s = t.said().text;
        if (hold.unit == 1) return;
        a.at = (hold.unit == 2 ? bounds::word(s, a.at, false) : bounds::paragraph(s, a.at)).first;
        b.at = (hold.unit == 2 ? bounds::word(s, b.at, false) : bounds::paragraph(s, b.at)).second;
        a.upper = b.upper = false;
    }
    void moves(Point p) {
        hold.at = p;
        if (!hold.moved && std::hypot(p.x - hold.start.x, p.y - hold.start.y) < 3) return;
        hold.moved = true;
        reach();
        if (!hold.timer) hold.timer = every(30, [this] { pull(); });
    }
    /// The selection goes to where the pointer is.
    void reach() {
        const Parts all = parts();
        auto s = at(hold.at, all);
        if (!s) return;
        // The press' own ends move with their texts, as those of the selection do.
        if (from) for (Spot *e : {&hold.first, &hold.last}) if (e->node.id == from->node.id) e->place = from->place;
        Spot a = *s, b = *s;
        if (const Part *p = find(all, s->place)) spread(a, b, *p->text);
        auto before = [](const Spot &x, const Spot &y) { const int o = order(x.place, y.place); return o < 0 || (!o && x.at < y.at); };
        if (before(a, hold.first)) { from = hold.last; to = a; } else { from = hold.first; to = before(b, hold.last) ? hold.last : b; }
        whole = false;
        refresh();
    }
    /// The pointer rests outside of what scrolls: it goes on there.
    void pull() {
        if (!hold.down || !Window::of(hold.window)) { stop(); return; }
        for (Ref r : hold.scrolls) {
            Node *s = r.get();
            if (!s) continue;
            const Rect box = seenOf(*s);
            const auto [x, y] = scrollWays(s);
            const auto past = [](float at, float from, float size) { const float by = at < from ? at - from : at > from + size ? at - from - size : 0; return by ? std::clamp(by * 0.3f, -60.f, 60.f) + (by < 0 ? -1 : 1) : 0; };
            const Point by{x ? past(hold.at.x, box.x, box.w) : 0, y ? past(hold.at.y, box.y, box.h) : 0};
            if ((by.x || by.y) && scrollBy(s, by)) { reach(); return; }
        }
    }
    void stop() {
        vein::cancel(hold.timer);
        hold = {};
    }
};
static Across &across() { static Across &one = *new Across; return one; }

// ---- What a text view hears

/// Tells Blood what the texts of a group have selected, once the changes of this turn are over, once for each group.
static void report(Node *group) {
    auto *t = group ? group->get<Together>() : nullptr;
    if (!t || t->waiting) return;
    t->waiting = true;
    post([r = Ref(group)] {
        Node *group = r.get();
        auto *t = group ? group->get<Together>() : nullptr;
        if (!t) return;
        t->waiting = false;
        Across &a = across();
        Bytes texts;
        uint32_t n = 0;
        if (a.in() && a.any()) for (auto &x : a.parts()) {
            auto *tag = x.node->get<Tag>();
            if (!tag || groupOf(x.node) != group) continue;
            const Words &w = x.text->said();
            const auto [from, to] = a.range(x.place, uint32_t(w.text.size()));
            if (from >= to) continue;
            texts.u32(tag->block); texts.u32(tag->start); texts.u32(copiedLength(w, from)); texts.u32(copiedLength(w, to));
            n++;
        }
        Bytes b;
        b.u32(a.hold.down); b.u32(n);
        b.b += texts.b;
        emit(t->hears, 6300, 0, b);
    });
}
void Across::choose(Node *n, uint32_t a, uint32_t b) {
    if (auto *t = dynamic_cast<Selectable *>(n)) t->chosen(a, b);
    report(groupOf(n));
}

// ---- For the texts

void pressText(Node &n, Point p, uint32_t clicks, uint32_t mods) { across().press(n, p, clicks, mods); }
bool pressesText() { return across().hold.down; }
bool draggedText() { return across().hold.moved; }
void selectText(Node &n, uint32_t from, uint32_t to) {
    Across &a = across();
    a.begin(areaOf(&n));
    for (auto &x : a.parts()) if (x.node == &n) { a.from = Across::spot(x, from); a.to = Across::spot(x, to); }
    a.whole = false;
    a.refresh();
}
void textsChanged() {
    Across &a = across();
    if (!a.from || a.asked) return;
    a.asked = true;
    afterCommit([] { across().asked = false; if (across().from) across().refresh(); });
}
void clearSelection() {
    Across &a = across();
    a.clear();
    if (!a.hold.down) return;
    a.stop();
    a.hold.moved = true;
}
static std::function<Acts *(Window &, Node *)> &other() { static std::function<Acts *(Window &, Node *)> one; return one; }
void selectOtherwise(std::function<Acts *(Window &, Node *)> who) { other() = std::move(who); }
static Acts *otherwise(Window &w, Node *text) { return other() ? other()(w, text) : nullptr; }

Acts *acting(Window &w) {
    if (auto *a = dynamic_cast<Acts *>(w.focused())) return a;
    if (Acts *a = otherwise(w, nullptr)) return a;
    Node *n = across().in();
    return n && n->window() == &w ? &across() : nullptr;
}

// ---- Links

bool tellsLinks(const Node &n) { return n.get<Tag>(); }
static std::string goesTo(const std::string &link) { return link.substr(0, link.find('\n')); }
/// As the pointer shows it: its title over it, a long one cut in the middle, its scheme and host whole.
static std::wstring whereTo(const std::string &link) {
    std::wstring url = wide(goesTo(link)), title = goesTo(link).size() < link.size() ? wide(link.substr(goesTo(link).size() + 1)) : L"";
    if (url.size() > 72) {
        const size_t scheme = url.find(L"://");
        size_t host = scheme == url.npos ? 0 : url.find(L'/', scheme + 3);
        if (host == url.npos) host = url.size();
        const size_t keep = std::max<size_t>(host, 40);
        if (keep + 24 < url.size()) url = url.substr(0, keep) + L"\u2026" + url.substr(url.size() - 24);
    }
    return title.empty() ? url : title + L"\n" + url;
}
static struct { HWND window = nullptr, over = nullptr; Timer timer = 0; Ref node; std::string link; std::wstring words; } tip;
static TTTOOLINFOW tipTool() {
    TTTOOLINFOW t{UINT(TTTOOLINFOW_V1_SIZE)};
    t.uFlags = TTF_TRACK | TTF_ABSOLUTE | TTF_TRANSPARENT;
    t.hwnd = tip.over;
    t.lpszText = tip.words.data();
    return t;
}
static void hideTip() {
    vein::cancel(tip.timer);
    tip.timer = 0;
    if (HWND h = std::exchange(tip.window, nullptr)) DestroyWindow(h);
}
static void showTip() {
    tip.timer = 0;
    Node *n = tip.node.get();
    Window *w = n ? n->window() : nullptr;
    if (!w || scripted()) return;
    static const bool ready = [] { INITCOMMONCONTROLSEX all{sizeof all, ICC_WIN95_CLASSES}; return InitCommonControlsEx(&all) != FALSE; }();
    if (!ready) return;
    tip.over = w->hwnd();
    tip.words = whereTo(tip.link);
    tip.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, tip.over, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!tip.window) return;
    if (dark()) SetWindowTheme(tip.window, L"DarkMode_Explorer", nullptr);
    TTTOOLINFOW t = tipTool();
    SendMessageW(tip.window, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&t));
    // With a width of its own it breaks the title from the address.
    SendMessageW(tip.window, TTM_SETMAXTIPWIDTH, 0, LPARAM(600 * w->scale()));
    POINT p;
    GetCursorPos(&p);
    SendMessageW(tip.window, TTM_TRACKPOSITION, 0, MAKELPARAM(p.x, p.y + int(20 * w->scale())));
    SendMessageW(tip.window, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&t));
}
void showLink(Node *n, const std::string &link) {
    if (tip.link == link && (link.empty() || tip.node.get() == n)) return;
    hideTip();
    tip.node = Ref(n);
    tip.link = link;
    if (link.empty()) return;
    UINT ms = 400;
    SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0, &ms, 0);
    tip.timer = after(ms, showTip);
}
void leaveLink(const Node &n) { if (!tip.link.empty() && tip.node.id == n.id) showLink(nullptr, {}); }

static std::pair<std::vector<menu::Item>, menu::Where> offered;
bool textMenu(Node &n, Point p, const std::string &link) {
    std::vector<menu::Item> items;
    Window *w = n.window();
    if (!w) return false;
    if (!link.empty() && tellsLinks(n)) {
        static const char *const OPEN[] = {"Open link", "リンクを開く", "打开链接", "開啟連結", "링크 열기", "Link öffnen", "Ouvrir le lien", "Abrir enlace", "Abrir link", "Открыть ссылку", "Apri link"};
        static const char *const COPY[] = {"Copy link", "リンクをコピー", "复制链接", "複製連結", "링크 복사", "Link kopieren", "Copier le lien", "Copiar enlace", "Copiar link", "Скопировать ссылку", "Copia link"};
        items.push_back(menu::item(std::string("arrow.up.right.square|") + OPEN[speaks()], {}, [r = Ref(&n), link] { if (Node *n = r.get()) emit(n->slot, 11, 0, link); }));
        items.push_back(menu::item(std::string("link|") + COPY[speaks()], {}, [link] { board::copy(goesTo(link)); }));
    } else {
        // The app's own menu goes before this one.
        for (Node *v = &n; v; v = v->outward()) if (v->paint.flags & F_MENU) return false;
    }
    if (Selectable *t = textIn(&n)) {
        Across &a = across();
        Acts *own = otherwise(*w, &n);
        bool upper = false;
        const uint32_t at = t->placeAt(p, &upper);
        bool on = own && own->can(Act::Copy);
        Acts *copies = on ? own : &a, *all = own ? own : &a;
        for (auto &x : a.parts()) if (x.node == &n) { const auto [from, to] = a.range(x.place, uint32_t(t->said().text.size())); on = on || (from < to && at >= from && at <= to); }
        if (!on) { selectText(n, at, at); if (Node *f = w->focused(); f && f->focusable()) w->focus(nullptr); }
        items.push_back(menu::line());
        items.push_back(menu::item(std::string("doc.on.doc|") + words::own(words::Copy), "cmd+c", [copies] { copies->act(Act::Copy); }));
        items.back().off = !copies->can(Act::Copy);
        items.push_back(menu::item(words::own(words::SelectAll), "cmd+a", [all] { all->act(Act::SelectAll); }));
    }
    if (items.empty()) return false;
    menu::tidy(items);
    menu::Where where;
    where.over = w;
    const POINT q = w->screen(mapped(n.toWindow(), p));
    where.anchor = {q.x, q.y, q.x, q.y};
    offered = {std::move(items), std::move(where)};
    return true;
}
void openTextMenu() {
    auto [items, where] = std::exchange(offered, {});
    if (!items.empty()) menu::open(std::move(items), std::move(where));
}

// ---- What the core tells

static bool keyed(Window &w, const Key &k) {
    Across &a = across();
    Node *n = a.in();
    if (!k.down) return false;
    const uint32_t m = k.mods;
    const bool ours = n && n->window() == &w && a.from;
    if (m == M_CTRL && (k.vk == 'C' || k.vk == VK_INSERT || k.vk == 'A')) {
        const Act act = k.vk == 'A' ? Act::SelectAll : Act::Copy;
        if (Acts *o = otherwise(w, ours ? n : nullptr); o && o->can(act)) { o->act(act); return true; }
    }
    if (!ours) return false;
    if (m == M_CTRL && (k.vk == 'C' || k.vk == VK_INSERT)) { if (!a.any()) return false; a.act(Act::Copy); return true; }
    if (m == M_CTRL && k.vk == 'A') { a.selectAll(); return true; }
    if (!(m & M_SHIFT) || m & (M_ALT | M_WIN)) return false;
    switch (k.vk) { case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_HOME: case VK_END: return a.extend(k); }
    return false;
}
/// Something under a press takes it, which leaves the selection alone: a button that does something with what is selected.
static bool acted(Node *n) {
    for (; n; n = n->outward()) if (isScroll(n) || n->paint.flags & (F_TAP | F_DOUBLE | F_DRAG | F_PRESS)) return !isScroll(n);
    return false;
}
static void pointed(Window &w, uint32_t phase, Point p, Node *under) {
    Across &a = across();
    if (phase == P_DOWN) {
        showLink(nullptr, {});
        if (!a.from) return;
        if (textIn(under) || acted(under) || (under && under->covers(under->local(p)))) return;
        a.clear();
        return;
    }
    if (!a.hold.down) return;
    if (a.hold.window != w.hwnd()) return;
    if (phase == P_MOVE) { a.moves(p); return; }
    const bool told = a.hold.moved;
    // After the text it began in, which asks whether it was dragged.
    post([] { if (!across().hold.down) across().stop(); });
    vein::cancel(a.hold.timer);
    a.hold.timer = 0;
    a.hold.down = false;
    if (told) for (Ref r : a.shown) if (Node *n = r.get()) report(groupOf(n));
}

VEIN_LOAD {
    auto mark = [](Node *n, uint32_t bit, bool on) {
        auto &t = n->ensure<Together>();
        t.bits = on ? t.bits | bit : t.bits & ~bit;
        const bool none = !t.bits;
        if (none) n->drop<Together>();
        if (none && across().area.id == n->id) across().clear(); else textsChanged();
    };
    onFacet(530, [=](uint32_t slot, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) n->ensure<Together>().hears = slot;
        mark(n, 1, r.has());
    });
    onFacet(680, [=](uint32_t slot, Node *n, Reader r) {
        if (!n) return;
        auto &t = n->ensure<Together>();
        t.copies = r.has() && r.u32() == 2;
        t.whole = slot;
        mark(n, 2, r.has());
    });
    onFacet(531, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) { n->drop<Tag>(); return; }
        auto &t = n->ensure<Tag>();
        t.block = r.u32(); t.start = r.u32(); t.selectable = r.u32();
    });
    onFacet(681, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) { auto &row = n->ensure<RowOf>(); row.key = r.u32(); row.key |= uint64_t(r.u32()) << 32; row.row = r.u32(); } else n->drop<RowOf>();
        textsChanged();
    });
    hooks().selected = keyed;
    hooks().pointer = pointed;
    hooks().focused = [](Window &w) {
        Across &a = across();
        Node *n = a.in();
        if (!n) return;
        // One selection at a time: a field that has the keyboard has its own.
        if (Node *f = w.focused(); w.active() && f && (f->types() || dynamic_cast<Acts *>(f))) { a.clear(); return; }
        if (n->window() == &w) for (Ref r : a.shown) if (Node *t = r.get()) t->redraw();
    };
    hooks().scrolled = [](Node &) { showLink(nullptr, {}); };
    hooks().closing = [](Window &w) {
        if (tip.over == w.hwnd()) showLink(nullptr, {});
        if (Node *n = across().in(); n && n->window() == &w) { across().stop(); across().clear(); }
    };
}
}
