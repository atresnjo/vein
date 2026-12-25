// Text on the screen, and what Blood asks while it lays out: how large words are, and where views stand among them.
#include "select.h"
#include "../access/access.h"
#include <algorithm>
#include <cmath>

namespace vein::text {

struct Pad : Extra { float l = 0, t = 0, r = 0, b = 0; };
struct Hears : Extra {};
struct Among : Extra { uint32_t n = 0; };

/// Copies of what Blood gave, so that the text can be set again when only its type changed.
struct Given {
    VeinText t{};
    std::string text, data;
    void take(const VeinText &v) { text.assign(v.text ? v.text : "", v.text ? v.textLen : 0); data.assign(reinterpret_cast<const char *>(v.data), v.data ? v.dataLen : 0); t = v; }
    Words words(const Style &s) const {
        VeinText v = t;
        v.text = text.data(); v.textLen = uint32_t(text.size());
        v.data = reinterpret_cast<const uint8_t *>(data.data()); v.dataLen = uint32_t(data.size());
        return read(v, s);
    }
};

class TextNode final : public Node, public access::Speaks, public Selectable {
public:
    void setText(const VeinText &t) override { given.take(t); has = true; stale(true); textsChanged(); }
    void setFrame(Rect r, bool animate) override {
        const bool same = r.w == frame.w && r.h == frame.h;
        Node::setFrame(r, animate);
        if (!same) stale(false);
    }
    /// The words or the room changed.
    void stale(bool words) {
        if (words) reread = true;
        fresh = false;
        redraw();
        if (waiting || !(get<Hears>() || !children.empty())) return;
        waiting = true;
        afterCommit([me = Ref(this)] { if (auto *n = static_cast<TextNode *>(me.get())) { n->waiting = false; n->page(); } });
    }
    const Words &known() {
        if (!reread) return words;
        words = given.words(styleOf(this));
        reread = false;
        return words;
    }
    Page &page() {
        known();
        if (fresh) return laid;
        fresh = true;
        auto *p = get<Pad>();
        laid = set(words, std::max(frame.w - (p ? p->l + p->r : 0), 0.f), std::max(frame.h - (p ? p->t + p->b : 0), 0.f));
        // Views among words that a cut took away go with them.
        for (Node *c : children) if (auto *a = c->get<Among>()) c->fade = a->n < laid.hidden.size() && laid.hidden[a->n] ? 0.f : 1.f;
        if (get<Hears>() && told != int(laid.cut)) { told = laid.cut; emit(slot, 2700, laid.cut ? 1.f : 0.f); }
        return laid;
    }
    Point corner() const { auto *p = get<Pad>(); return p ? Point{p->l, p->t} : Point{}; }
    void draw(Draw &d) override {
        if (!has) return;
        VeinColor fg = given.t.fg, looked;
        if (tint(this, looked)) fg = looked;
        if (!fg.light && !fg.dark) fg = {1, 1};
        Page &p = page();
        if (from >= to || d.paper) { light(0, 0, fg); p.draw(d, corner(), fg); return; }
        const Window *w = window();
        const Page::Chosen c{p.laid(from), p.laid(to, true), p.words.style.selection, false, !w || w->active()};
        const bool ours = c.active && clear(c.color);
        light(ours ? c.from : 0, ours ? c.to : 0, fg);
        p.draw(d, corner(), fg, &c);
    }
    /// The views among the words from `a` to `b` stand on the system's selection.
    void light(uint32_t a, uint32_t b, VeinColor fg) {
        for (Node *c : children) {
            const access::Range r = standing(c);
            const bool on = r.length && r.at >= a && r.at < b;
            if (on || c->get<Lit>()) { Lit &l = c->ensure<Lit>(); l.words = fg; l.on = on ? ON_SELECTED : VeinColor{}; }
        }
    }
    /// Letters lean out of their room, and a shadow lies beside them.
    float reach() override {
        if (!has) return 2;
        const Style &s = page().words.style;
        const float lean = std::max(4.f, given.t.size * 0.4f);
        return clear(s.shadow) ? lean : lean + std::max(std::abs(s.x), std::abs(s.y)) + 1.5f * s.blur;
    }
    /// The name of the link at a point, or "".
    std::string link(Point at) {
        if (!has) return {};
        Page &p = page();
        if (std::none_of(p.words.spans.begin(), p.words.spans.end(), [](const Span &s) { return !s.link.empty(); })) return {};
        Point c = corner();
        const Span *s = p.link({at.x - c.x, at.y - c.y}, 1);
        return s ? s->link : std::string();
    }
    bool hits(Point at) override { return Node::hits(at) || !link(at).empty() || (selectable() && Rect{0, 0, frame.w, frame.h}.contains(at)); }
    uint32_t cursor(Point at) override { return !link(at).empty() ? HAND : selectable() ? BEAM : 0; }
    bool press(const Press &p) override {
        switch (p.phase) {
            case P_DOWN:
                pressed = p.button == 0 ? link(p.at) : std::string();
                if (p.button == 1) return textMenu(*this, p.at, link(p.at));
                if (p.button || !selectable()) return !pressed.empty();
                pressText(*this, p.at, p.clicks, p.mods);
                return true;
            case P_CANCEL: pressed.clear(); return false;
            case P_UP: {
                if (p.button == 1) { openTextMenu(); return false; }
                // A drag that began on a link selects, and does not follow it.
                const std::string name = std::exchange(pressed, {});
                if (!name.empty() && link(p.at) == name && !(selectable() && draggedText())) emit(slot, 11, 0, name);
                return false;
            }
            case P_HOVER: case P_LEAVE: {
                if (!tellsLinks(*this)) return false;
                const std::string over = p.phase == P_HOVER ? link(p.at) : std::string();
                showLink(this, over);
                return !over.empty();
            }
        }
        return false;
    }

    void gone() override { leaveLink(*this); }

    // ---- Selecting

    bool selectable() override { return has && known().style.flags & T_SELECTABLE; }
    const Words &said() override { return known(); }
    uint32_t placeAt(Point p, bool *upper) override {
        Page &l = page();
        const Point o = origin();
        return std::min(l.given(l.hit({p.x - o.x, p.y - o.y}, upper)), uint32_t(words.text.size()));
    }
    Rect caretAt(uint32_t at, bool upper) override {
        Page &l = page();
        const Point o = origin();
        const Rect c = l.caret(l.laid(at), upper);
        return {c.x + o.x, c.y + o.y, c.w, c.h};
    }
    std::pair<uint32_t, uint32_t> lineAt(uint32_t at, bool upper) override {
        Page &l = page();
        if (l.lines().empty()) return {0, 0};
        const Page::Line &one = l.lines()[l.lineOf(l.laid(at), upper)];
        return {l.given(one.from), l.given(one.to)};
    }
    void chosen(uint32_t a, uint32_t b) override {
        if (a == from && b == to) return;
        from = a; to = b;
        redraw();
        access::selectionChanged(this);
    }
    static const uint32_t HAND = 1, BEAM = 2;

    // ---- For assistive technology: the words, with the links in them as parts and the views where they stand

    void axAbout(uint32_t part, access::About &a) override {
        if (part) {
            const Link l = linkOf(part);
            a.role = access::R_LINK;
            a.name = narrow(std::wstring_view(laid.words.text).substr(l.at, l.length));
            a.presses = true;
            return;
        }
        a.role = access::R_TEXT;
        // All of it, also what was cut away.
        if (!has) return;
        const text::Style style = styleOf(this);
        a.name = given.text.find(HELD) != given.text.npos ? spoken() : style.letters ? narrow(text::cased(wide(given.text), style)) : given.text;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<std::pair<uint32_t, access::Piece>> all;
        if (part || !has || !ready()) return {};
        const auto links = linksIn();
        for (uint32_t i = 0; i < links.size(); i++) all.push_back({links[i].at, {i + 1, nullptr}});
        for (Node *c : children) if (const access::Range r = standing(c); r.length) all.push_back({r.at, {0, c}});
        std::stable_sort(all.begin(), all.end(), [](auto &a, auto &b) { return a.first < b.first; });
        std::vector<access::Piece> pieces;
        for (auto &[at, p] : all) pieces.push_back(p);
        return pieces;
    }
    Rect axPlace(uint32_t part) override {
        const Link l = linkOf(part);
        Rect r{};
        for (Rect one : spots({l.at, l.length})) {
            if (r.w <= 0) { r = one; continue; }
            const float right = std::max(r.x + r.w, one.x + one.w), low = std::max(r.y + r.h, one.y + one.h);
            r.x = std::min(r.x, one.x); r.y = std::min(r.y, one.y);
            r.w = right - r.x; r.h = low - r.y;
        }
        return r;
    }
    bool axPress(uint32_t part) override {
        const Link l = linkOf(part);
        if (l.name.empty()) return false;
        emit(slot, 11, 0, l.name);
        return true;
    }
    /// Read piece by piece only while all of it shows: the places are those of what is laid out.
    access::Words *axWords() override { return has && ready() && !laid.cut ? &reading : nullptr; }
private:
    struct Link { uint32_t at = 0, length = 0; std::string name; };
    struct Reading final : access::Words {
        TextNode &n;
        explicit Reading(TextNode &node) : n(node) {}
        const std::wstring &text() const { return n.laid.words.text; }
        uint32_t length() override { return uint32_t(text().size()); }
        std::wstring slice(access::Range r) override { return text().substr(std::min<size_t>(r.at, text().size()), r.length); }
        std::vector<Rect> rects(access::Range r) override { return n.spots(r); }
        uint32_t at(Point p) override {
            const Point o = n.origin();
            BOOL after = FALSE, within = FALSE;
            DWRITE_HIT_TEST_METRICS m{};
            if (!n.laid.layout || FAILED(n.laid.layout->HitTestPoint(p.x - o.x, p.y - o.y, &after, &within, &m))) return 0;
            return std::min(m.textPosition + (after ? m.length : 0), length());
        }
        access::Range line(uint32_t at) override {
            UINT32 count = 0;
            if (n.laid.layout) n.laid.layout->GetLineMetrics(nullptr, 0, &count);
            std::vector<DWRITE_LINE_METRICS> all(count);
            if (!count || FAILED(n.laid.layout->GetLineMetrics(all.data(), count, &count))) return {0, length()};
            uint32_t from = 0;
            for (auto &l : all) { if (at < from + l.length || &l == &all.back()) return {from, l.length}; from += l.length; }
            return {0, length()};
        }
        access::Range type(uint32_t at, access::Type &t) override {
            const text::Words &w = n.laid.words;
            const Style &y = w.style;
            uint32_t from = 0, to = length();
            std::string family = y.family;
            bool mono = w.mono || y.flags & T_MONO;
            VeinColor looked;
            t.size = w.size; t.weight = w.weight; t.italic = y.flags & T_ITALIC; t.underlined = y.under; t.struck = y.through;
            t.fg = tint(&n, looked) ? looked : n.given.t.fg;
            for (const Span &s : w.spans) {
                if (at < s.at) { to = std::min(to, s.at); continue; }
                if (at >= s.at + s.length) { from = std::max(from, s.at + s.length); continue; }
                from = std::max(from, s.at); to = std::min(to, s.at + s.length);
                if (s.size > 0) t.size = s.size;
                if (s.weight) t.weight = s.weight;
                if (!clear(s.fg)) t.fg = s.fg;
                if (!clear(s.bg)) t.bg = s.bg;
                if (!s.family.empty()) family = s.family;
                if (!s.link.empty()) t.link = s.link;
                mono = mono || s.flags & T_MONO;
                t.italic = t.italic || s.flags & T_ITALIC;
                t.underlined = t.underlined || s.under;
                t.struck = t.struck || s.through;
            }
            t.size *= n.laid.shrunk;
            t.family = text::family(family, mono, t.size).first;
            return {from, to - from};
        }
        // It is read only while nothing is cut away: its places are those of the text that was given.
        bool selects() override { return n.selectable(); }
        access::Range selection() override { return {n.from, n.to - n.from}; }
        bool select(access::Range r) override { if (!n.selectable()) return false; selectText(n, r.at, r.end()); return true; }
        void show(access::Range r) override { const auto all = n.spots(r); showPart(&n, all.empty() ? n.caretAt(r.at, false) : all[0]); }
        access::Range pieceAt(const access::Piece &p) override {
            if (p.node) return n.standing(p.node);
            const Link l = n.linkOf(p.part);
            return {l.at, l.length};
        }
    };
    /// Laid out as it shows. Not when that would tell Blood something, in the middle of a question.
    bool ready() { if (!fresh && get<Hears>()) return false; page(); return true; }
    Point origin() const { const Point c = corner(); return {c.x, c.y + laid.lead()}; }
    std::vector<Rect> spots(access::Range r) const {
        auto all = laid.rects(r.at, r.length);
        const Point o = origin();
        for (Rect &one : all) { one.x += o.x; one.y += o.y; }
        return all;
    }
    /// The links, each once although its words look different.
    std::vector<Link> linksIn() const {
        std::vector<Link> all;
        for (const Span &s : laid.words.spans) if (!s.link.empty()) {
            if (!all.empty() && all.back().name == s.link && all.back().at + all.back().length == s.at) all.back().length += s.length;
            else all.push_back({s.at, s.length, s.link});
        }
        return all;
    }
    Link linkOf(uint32_t part) { const auto all = part && has && ready() ? linksIn() : std::vector<Link>(); return part && part <= all.size() ? all[part - 1] : Link{}; }
    /// Where a view stands among the words, empty when it was cut away.
    access::Range standing(Node *c) const {
        const auto *a = c->parent == this ? c->get<Among>() : nullptr;
        if (!a || a->n >= laid.words.views.size() || (a->n < laid.hidden.size() && laid.hidden[a->n])) return {};
        return {laid.words.views[a->n], 1};
    }
    /// What Blood writes where a view or a picture is.
    static constexpr const char *HELD = "\xEF\xBF\xBC";
    /// The words with the names of the views in them, and nothing for the pictures.
    std::string spoken() {
        const text::Words &w = known();
        std::string all;
        size_t from = 0;
        for (size_t i = 0; i < w.views.size(); i++) {
            all += narrow(std::wstring_view(w.text).substr(from, w.views[i] - from));
            for (Node *c : children) if (auto *a = c->get<Among>(); a && a->n == i) all += access::nameOf(c);
            from = std::min<size_t>(w.views[i] + 1, w.text.size());
        }
        all += narrow(std::wstring_view(w.text).substr(from));
        for (size_t at; (at = all.find(HELD)) != all.npos;) all.erase(at, 3);
        return all;
    }
    Reading reading{*this};
    Given given;
    Words words;
    Page laid;
    bool has = false, reread = false, fresh = false, waiting = false;
    int told = 0;
    std::string pressed;
    uint32_t from = 0, to = 0; // what is selected, in the text as it was given
};
static TextNode *textOf(Node *n) { return dynamic_cast<TextNode *>(n); }

// ---- Asked while Blood lays out

static uint64_t packed(float a, float b) {
    uint32_t x, y;
    memcpy(&x, &a, 4);
    memcpy(&y, &b, 4);
    return uint64_t(x) << 32 | y;
}
static VeinText asked(uint64_t text, uint64_t length, uint64_t runs, uint64_t runsLength, float size, uint32_t weight, uint32_t mono, uint32_t align, uint32_t lines) {
    return {size, weight, mono, {1, 1}, align, lines, reinterpret_cast<const char *>(text), uint32_t(length), reinterpret_cast<const uint8_t *>(runs), uint32_t(runsLength), 0};
}
static Style typed(uint64_t how, uint64_t length) {
    auto *p = reinterpret_cast<const uint8_t *>(how);
    return length ? readStyle(Reader{p, p + length}) : Style();
}
static const float NO_END = 1000000;
static Page measured(VeinText t, const Style &s, float width) {
    if (!t.textLen) { t.text = " "; t.textLen = 1; }
    return set(read(t, s), width, NO_END);
}
static uint64_t sized(const VeinText &t, const Style &s, float width) {
    Size u = measured(t, s, width).used();
    return packed(u.w, u.h);
}
static Page stood;
/// How far the letters of a font reach above their line.
static float ascent(float size, uint32_t weight, bool mono) {
    VeinText t{size, weight, mono, {1, 1}, 0, 1, "x", 1, nullptr, 0, 0};
    return set(read(t, Style()), NO_END, NO_END).baseline();
}

/// field.blood: its facet 10 or 616 changed, which a field or an area sets its words with. Any node may be told.
extern "C" void VeinFieldRestyled(Node *n);

VEIN_LOAD {
    onKind(K_TEXT, [](uint32_t, uint32_t) -> Node * { return new TextNode; });
    onFacet(10, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) n->ensure<Type>().bytes.assign(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at)); else n->drop<Type>();
        if (auto *t = textOf(n)) { t->stale(true); textsChanged(); }
        if (auto *t = dynamic_cast<Restyled *>(n)) t->restyled(); else VeinFieldRestyled(n);
    });
    onFacet(616, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) { auto &p = n->ensure<Pad>(); p.l = r.f32(); p.t = r.f32(); p.r = r.f32(); p.b = r.f32(); } else n->drop<Pad>();
        if (auto *t = textOf(n)) t->stale(false);
        if (auto *t = dynamic_cast<Restyled *>(n)) t->restyled(); else VeinFieldRestyled(n);
    });
    onFacet(170, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) n->ensure<Hears>(); else n->drop<Hears>();
        if (auto *t = textOf(n)) t->stale(false);
    });
    onFacet(630, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (r.has()) n->ensure<Among>().n = r.u32(); else { n->drop<Among>(); n->fade = 1; }
        // It is in its text only after the batch.
        afterCommit([me = Ref(n)] { Node *c = me.get(); if (auto *t = textOf(c ? c->parent : nullptr)) t->stale(false); });
    });
    onCall("font", [](uint32_t request, Reader r) {
        auto name = addFont(r.data());
        reply(request, name.empty() ? 1 : 0, name);
    });
}
}

using namespace vein;
using namespace vein::text;

extern "C" {
uint64_t vein_host_measure(uint64_t text, uint64_t length, float size, uint32_t weight, uint32_t mono, float maxW, uint32_t lines) {
    return sized(asked(text, length, 0, 0, size, weight, mono, 0, lines), Style(), maxW);
}
uint64_t vein_host_measure_words(uint64_t text, uint64_t length, uint64_t runs, uint64_t runsLength, uint64_t how, uint64_t howLength, float size, uint32_t weight, uint32_t mono, float maxW, uint32_t lines) {
    return sized(asked(text, length, runs, runsLength, size, weight, mono, 0, lines), typed(how, howLength), maxW);
}
float vein_host_measure_base(uint64_t text, uint64_t length, uint64_t runs, uint64_t runsLength, uint64_t how, uint64_t howLength, float size, uint32_t weight, uint32_t mono, float maxW, uint32_t lines) {
    if (!howLength) return ascent(size, weight, mono != 0);
    return measured(asked(text, length, runs, runsLength, size, weight, mono, 0, lines), typed(how, howLength), maxW).baseline();
}
/// Lays out the text `vein_host_place` is asked about.
void vein_host_stand(uint64_t text, uint64_t length, uint64_t runs, uint64_t runsLength, uint64_t how, uint64_t howLength, float size, uint32_t weight, uint32_t mono, uint32_t align, uint32_t lines, float w, float h) {
    stood = set(read(asked(text, length, runs, runsLength, size, weight, mono, align, lines), typed(how, howLength)), w, h);
}
uint64_t vein_host_place(uint32_t n) { Point p = stood.view(n); return packed(p.x, p.y); }
void vein_host_font(uint64_t family, uint64_t length) { setFamily({reinterpret_cast<const char *>(family), size_t(length)}); }
}
