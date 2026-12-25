// `navtabs` and `navtab`: tabs along the top, as the navigation view of Windows 11 has them, and the content of the chosen one
// below. Every tab keeps its content; the others are hidden. Those there is no room for are in a menu at the end.
#include "nav.h"
#include "../controls/button.h"
#include "../overlay/words.h"
#include <cmath>

namespace vein::nav {
using namespace controls;

class Tabs;
class Tab final : public Room {
public:
    uint32_t flags = 0;
    std::string title, symbol, badge;
    bool searches() const { return flags & 2; }
    bool off() const { return flags & 4; }
    void args(Reader r) override;
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_TAB_PANEL; a.name = titleOf(title).name(); }
};

/// The row of tabs. Its parts are the places of the tabs among each other.
class TabRow final : public Control {
public:
    static constexpr int MORE = 1 << 20;
    static constexpr float ITEM = 40, PAD = 12, EDGE = 4;
    explicit TabRow(Tabs &of) : of(of) {}
    static float high() { return std::ceil(std::max(ITEM * textScale(), ITEM)) + 2 * EDGE; }

    void set(const std::vector<Tab *> &tabs, int chosen, VeinColor color);
    void setFrame(Rect r, bool animate) override {
        const bool other = r.w != frame.w || r.h != frame.h;
        Control::setFrame(r, animate);
        if (other) lay(true);
    }
    int partAt(Point p) override {
        for (int i = 0; i < int(items.size()); i++) if (items[i].shown && items[i].at.contains(p)) return items[i].off ? -1 : i;
        return more.w > 0 && more.contains(p) ? MORE : -1;
    }
    bool press(const Press &p) override {
        if (p.phase == P_HOVER) if (const int i = partAt(p.at); i != about) {
            hideTip(this);
            about = i;
            tip = i == MORE ? words::own(words::More) : i >= 0 && items[i].caption.title().text.empty() ? items[i].caption.title().name() : "";
        }
        return Control::press(p);
    }
    Rect tipped() override { return spot(about); }
    int chosen() override { return cursor; }
    Rect ringed() override { return cursor >= 0 ? inset(spot(cursor), 1) : Rect{}; }
    void act(int part, uint32_t) override;
    bool key(const Key &k) override;
    void focus(bool on, Focused how) override { if (on) cursor = at; Control::focus(on, how); }
    bool moves(double ms) override { return left.moves(ms) || right.moves(ms); }
    void draw(Draw &d) override;
    /// The next one that can be chosen, or -1.
    int next(int from, int by, bool around) const {
        const int n = int(items.size());
        for (int k = 1; k <= n; k++) {
            const int i = around ? ((from + by * k) % n + n) % n : from + by * k;
            if (i < 0 || i >= n) return -1;
            if (!items[i].off) return i == from ? -1 : i;
        }
        return -1;
    }

    void axAbout(uint32_t part, access::About &a) override {
        if (!part) { a.role = access::R_TAB_LIST; a.cols = int64_t(items.size()); return; }
        if (int(part) - 1 == MORE) { a.role = access::R_BUTTON; a.name = words::own(words::More); a.popup = a.presses = true; a.expanded = open ? 2 : 1; return; }
        if (part > items.size()) return;
        const Item &i = items[part - 1];
        a.role = access::R_TAB;
        a.name = i.caption.title().name();
        a.more = i.badge.text();
        a.selected = int(part) - 1 == at;
        a.disabled = i.off;
        a.col = part - 1;
        a.presses = true;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        if (part) return out;
        for (size_t i = 0; i < items.size(); i++) if (items[i].shown) out.push_back({uint32_t(i + 1)});
        if (more.w > 0) out.push_back({MORE + 1});
        return out;
    }
    Rect axPlace(uint32_t part) override { return spot(int(part) - 1); }
    uint32_t axFocus() override { return cursor >= 0 ? uint32_t(cursor + 1) : 0; }
    bool axPress(uint32_t part) override {
        const int i = int(part) - 1;
        if (i != MORE && (i < 0 || i >= int(items.size()) || items[i].off)) return false;
        viaKey = true;
        const Ref still(this);
        act(i, 0);
        if (still) viaKey = false;
        return true;
    }
private:
    struct Item { Caption caption; Badge badge; Rect at; float wide = 0; bool off = false, last = false, shown = true; };
    Tabs &of;
    std::vector<Item> items;
    Rect more{};
    int at = -1, cursor = -1, about = -1;
    VeinColor tint{};
    motion::Number left, right;   // of the line under the chosen one
    bool lined = false;
    float scale = 0;
    /// While the menu is open only its button looks pressed.
    State seems(int i) const { return !open ? how(i) : i == MORE ? PRESSED : REST; }
    Rect spot(int i) const { return i == MORE ? more : i >= 0 && i < int(items.size()) && items[i].shown ? items[i].at : Rect{}; }
    void lay(bool at_once);
    void line(bool at_once);
};

class Tabs final : public Owner {
public:
    uint32_t at = 0, flags = 0;
    VeinColor tint{};
    TabRow *row;
    Tabs() { clip = 1; row = new TabRow(*this); putIn(row, this); seat(row); }
    void args(Reader r) override { at = r.u32(); flags = r.u32(); tint = r.color(); changed(); }
    void arrange() override {
        const float top = covered(*this), high = std::min(TabRow::high(), std::max(frame.h - top, 0.f));
        const Rect bar{0, top, frame.w, high}, room{0, top + high, frame.w, frame.h - top - high};
        place(*row, bar);
        std::vector<Ref> now;
        for (Tab *t : rooms<Tab>()) now.push_back(Ref(t));
        for (const Ref &r : now) if (Node *t = r.get()) static_cast<Tab *>(t)->give(room, 0);
    }
    /// The user chose one, by its place among those that are there.
    void pick(int which) {
        const auto all = rooms<Tab>();
        if (which < 0 || which >= int(all.size()) || all[which]->off()) return;
        const uint32_t index = all[which]->index;
        Bytes b;
        b.u32(index == at);
        emit(slot, ON_PICK, float(index), b);
    }
protected:
    void settle() override {
        const auto all = rooms<Tab>();
        int chosen = -1;
        for (int i = 0; i < int(all.size()); i++) if (all[i]->index == at) chosen = i;
        for (int i = 0; i < int(all.size()); i++) all[i]->show(i == chosen);
        row->dir = dir;
        row->set(all, chosen, tint);
        redraw();
    }
};

void Tab::args(Reader r) {
    index = r.u32(); flags = r.u32();
    title = std::string(r.str()); symbol = std::string(r.str()); badge = std::string(r.str());
    if (auto *t = dynamic_cast<Tabs *>(parent)) t->changed();
}

void TabRow::set(const std::vector<Tab *> &tabs, int chosen, VeinColor color) {
    const bool other = tabs.size() != items.size();
    items.resize(tabs.size());
    for (size_t i = 0; i < tabs.size(); i++) {
        const Tab &t = *tabs[i];
        Item &to = items[i];
        Title title = titleOf(t.title);
        if (!t.symbol.empty()) title.symbol = t.symbol;
        if (t.searches() && title.symbol.empty()) title.symbol = "magnifyingglass";
        if (t.searches() && title.name().empty()) title.label = words::own(words::Search);
        to.caption.set(title, {.size = 14}, 16);
        to.caption.gap = 8;
        to.badge.set(t.flags & 1, t.badge);
        to.off = t.off();
        to.last = t.searches();
    }
    at = chosen;
    if (cursor < 0 || cursor >= int(items.size()) || !(state & S_FOCUSED)) cursor = at;
    tint = color;
    about = -1;
    off = items.empty();
    lay(other);
    access::changed(this);
}
void TabRow::lay(bool at_once) {
    redraw();
    if (drawn.w <= 0 || items.empty()) { more = {}; return; }
    scale = textScale();
    const float high = drawn.h - 2 * EDGE;
    float end = drawn.w - EDGE, wide = 0;
    for (Item &i : items) {
        const Size badge = i.badge.size();
        i.wide = std::max(std::ceil(i.caption.size().w) + 2 * PAD + (badge.w > 0 ? badge.w + 8 : 0), ITEM);
        i.shown = true;
        if (i.last) end -= i.wide; else wide += i.wide;
    }
    float x = EDGE;
    more = {};
    if (wide > end - EDGE) {
        // As many as fit beside the button for the others, and among them the chosen one.
        const float room = end - EDGE - ITEM;
        const bool chosen = at >= 0 && !items[at].last;
        float left = room - (chosen ? items[at].wide : 0);
        bool full = false;
        for (int i = 0; i < int(items.size()); i++) {
            Item &one = items[i];
            if (one.last || i == at) continue;
            full = full || one.wide > left;
            one.shown = !full;
            if (!full) left -= one.wide;
        }
        if (chosen) items[at].wide = std::min(items[at].wide, std::max(room, ITEM));
    }
    bool hides = false;
    for (Item &i : items) if (!i.last) {
        if (!i.shown) { hides = true; continue; }
        i.at = turned({x, EDGE, i.wide, high});
        x += i.wide;
    }
    if (hides) more = turned({x, EDGE, ITEM, high});
    for (Item &i : items) if (i.last) { i.at = turned({end, EDGE, i.wide, high}); end += i.wide; }
    line(at_once);
}
/// The line under the chosen one goes there: the end ahead first, so that it stretches on the way.
void TabRow::line(bool at_once) {
    if (at < 0 || at >= int(items.size()) || !items[at].shown) { lined = false; return; }
    const Rect r = items[at].at;
    const float w = 16, x = r.x + (r.w - w) / 2;
    const bool ahead = x > left.goal();
    glide(*this, left, x, ahead ? 330 : 167, at_once || !lined);
    glide(*this, right, x + w, ahead ? 167 : 330, at_once || !lined);
    lined = true;
}
void TabRow::draw(Draw &d) {
    if (scale != textScale()) lay(true);
    const Palette &p = palette();
    for (int i = 0; i < int(items.size()); i++) {
        Item &one = items[i];
        if (!one.shown) continue;
        const State s = one.off ? OFF : seems(i);
        const Look l = look(SUBTLE, s);
        fill(d, inset(one.at, 1), 4, fade(i, l.fill));
        const Size badge = one.badge.size();
        const float tail = badge.w > 0 ? badge.w + 8 : 0;
        const bool flips = rtl();
        const Rect in{one.at.x + PAD + (flips ? tail : 0), one.at.y, one.at.w - 2 * PAD - tail, one.at.h};
        one.caption.draw(d, in, l.ink, MIDDLE, flips);
        if (tail > 0) one.badge.draw(d, {flips ? one.at.x + PAD + badge.w / 2 : one.at.x + one.at.w - PAD - badge.w / 2, one.at.y + one.at.h / 2}, one.off ? p.accentOff : accentOr(tint));
    }
    if (more.w > 0) {
        const Look l = look(SUBTLE, seems(MORE));
        fill(d, inset(more, 1), 4, fade(MORE, l.fill));
        glyph(d, glyphs::MORE, more, 16, l.ink);
    }
    if (lined) {
        const double t = now();
        const float a = float(left.at(t)), b = float(right.at(t));
        fill(d, {a, drawn.h - EDGE - 3, std::max(b - a, 1.f), 3}, 1.5f, accentOr(tint));
    }
}
void TabRow::act(int part, uint32_t) {
    if (part != MORE) { of.pick(part); return; }
    std::vector<menu::Item> list;
    for (int i = 0; i < int(items.size()); i++) {
        if (items[i].shown) continue;
        const Title &t = items[i].caption.title();
        menu::Item m;
        m.title = t.name();
        m.symbol = t.symbol;
        m.off = items[i].off;
        m.run = [r = Ref(&of), i] { if (Node *n = r.get()) static_cast<Tabs *>(n)->pick(i); };
        list.push_back(std::move(m));
    }
    openMenu(*this, std::move(list), menu::BELOW, 0, more);
}
bool TabRow::key(const Key &k) {
    if (!k.down || off || k.mods) return Control::key(k);
    int to = -1;
    switch (k.vk) {
        case VK_LEFT: to = next(at, rtl() ? 1 : -1, false); break;
        case VK_RIGHT: to = next(at, rtl() ? -1 : 1, false); break;
        case VK_HOME: to = next(-1, 1, false); break;
        case VK_END: to = next(int(items.size()), -1, false); break;
        default: return Control::key(k);
    }
    if (to >= 0 && to != at) { cursor = to; of.pick(to); }
    return true;
}

VEIN_LOAD {
    onNative("navtabs", [] { return new Tabs; });
    onNative("navtab", [] { return new Tab; });
    // Ctrl+Tab and Ctrl+Page Down go on to the next tab, of the innermost tabs around the keyboard.
    hooks().unused = [](Window &w, const Key &k) {
        const bool tab = k.vk == VK_TAB && !((k.mods ^ M_CTRL) & ~uint32_t(M_SHIFT)), page = (k.vk == VK_NEXT || k.vk == VK_PRIOR) && k.mods == M_CTRL;
        if (!k.down || (!tab && !page)) return false;
        Tabs *to = nullptr;
        for (Node *n = w.focused(); n && !to; n = n->outward()) to = dynamic_cast<Tabs *>(n);
        // With nothing around it there has to be no doubt which are meant.
        if (!to) if (const auto all = ownersIn<Tabs>(w); all.size() == 1) to = all[0];
        if (!to || !shows(to)) return false;
        if (Node *stage = hooks().stage ? hooks().stage(w) : nullptr; stage && !isIn(to, stage)) return false;
        const auto all = to->rooms<Tab>();
        int at = -1;
        for (int i = 0; i < int(all.size()); i++) if (all[i]->index == to->at) at = i;
        const int next = to->row->next(at, tab ? k.mods & M_SHIFT ? -1 : 1 : k.vk == VK_NEXT ? 1 : -1, true);
        if (next >= 0) to->pick(next);
        return true;
    };
}
}
