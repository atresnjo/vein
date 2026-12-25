// `navtoolbar` and `navitem`: the toolbar of the window, in its title bar where that is the app's own. Blood's nodes only say
// what is in it; a tool of the host's stands for each item, in a strip along the top of the window. Of several toolbars that
// show in a window the last one has the strip.
#include "nav.h"
#include "../controls/button.h"
#include "../controls/fields.h"
#include "../controls/segments.h"
#include <cmath>
#include <map>

namespace vein::nav {
using namespace controls;

enum { A_BUTTON, A_MENU, SEGMENTS, A_SEARCH, FLEXIBLE, SPACE, SIDEBAR, TRACKING };
enum { I_OFF = 1, I_PROMINENT = 2, I_BADGE = 8 };

class Toolbar;
class Strip;
class Item;

/// What a tool of any kind has to answer the strip.
class Tool {
public:
    Item *item = nullptr;          // null for the button of those there is no room for
    virtual ~Tool() = default;
    virtual Control &control() = 0;
    /// What the item says, once it is another.
    virtual void take() = 0;
    /// How wide it is at least, and how wide it would be.
    virtual float wants() = 0;
    virtual float least() { return wants(); }
    /// What stands for it in the menu.
    virtual menu::Item entry() = 0;
};

class Item final : public Node {
public:
    uint32_t index = 0, what = A_BUTTON, flags = 0, value = 0;
    std::string title, badge, hint, rest;
    Tool *tool = nullptr;
    bool folded = false;           // it is in the menu
    void args(Reader r) override;
    bool leaves() override;
    void gone() override;
    /// The rest of its arguments: a menu's entries, or the titles of segments.
    Reader more() const { const auto *p = reinterpret_cast<const uint8_t *>(rest.data()); return {p, p + rest.size()}; }
    Reader entriesIn() const { Reader r = more(); const std::string_view s = r.data(); const auto *p = reinterpret_cast<const uint8_t *>(s.data()); return {p, p + s.size()}; }
    Toolbar *bar() const;
};

static uint64_t made;
class Toolbar final : public Node {
public:
    const uint64_t turn = ++made;
    bool labels = false, stale = true;
    Toolbar();
    ~Toolbar() override;
    void args(Reader r) override { labels = r.flag(); stale = true; }
    std::vector<Item *> items() const {
        std::vector<Item *> all;
        for (Node *c : children) if (auto *i = c->leaving ? nullptr : dynamic_cast<Item *>(c)) all.push_back(i);
        std::stable_sort(all.begin(), all.end(), [](Item *a, Item *b) { return a->index < b->index; });
        return all;
    }
};
static auto &toolbars() { static auto &all = *new std::vector<Toolbar *>; return all; }
Toolbar::Toolbar() { toolbars().push_back(this); }
Toolbar::~Toolbar() { toolbars().erase(std::find(toolbars().begin(), toolbars().end(), this)); }

Toolbar *Item::bar() const { return dynamic_cast<Toolbar *>(parent); }
void Item::args(Reader r) {
    index = r.u32();
    const uint32_t kind = r.u32();
    r.u32(); // a place in the bar of a page
    flags = r.u32(); value = r.u32();
    title = std::string(r.str()); badge = std::string(r.str()); hint = std::string(r.str());
    rest = r.at && r.at < r.end ? std::string(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at)) : std::string();
    if (kind != what && tool) putAway(&tool->control());
    what = kind;
    if (tool) tool->take();
    if (Toolbar *b = bar()) b->stale = true;
}
bool Item::leaves() { if (Toolbar *b = bar()) b->stale = true; return Node::leaves(); }
void Item::gone() { if (tool) putAway(&tool->control()); }

// ---- The strip

class Strip final : public Node, public access::Speaks {
public:
    static constexpr float EDGE = 8, GAP = 4;
    Ref bar;                       // whose items are in it
    Tool *others;                  // the button of those there is no room for
    Ref stop;                      // the button that Tab goes to; the arrows go on from it
    float edge = -1;               // where the sidebar ended when it was laid out
    float beside = 0;              // how wide the window's own buttons were then
    float asked = 0;               // how high it was when the window got it

    Strip();
    static float high() { return std::ceil(std::max(48.f, metrics(2).height + 16)); }
    /// The items of a toolbar, with a tool for each that has something to show.
    void fill(Toolbar &from);
    void lay();
    void setFrame(Rect r, bool animate) override { const bool other = r.w != frame.w || r.h != frame.h; Node::setFrame(r, animate); if (other) lay(); }
    void draw(Draw &d) override { if (!punch(d, *this)) controls::fill(d, {0, 0, drawn.w, drawn.h}, 0, palette().page); }
    void gone() override;
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_TOOLBAR; }
    /// The keyboard goes on to another button: by one, or with 2 to an end.
    bool move(Control &from, int by);
    std::vector<menu::Item> folded() const;
private:
    std::vector<Item *> items() const { auto *b = static_cast<Toolbar *>(bar.get()); return b ? b->items() : std::vector<Item *>(); }
};
static auto &strips() { static auto &all = *new std::map<Window *, Strip *>; return all; }

static void told(const Item &i, uint32_t code, float b = 0) { emit(i.slot, code, b); }

/// What the buttons of a toolbar do alike: a click leaves the keyboard where it is, and of all of them one is a stop of Tab.
template <class Base> class Keyed : public Base, public Tool {
public:
    Control &control() override { return *this; }
    Strip *strip() const { return static_cast<Strip *>(this->parent); }
    bool has() const { Window *w = this->window(); return w && w->focused() == this; }
    bool focusable() override { return Base::focusable() && (has() || (this->held < 0 && strip() && strip()->stop.id == this->id)); }
    /// The pointer reaches them all, also those Tab goes past.
    bool hits(Point p) override { return !this->off && Rect{0, 0, this->frame.w, this->frame.h}.contains(p); }
    void focus(bool on, Focused how) override { if (on && strip()) strip()->stop = Ref(this); Base::focus(on, how); }
    bool key(const Key &k) override {
        if (k.down && !k.mods && strip()) switch (k.vk) {
            case VK_LEFT: return strip()->move(*this, this->rtl() ? 1 : -1);
            case VK_RIGHT: return strip()->move(*this, this->rtl() ? -1 : 1);
            case VK_HOME: return strip()->move(*this, -2);
            case VK_END: return strip()->move(*this, 2);
        }
        return Base::key(k);
    }
    void gone() override { if (item) item->tool = nullptr; Base::gone(); }
};

/// A button, a menu's or the sidebar's.
class PushTool final : public Keyed<Button> {
public:
    explicit PushTool(Item *of) { item = of; }
    void take() override {
        Said s;
        s.look = item && item->flags & I_PROMINENT ? PROMINENT : TOOLBAR;
        s.flags = item && item->flags & I_OFF ? B_DISABLED : 0;
        s.title = title();
        set(s);
        mark.set(item && item->what == A_BUTTON && item->flags & I_BADGE, item ? item->badge : "");
    }
    std::string title() const {
        if (!item) return std::string("ellipsis#") + words::own(words::More) + "|";
        if (item->what == SIDEBAR) return std::string("sidebar.left#") + words::own(words::Sidebar) + "|";
        const Title t = titleOf(item->title);
        const Toolbar *b = item->bar();
        // Beside its symbol the title only stands when the app wants labels.
        return !t.symbol.empty() && !t.text.empty() && b && !b->labels ? t.symbol + "#" + t.text + "|" : item->title;
    }
    bool opens() const { return !item || item->what == A_MENU; }
    bool points() const { return item && item->what == A_MENU && !bare(); }
    float tail() override { return points() ? 18 : 0; }
    float wants() override {
        const Size z = mark.size();
        const float w = Button::natural(said, 1000, tail()).w;
        return bare() ? std::max(w + 8, 32 + (z.w > 6 ? z.w : 0)) : w + (z.w > 0 && !bare() ? z.w : 0);
    }
    void act(int, uint32_t) override {
        if (!item) { openMenu(*this, strip() ? strip()->folded() : std::vector<menu::Item>()); return; }
        if (item->what == A_MENU) { openMenu(*this, entries(item->entriesIn(), chose())); return; }
        if (item->what != SIDEBAR) { told(*item, ON_ITEM); return; }
        if (Split *s = splitNear(*item)) toggleSidebar(*s);
    }
    std::function<void(uint32_t)> chose() const { return [to = Ref(item)](uint32_t id) { if (to) emit(to.slot, ON_ITEM, float(id)); }; }
    bool key(const Key &k) override {
        if (opens() && k.down && !off && k.vk == VK_DOWN && !(k.mods & ~uint32_t(M_ALT))) { viaKey = true; act(0, 0); viaKey = false; return true; }
        return Keyed::key(k);
    }
    void draw(Draw &d) override {
        Button::draw(d);
        if (points()) glyph(d, glyphs::DOWN, turned({drawn.w - 24, 0, 12, drawn.h}), 10, off ? palette().off : palette().second);
        if (!mark.on()) return;
        // On the corner of a symbol, or at the end of the words.
        const Size z = mark.size();
        const Rect at = turned(bare() ? Rect{drawn.w / 2 + 2, 2, z.w, z.h} : Rect{drawn.w - z.w - 4, 3, z.w, z.h});
        mark.draw(d, {at.x + at.w / 2, at.y + at.h / 2}, off ? palette().accentOff : said.look == PROMINENT ? palette().bad : palette().accent);
    }
    menu::Item entry() override {
        const Title t = titleOf(item->what == SIDEBAR ? title() : item->title);
        menu::Item m;
        m.title = t.name(); m.symbol = t.symbol; m.off = off;
        if (item->what == A_MENU) { m.opens = true; m.items = entries(item->entriesIn(), chose()); }
        else m.run = [to = Ref(item)] { if (auto *i = static_cast<Item *>(to.get())) { if (i->what != SIDEBAR) told(*i, ON_ITEM); else if (Split *s = splitNear(*i)) toggleSidebar(*s); } };
        return m;
    }
    void axAbout(uint32_t part, access::About &a) override {
        Button::axAbout(part, a);
        a.more = mark.text();
        if (opens()) { a.popup = true; a.expanded = open ? 2 : 1; }
        if (item && item->what == SIDEBAR) if (Split *s = splitNear(*item)) a.expanded = sidebarShows(*s) ? 2 : 1;
    }
    bool axExpand(uint32_t, bool on) override { if (opens() && !on) { menu::close(); return true; } return axPress(0); }
private:
    Badge mark;
};

class SegmentTool final : public Segments, public Tool {
public:
    explicit SegmentTool(Item *of) { item = of; }
    Control &control() override { return *this; }
    Bytes said() const {
        Bytes b;
        b.u32(item->value); b.u32(item->flags & I_OFF ? 4 : 0); b.u32(2); b.u32(0); b.u32(0);
        b.b += item->rest;
        return b;
    }
    static Reader read(const Bytes &b) { const auto *p = reinterpret_cast<const uint8_t *>(b.b.data()); return {p, p + b.b.size()}; }
    void take() override { const Bytes b = said(); Segments::args(read(b)); }
    float wants() override { const Bytes b = said(); return Segments::natural(read(b), 1000).w; }
    void tell(int i) override { told(*item, ON_ITEM, float(i)); }
    void gone() override { item->tool = nullptr; Segments::gone(); }
    menu::Item entry() override {
        menu::Item m;
        Reader r = item->more();
        uint32_t at = 0;
        m.opens = true;
        m.off = off;
        for (auto &t : strings(r)) {
            menu::Item one = menu::item(titleOf(t).name());
            one.symbol = titleOf(t).symbol;
            if (at == item->value) { one.mark = menu::DOT; m.title = one.title; }
            one.run = [to = Ref(item), at] { if (to) emit(to.slot, ON_ITEM, float(at)); };
            m.items.push_back(std::move(one));
            at++;
        }
        if (m.title.empty() && !m.items.empty()) m.title = m.items[0].title;
        return m;
    }
};

class SearchTool final : public Search, public Tool {
public:
    explicit SearchTool(Item *of) { item = of; }
    Control &control() override { return *this; }
    void take() override {
        entry_().sends = item->slot;
        Search::take({2, (item->flags & I_OFF) != 0, {}, item->title, item->hint.empty() ? words::own(words::Search) : item->hint});
        entry_().give(item->title);
        place();
    }
    float wants() override { return 240; }
    float least() override { return 120; }
    void tell(bool submits) override { if (submits) emit(item->slot, ON_SEARCH, 1, entry_().said()); else entry_().tell(ON_SEARCH); }
    void gone() override { item->tool = nullptr; Search::gone(); }
    /// It is never in the menu.
    menu::Item entry() override { return {}; }
private:
    Entry &entry_() { return Search::entry; }
};

static Tool *toolFor(Item &i) {
    switch (i.what) {
        case A_BUTTON: case A_MENU: case SIDEBAR: return new PushTool(&i);
        case SEGMENTS: return new SegmentTool(&i);
        case A_SEARCH: return new SearchTool(&i);
    }
    return nullptr;
}

Strip::Strip() {
    paint.flags = F_WINDOW_DRAG;
    others = new PushTool(nullptr);
    others->take();
    putIn(&others->control(), this);
    seat(&others->control());
}
void Strip::gone() { for (auto i = strips().begin(); i != strips().end(); ++i) if (i->second == this) { strips().erase(i); break; } }
void Strip::fill(Toolbar &from) {
    if (bar.id != from.id) for (Item *i : items()) if (i->tool) putAway(&i->tool->control());
    bar = Ref(&from);
    from.stale = false;
    std::vector<Node *> order;
    for (Item *i : from.items()) {
        if (!i->tool && (i->tool = toolFor(*i))) { putIn(&i->tool->control(), this); seat(&i->tool->control()); }
        if (!i->tool) continue;
        i->tool->take();
        order.push_back(&i->tool->control());
    }
    order.push_back(&others->control());
    // Tab and screen readers go by the order in the tree; one just put away is in it no longer.
    std::stable_sort(children.begin(), children.end(), [&](Node *a, Node *b) { return std::find(order.begin(), order.end(), a) < std::find(order.begin(), order.end(), b); });
    dir = from.dir;
    for (Node *c : children) c->dir = dir;
    lay();
    access::changed(this);
}
void Strip::lay() {
    redraw();
    const auto all = items();
    Window *w = window();
    if (!w || frame.w <= 0) return;
    const bool rtl = rightToLeft(this);
    // The buttons of the window are on the right, whichever way the app runs.
    const float buttons = beside = w->titleButtons(), from = rtl ? std::max(buttons, EDGE) : EDGE, end = frame.w - (rtl ? EDGE : std::max(buttons, EDGE));
    const auto *source = bar.get();
    Split *split = source ? splitNear(*source) : nullptr;
    const auto side = split ? sidebarEdge(*split) : std::nullopt;
    edge = side ? *side : -1;
    const float barrier = side ? (rtl ? frame.w - *side : *side) + EDGE : 0; // from the start

    // What there is no room for goes into the menu, the last first. A search field gives way before that.
    const auto width = [](Item *i, bool least) { return i->tool ? least ? i->tool->least() : i->tool->wants() : i->what == SPACE ? 12.f : 0.f; };
    const auto spans = [&](bool least) {
        float x = from;
        for (Item *i : all) {
            if (i->what == TRACKING) x = std::max(x, barrier);
            if (i->folded || i->what == FLEXIBLE || i->what == TRACKING) continue;
            x += width(i, least) + GAP;
        }
        return x - GAP;
    };
    for (Item *i : all) i->folded = false;
    Control &rest = others->control();
    bool folds = false;
    for (size_t k = all.size(); k-- > 0 && spans(true) + (folds ? others->wants() + GAP : 0) > end;) {
        if (!all[k]->tool || all[k]->what == A_SEARCH) continue;
        all[k]->folded = folds = true;
    }
    const float last = end - (folds ? others->wants() + GAP : 0);
    // All search fields give the same share of what is missing.
    float gives = 0;
    for (Item *i : all) if (i->tool && !i->folded) gives += width(i, false) - width(i, true);
    const float missing = std::max(spans(false) - last, 0.f), share = gives > 0 ? std::min(missing / gives, 1.f) : 0;
    const auto wide = [&](Item *i) { const float a = width(i, false); return a - (a - width(i, true)) * share; };

    // The sidebar's edge parts it in two, each with room of its own to share out.
    const float high = metrics(2).height, y = std::floor((frame.h - high) / 2);
    float x = from;
    for (size_t k = 0; k < all.size();) {
        size_t stop_ = k;
        float takes = 0;
        int springs = 0;
        for (; stop_ < all.size() && all[stop_]->what != TRACKING; stop_++) {
            if (all[stop_]->what == FLEXIBLE) springs++;
            else if (!all[stop_]->folded) takes += wide(all[stop_]) + GAP;
        }
        const float until = stop_ < all.size() ? std::max(barrier - GAP, x) : last + GAP, spring = springs ? std::max(until - x - takes, 0.f) / float(springs) : 0;
        for (; k < stop_; k++) {
            Item *i = all[k];
            if (i->what == FLEXIBLE) { x += spring; continue; }
            if (i->tool) i->tool->control().hidden = i->folded;
            if (i->folded) continue;
            const float take = wide(i);
            if (i->tool) nav::place(i->tool->control(), rtl ? Rect{frame.w - x - take, y, take, high} : Rect{x, y, take, high});
            x += take + GAP;
        }
        if (k < all.size()) { x = std::max(x, barrier); k++; }
    }
    rest.hidden = !folds;
    if (folds) { const float take = others->wants(), at = end - take; rest.setFrame(rtl ? Rect{frame.w - end, y, take, high} : Rect{at, y, take, high}, false); }

    // What has the keyboard and went into the menu loses it, and Tab needs a button that shows.
    if (Node *f = w->focused(); f && f->hidden && isIn(f, this)) w->focus(nullptr);
    Node *now = stop.get();
    if (now && !now->hidden && now->parent == this && !static_cast<Control *>(now)->off) return;
    stop = {};
    for (Node *c : children) if (auto *b = dynamic_cast<PushTool *>(c); b && !b->hidden && !b->off) { stop = Ref(b); break; }
}
bool Strip::move(Control &from, int by) {
    std::vector<PushTool *> all;
    int at = -1;
    for (Node *c : children) if (auto *b = dynamic_cast<PushTool *>(c); b && !b->hidden && !b->off) { if (b == &from) at = int(all.size()); all.push_back(b); }
    const int n = int(all.size()), to = by == 2 ? n - 1 : by == -2 ? 0 : at + by;
    if (to < 0 || to >= n || to == at) return true;
    stop = Ref(all[to]);
    window()->focus(all[to], by > 0 ? Focused::Next : Focused::Previous);
    return true;
}
std::vector<menu::Item> Strip::folded() const {
    std::vector<menu::Item> out;
    for (Item *i : items()) if (i->folded && i->tool) out.push_back(i->tool->entry()); else if (i->what == SPACE && !out.empty()) out.push_back(menu::line());
    menu::tidy(out);
    return out;
}

// ---- Whose turn it is

void placeToolbars() {
    std::vector<Strip *> all;
    for (auto &[w, strip] : strips()) all.push_back(strip);
    for (Strip *strip : all) {
        const Node *from = strip->bar.get();
        Split *s = from ? splitNear(*from) : nullptr;
        const auto edge = s ? sidebarEdge(*s) : std::nullopt;
        // The window's buttons go in full screen, and come back.
        const Window *w = strip->window();
        if ((edge ? *edge : -1) != strip->edge || (w && strip->frame.w > 0 && w->titleButtons() != strip->beside)) strip->lay();
    }
}
/// It is on a page, a tab or in a column that is the one that shows.
static bool counts(const Node *n) {
    if (!shows(n)) return false;
    for (; n; n = n->parent) if (auto *r = dynamic_cast<const Room *>(n); r && !r->current()) return false;
    return true;
}
/// The page of a window of its own is on its way out: the toolbar stays with it, for without one the window gets smaller.
static bool closes(const Window &w) {
    const auto &all = w.root()->children;
    return std::any_of(all.begin(), all.end(), [](const Node *n) { return n->leaving && n->from.id; });
}
bool settleToolbars() {
    std::map<Window *, Toolbar *> now;
    for (Toolbar *t : toolbars()) if (!t->leaving && counts(t)) if (Window *w = hostOf(t->window()); w && w->root()) {
        Toolbar *&one = now[w];
        if (!one || one->turn < t->turn) one = t;
    }
    for (auto &[w, old] : strips()) if (!now.count(w) && !closes(*w)) {
        Window *of = w;
        Strip *strip = old;
        strips().erase(of);
        of->setToolbar(nullptr);
        putAway(strip);
        return true;
    }
    // One change at a time, for Blood may answer it with other toolbars.
    for (auto &[w, bar] : now) {
        Strip *&strip = strips()[w];
        if (!strip) strip = new Strip;
        Strip *here = strip;
        const bool other = here->bar.id != bar->id || bar->stale, sized = w->toolbar() != here || std::abs(here->asked - Strip::high()) > 0.5f;
        Window *of = w;
        if (other) here->fill(*bar);
        if (const auto i = strips().find(of); i == strips().end() || i->second != here) return true;
        if (sized) of->setToolbar(here, here->asked = Strip::high());
        if (other || sized) return true;
    }
    placeToolbars();
    return false;
}

VEIN_LOAD {
    onNative("navtoolbar", [] { return new Toolbar; });
    onNative("navitem", [] { return new Item; });
    // The strip goes with what is in the window.
    hooks().closing = [](Window &w) { strips().erase(&w); };
}
}
