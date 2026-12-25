// Lists and what is in them: `form`, `section`, `row`, `path`, `wheel` and `held`.
#include "button.h"
#include "../overlay/words.h"
#include <algorithm>
#include <cmath>

namespace vein::controls {

// ---- Groups

/// `form`: the window's color behind its groups.
struct Form final : Node {
    void args(Reader) override {}
    void draw(Draw &d) override { if (clear(paint.bg)) fill(d, {0, 0, drawn.w, drawn.h}, 0, palette().page); }
};
/// The lines between the rows of a group and around it, over what the rows draw.
struct Lines final : Decor {
    float side = 0;
    void over(Draw &d, Node &n) override {
        const Palette &p = palette();
        std::vector<float> ends;
        for (Node *c : n.children) if (!c->hidden && !c->leaving && c->drawn.h > 0) ends.push_back(c->drawn.y + c->drawn.h);
        std::sort(ends.begin(), ends.end());
        const float thin = 1 / d.scale;
        for (size_t i = 0; i + 1 < ends.size(); i++) {
            const float y = std::round(ends[i] * d.scale) / d.scale;
            controls::fill(d, {side, y - thin, n.drawn.w - 2 * side, thin}, 0, p.rule);
        }
        stroke(d, {0, 0, n.drawn.w, n.drawn.h}, n.corners[0], p.cardEdge);
    }
};
/// `section`: rows on a card.
struct Section final : Node, access::Speaks {
    Section() { decorate(&ensure<Lines>()); }
    void args(Reader r) override { ensure<Lines>().side = r.f32(); redraw(); }
    void setPaint(const VeinPaint &p) override {
        VeinPaint own = p;
        if (own.radius <= 0) own.radius = 4;
        Node::setPaint(own);
    }
    void draw(Draw &d) override { if (clear(paint.bg)) fill(d, {0, 0, drawn.w, drawn.h}, corners[0], palette().card); }
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_GROUP; }
};

/// `row`: a symbol, a label, its value, and a chevron or a check mark.
struct Row final : Control {
    enum { CHEVRON = 1, CHECKED = 2, DISABLED = 4 };
    static constexpr float PAD = 10, MARK = 12;
    uint32_t flags = 0;
    Caption caption;
    Label value;
    Row() { caption.gap = 10; }
    void args(Reader r) override {
        flags = r.u32();
        off = flags & DISABLED;
        caption.set(r.str(), {}, 16);
        value.set(r.str());
        redraw();
    }
    Rect ringed() override { return inset(all(), 3); } // inside, for a section cuts off what is around it
    void act(int, uint32_t) override { emit(slot, ON_PRESS, 1); }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const State s = how();
        const Look l = look(SUBTLE, s);
        fill(d, all(), 0, fade(0, l.fill));
        float end = drawn.w - PAD;
        if (flags & (CHEVRON | CHECKED)) {
            const bool chevron = flags & CHEVRON;
            const Argb c = off ? p.off : p.plain ? l.ink : chevron ? p.second : p.accent;
            const Rect b = turned({end - (chevron ? MARK : 16), 0, chevron ? MARK : 16, drawn.h});
            if (chevron) glyph(d, forth(rtl()), b, MARK, c); else check(d, {b.x, (drawn.h - 20) / 2, 16, 20}, c);
            end -= 20;
        }
        const float w = caption.size(end - PAD).w;
        caption.draw(d, turned({PAD, 0, end - PAD, drawn.h}), l.ink, START, rtl());
        if (const float x = PAD + w + 12; x < end) value.draw(d, turned({x, 0, end - x, drawn.h}), off ? p.off : p.plain ? l.ink : p.second, END, rtl());
    }
    void axAbout(uint32_t, access::About &a) override {
        a.role = access::R_BUTTON;
        a.name = caption.title().name();
        a.value = value.text();
        a.selected = flags & CHECKED;
        if (flags & CHECKED) a.checked = 2;
        a.disabled = off;
        a.presses = true;
    }
};

// ---- A path

/// `path`: the folders of a path side by side, each to be pressed. The first ones go into a menu when there is no room.
struct Path final : Control {
    struct Step { std::string name, path; Label label; float x = 0, w = 0; };
    static constexpr float BETWEEN = 20, PAD = 6;
    std::vector<Step> steps;
    uint32_t size = 2;
    float laid = -1, scale = 0;
    int from = 0, cursor = 0; // the first one shown, -1 of `from` is the menu of the others

    static std::vector<Step> stepsOf(std::string_view path) {
        std::vector<Step> out;
        auto cut = [](char c) { return c == '/' || c == '\\'; };
        size_t at = 0;
        // What a path begins with: a computer and its folder, a drive, or nothing but the root.
        if (path.size() > 2 && cut(path[0]) && cut(path[1])) {
            at = 2;
            for (int i = 0; i < 2 && at < path.size(); i++) { while (at < path.size() && !cut(path[at])) at++; if (i == 0 && at < path.size()) at++; }
            out.push_back({std::string(path.substr(2, at - 2)), std::string(path.substr(0, at)), {}});
        } else if (path.size() > 1 && path[1] == ':') {
            at = std::min<size_t>(3, path.size());
            out.push_back({std::string(path.substr(0, 2)), std::string(path.substr(0, 2)) + "\\", {}});
        } else if (!path.empty() && cut(path[0])) {
            at = 1;
            out.push_back({std::string(path.substr(0, 1)), std::string(path.substr(0, 1)), {}});
        }
        while (at < path.size()) {
            while (at < path.size() && cut(path[at])) at++;
            size_t end = at;
            while (end < path.size() && !cut(path[end])) end++;
            if (end > at) out.push_back({std::string(path.substr(at, end - at)), std::string(path.substr(0, end)), {}});
            at = end;
        }
        return out;
    }
    void args(Reader r) override {
        size = std::min(r.u32(), 4u); off = r.flag(); r.color();
        steps = stepsOf(r.str());
        for (Step &s : steps) s.label.set(s.name, {.size = metrics(size).font});
        cursor = int(steps.size()) - 1;
        laid = -1;
        redraw();
    }
    void lay() {
        if (laid == drawn.w && scale == textScale()) return;
        laid = drawn.w; scale = textScale();
        const int n = int(steps.size());
        for (Step &s : steps) s.w = std::ceil(s.label.size().w) + 2 * PAD;
        auto wide = [&](int first) {
            float w = first ? 2 * PAD + 16 + BETWEEN : 0;
            for (int i = first; i < n; i++) w += steps[i].w + (i > first ? BETWEEN : 0);
            return w;
        };
        from = 0;
        while (from < n - 1 && wide(from) > drawn.w) from++;
        float x = from ? 2 * PAD + 16 + BETWEEN : 0;
        for (int i = from; i < n; i++) { steps[i].x = x; steps[i].w = std::min(steps[i].w, std::max(drawn.w - x, 0.f)); x += steps[i].w + BETWEEN; }
        cursor = std::clamp(cursor, from ? from - 1 : 0, std::max(n - 1, 0));
    }
    Rect at(int i) {
        lay();
        if (i == from - 1) return turned({0, 0, 2 * PAD + 16, drawn.h});
        return i < from || i >= int(steps.size()) ? Rect{} : turned({steps[i].x, 0, steps[i].w, drawn.h});
    }
    int partAt(Point p) override {
        lay();
        for (int i = std::max(from - 1, 0); i < int(steps.size()); i++) if (at(i).contains(p)) return i;
        return -1;
    }
    int chosen() override { return steps.empty() ? -1 : cursor; }
    Rect ringed() override { return at(cursor); }
    void act(int part, uint32_t) override {
        if (part < 0 || part >= int(steps.size())) return;
        if (part >= from) { const std::string to = steps[part].path; emit(slot, ON_TEXT, 0, to); return; }
        std::vector<menu::Item> items;
        for (int i = from - 1; i >= 0; i--) {
            menu::Item it;
            it.title = steps[i].name;
            it.run = [me = Ref(this), to = steps[i].path] { if (Node *n = me.get()) emit(n->slot, ON_TEXT, 0, to); };
            items.push_back(std::move(it));
        }
        openMenu(*this, std::move(items), menu::BELOW, 0, at(part));
    }
    bool key(const Key &k) override {
        if (k.down && !k.mods && !off && !steps.empty()) {
            lay();
            const int first = from ? from - 1 : 0, last = int(steps.size()) - 1;
            int to = cursor;
            switch (k.vk) {
                case VK_LEFT: to += rtl() ? 1 : -1; break;
                case VK_RIGHT: to += rtl() ? -1 : 1; break;
                case VK_HOME: to = first; break;
                case VK_END: to = last; break;
                default: return Control::key(k);
            }
            to = std::clamp(to, first, last);
            if (to != cursor) { cursor = to; redraw(); access::focusMoved(this); }
            return true;
        }
        return Control::key(k);
    }
    void draw(Draw &d) override {
        lay();
        const Palette &p = palette();
        const int n = int(steps.size());
        for (int i = std::max(from - 1, 0); i < n; i++) {
            const Rect b = at(i);
            const State s = open && i >= from ? REST : how(i);
            const Look l = look(SUBTLE, s);
            fill(d, b, 4, fade(i, l.fill));
            const Argb c = s == OFF ? p.off : p.plain ? l.ink : i == n - 1 ? p.text : s == REST ? p.second : l.ink;
            if (i < from) glyph(d, glyphs::MORE, b, 16, c); else steps[i].label.draw(d, {b.x + PAD, b.y, b.w - 2 * PAD, b.h}, c, START, rtl());
            if (i < n - 1) glyph(d, forth(rtl()), {rtl() ? b.x - BETWEEN : b.x + b.w, 0, BETWEEN, drawn.h}, 10, off ? p.off : p.second);
        }
    }
    void axAbout(uint32_t part, access::About &a) override {
        lay();
        a.disabled = off;
        if (!part) { a.role = access::R_LIST; a.cols = int64_t(steps.size()); return; }
        const int i = int(part) - 1;
        if (i >= int(steps.size())) return;
        a.role = access::R_LINK;
        a.name = i < from ? words::own(words::More) : steps[i].name;
        a.popup = i < from;
        a.presses = true;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        lay();
        if (!part) for (int i = std::max(from - 1, 0); i < int(steps.size()); i++) out.push_back({uint32_t(i + 1)});
        return out;
    }
    Rect axPlace(uint32_t part) override { return at(int(part) - 1); }
    uint32_t axFocus() override { return uint32_t(cursor + 1); }
    bool axPress(uint32_t part) override { if (off || !part) return false; viaKey = true; const Ref still(this); act(int(part) - 1, 0); if (still) viaKey = false; return true; }
};

// ---- Menus

/// `wheel`: one of a list. A computer has no wheels, so it is a button with the list behind it.
struct Wheel final : Chooser {
    static std::vector<Choice> entriesOf(Reader &r) {
        std::vector<Choice> out;
        for (auto &t : strings(r)) out.push_back({uint32_t(out.size()), t, false});
        return out;
    }
    void args(Reader r) override {
        const uint32_t to = r.u32();
        off = r.flag(); r.color();
        Chooser::all = entriesOf(r);
        Chooser::at = to < Chooser::all.size() ? int(to) : -1;
        show();
    }
    void choose(int which) override { emit(slot, ON_CHOOSE, float(which)); }
    void drop() override {
        std::vector<menu::Item> items;
        for (const Choice &e : Chooser::all) {
            const Title t = titleOf(e.title);
            menu::Item i;
            i.title = t.name(); i.symbol = t.symbol;
            i.mark = int(e.id) == Chooser::at ? menu::CHECK : menu::UNMARKED;
            i.run = [me = Ref(this), id = e.id] { if (Node *n = me.get()) emit(n->slot, ON_CHOOSE, float(id)); };
            items.push_back(std::move(i));
        }
        openMenu(*this, std::move(items), Chooser::at >= 0 ? menu::ON : menu::BELOW, std::max(Chooser::at, 0));
    }
};

/// `held`: the app's own content, with a menu for the right button, for one that is held down, and for the menu key.
struct Held final : Node {
    std::string title, bytes;
    void args(Reader r) override { title = std::string(r.str()); bytes = std::string(r.data()); }
    void show(menu::Where at) {
        const auto *b = (const uint8_t *)bytes.data();
        auto items = entries({b, b + bytes.size()}, [me = Ref(this)](uint32_t id) { if (Node *n = me.get()) emit(n->slot, ON_CHOOSE, float(id)); });
        if (items.empty()) return;
        if (!title.empty()) { menu::Item h; h.kind = menu::HEADER; h.title = title; items.insert(items.begin(), std::move(h)); }
        if (!(at.over = window())) return;
        at.rtl = rightToLeft(this);
        menu::open(std::move(items), std::move(at));
    }
    void atPointer() { menu::Where at; at.anchor = menu::anchorAtPointer(); show(std::move(at)); }
    /// The innermost one around `n`, unless a box in it has a menu of the app's.
    static Held *around(Node *n) {
        for (; n; n = n->outward()) {
            if (auto *h = dynamic_cast<Held *>(n)) return h;
            if (n->paint.flags & F_MENU) return nullptr;
        }
        return nullptr;
    }
    bool press(const Press &p) override {
        if (p.button != 1) return false;
        if (p.phase == P_DOWN) {
            Window *w = window();
            const D2D1_MATRIX_3X2_F m = toWindow();
            return w && around(under(*w, {p.at.x * m._11 + p.at.y * m._21 + m._31, p.at.x * m._12 + p.at.y * m._22 + m._32})) == this;
        }
        if (p.phase == P_UP && hits(p.at)) atPointer();
        return true;
    }
};
static struct { Ref of; Point from; Timer timer = 0; } holding;

VEIN_LOAD {
    onNative("form", [] { return new Form; });
    onNative("section", [] { return new Section; });
    onNative("row", [] { return new Row; }, [](Reader, float w) { return Size{w, std::round(36 + 19 * (textScale() - 1))}; });
    onNative("path", [] { return new Path; }, [](Reader r, float w) { return Size{w, metrics(r.u32()).height}; });
    onNative("wheel", [] { return new Wheel; }, [](Reader r, float w) { r.u32(); r.u32(); r.color(); return chooserSize(Wheel::entriesOf(r), 2, w); });
    onNative("held", [] { return new Held; });
    hooks().pointer = [](Window &, uint32_t phase, Point p, Node *under) {
        if (phase == P_DOWN) {
            cancel(std::exchange(holding.timer, 0));
            Held *h = Held::around(under);
            if (!h) return;
            holding.of = Ref(h);
            holding.from = p;
            holding.timer = after(500, [] {
                holding.timer = 0;
                if (!holding.of || menu::isOpen()) return;
                cancelPress();
                if (Node *n = holding.of.get()) static_cast<Held *>(n)->atPointer();
            });
        } else if (phase != P_MOVE || std::hypot(p.x - holding.from.x, p.y - holding.from.y) > 4) cancel(std::exchange(holding.timer, 0));
    };
    hooks().key = [](Window &w, const Key &k) {
        if (!k.down || k.repeat || menu::isOpen() || !(k.vk == VK_APPS ? !k.mods : k.vk == VK_F10 && k.mods == M_SHIFT)) return false;
        Node *n = w.focused();
        Held *h = Held::around(n);
        if (!h) return false;
        menu::Where at;
        at.anchor = menu::anchorOf(*n);
        at.byKey = true;
        h->show(std::move(at));
        return true;
    };
}
}
