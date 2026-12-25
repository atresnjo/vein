// Selecting in a diff view (base/diff_view.blood), whose lines are texts of their own: a drag from one line runs over the
// rows to another, on one side, and Blood draws what it covers and copies it, rows without views included. Facet 560 names
// a line's text by its item and side. And how wide a column of the text is (source `diff.advance`).
#include "sheet.h"
#include "../text/select.h"
#include <cfloat>
#include <cmath>

namespace vein::code {

/// What a line's text is told: the drag goes on, or let go (`b` 0); Copy; Select All. And what the source answers.
enum : uint32_t { TOLD_PICK = 6600, TOLD_COPY, TOLD_ALL, TOLD_ADVANCE };

struct Line : Extra { uint32_t item = 0, side = 0; }; // side 2: the one column of a unified view

static text::Selectable *textOf(Node *n) { auto *t = dynamic_cast<text::Selectable *>(n); return t && t->selectable() ? t : nullptr; }
static Node *lineAt(Node *n) {
    for (int i = 0; n && i < 3; n = n->parent, i++) if (n->get<Line>()) return textOf(n) ? n : nullptr;
    return nullptr;
}
/// The lines of a side in a list, wherever their rows are.
static void collect(Node *v, uint32_t side, std::vector<Node *> &out) {
    for (Node *c : v->children) {
        if (c->hidden || c->leaving) continue;
        if (auto *l = c->get<Line>(); l && l->side == side && textOf(c)) out.push_back(c); else collect(c, side, out);
    }
}
static std::vector<Node *> lines(Node *list, uint32_t side) {
    std::vector<Node *> all;
    if (list) collect(list->inside(), side, all);
    return all;
}

/// The selection there is, one in the app as elsewhere: what it began in, the list and the side. When that row scrolls away,
/// another line there speaks for it.
class Pick final : public text::Acts {
public:
    Node *held() const {
        Node *l = list.get();
        if (!l || !l->window()) return nullptr;
        if (Node *n = line.get(); n && isIn(n, l)) if (auto *x = n->get<Line>(); x && x->side == side && textOf(n)) return n;
        const auto all = lines(l, side);
        return all.empty() ? nullptr : all.front();
    }
    void hold(Node *n) { line = Ref(n); list = Ref(scrollAround(n)); side = n->get<Line>()->side; }
    void clear() {
        Node *n = held();
        line = list = {};
        if (n) emit(n->slot, TOLD_PICK, 0);
    }
    /// For a line's text, or for the window when the focus is in the list or nowhere.
    Acts *acts(Window &w, Node *text) {
        about = {};
        Node *l = list.get(), *n = lineAt(text);
        if (n) { about = Ref(n); return this; }
        if (text || !l || l->window() != &w || !held()) return nullptr;
        Node *f = w.focused();
        return !f || isIn(f, l) ? this : nullptr;
    }
    bool can(text::Act a) override {
        Node *on = about.get();
        if (a == text::Act::SelectAll) return on || held();
        return a == text::Act::Copy && held() && (!on || isIn(on, list.get()));
    }
    void act(text::Act a) override {
        Node *on = about.get();
        if (a == text::Act::Copy) { if (Node *n = held()) emit(n->slot, TOLD_COPY); return; }
        if (a != text::Act::SelectAll) return;
        if (on && on->get<Line>()) { text::clearSelection(); hold(on); }
        if (Node *n = held()) emit(n->slot, TOLD_ALL);
    }

    // ---- The drag

    void pressed(Window &w, Point p, Node *under) {
        stop();
        const bool again = p.x > last.x - 4 && p.x < last.x + 4 && std::abs(p.y - last.y) < 4 && now() - lastAt < GetDoubleClickTime();
        last = p; lastAt = now();
        if (Node *l = list.get(); l && l->window() == &w && !(under && under->covers(under->local(p)))) clear();
        Node *n = lineAt(under);
        // Two clicks select a word of the line, and Shift goes on from there, as in every text.
        if (!n || again || mods() & M_SHIFT) return;
        start = Ref(n);
        in = w.hwnd();
        begun = at = p;
        down = true;
    }
    void moved(Window &w, Point p) {
        if (!down || in != w.hwnd()) return;
        at = p;
        if (!going) {
            // A finger may be about to scroll: then the text never takes its press.
            if (std::hypot(p.x - begun.x, p.y - begun.y) < 3 || !text::pressesText()) return;
            Node *n = start.get();
            auto *l = n ? n->get<Line>() : nullptr;
            if (!l || !textOf(n) || !scrollAround(n)) { stop(); return; }
            going = true;
            from = l->item;
            fromAt = placeIn(n, begun);
            told.reset();
            text::clearSelection(); // the line's own, which began with the same press
            hold(n);
            pulls = every(50, [this] { pull(); });
        }
        reach();
    }
    void stop() {
        vein::cancel(pulls);
        pulls = 0;
        down = going = false;
    }

private:
    static uint32_t placeIn(Node *n, Point inWindow) {
        auto *t = textOf(n);
        const Point p = n->local(inWindow);
        const uint32_t size = uint32_t(t->said().text.size());
        if (p.y < 0) return 0;
        if (p.y > n->frame.h) return size;
        bool upper = false;
        return std::min(t->placeAt(p, &upper), size);
    }
    /// The selection goes to where the pointer is: the nearest line at that height, above it to its start, below to its end.
    void reach() {
        Node *best = nullptr;
        float nearest = FLT_MAX;
        const auto all = lines(list.get(), side);
        for (Node *n : all) {
            const float y = n->local(at).y, away = y < 0 ? -y : y > n->frame.h ? y - n->frame.h : 0;
            if (away < nearest) { nearest = away; best = n; }
        }
        if (!best) return;
        const std::pair<uint32_t, uint32_t> to{best->get<Line>()->item, placeIn(best, at)};
        if (told == to) return;
        told = to;
        Bytes b;
        b.u32(from); b.u32(fromAt); b.u32(to.first); b.u32(to.second);
        if (Node *n = held()) emit(n->slot, TOLD_PICK, 1, b);
    }
    /// The pointer rests outside of the list: it goes on there.
    void pull() {
        Node *l = list.get();
        if (!going || !l || !Window::of(in)) { stop(); return; }
        const Rect box = seenOf(*l);
        const auto [x, y] = scrollWays(l);
        const auto past = [](float at, float from, float size) { const float by = at < from ? at - from : at > from + size ? at - from - size : 0; return by ? std::clamp(by * 0.3f, -60.f, 60.f) + (by < 0 ? -1 : 1) : 0; };
        const Point by{x ? past(at.x, box.x, box.w) : 0, y ? past(at.y, box.y, box.h) : 0};
        if ((by.x || by.y) && scrollBy(l, by)) reach();
    }

    Ref line, list, about; // `about`: the text that Copy and Select All were asked for last
    uint32_t side = 0;
    Ref start;
    HWND in = nullptr; // the window it began in
    Point begun, at, last;
    double lastAt = -1e9;
    bool down = false, going = false;
    uint32_t from = 0, fromAt = 0;
    std::optional<std::pair<uint32_t, uint32_t>> told;
    Timer pulls = 0;
};
static Pick &pick() { static Pick &one = *new Pick; return one; }

VEIN_LOAD {
    onFacet(560, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) { n->drop<Line>(); return; }
        Line &l = n->ensure<Line>();
        l.item = r.u32();
        l.side = r.u32();
    });
    hooks().pointer = [](Window &w, uint32_t phase, Point p, Node *under) {
        if (phase == P_DOWN) pick().pressed(w, p, under);
        else if (phase == P_MOVE) pick().moved(w, p);
        else pick().stop();
    };
    text::selectOtherwise([](Window &w, Node *n) { return pick().acts(w, n); });
    onSource("diff.advance", [](uint32_t slot, Reader r) -> Stop {
        const float size = r.f32();
        const Face f = faceOf(r.str(), size);
        auto stopped = std::make_shared<bool>(false);
        post([=, w = f.advances['0' - ' ']] { if (!*stopped) emit(slot, TOLD_ADVANCE, w); });
        return [stopped] { *stopped = true; };
    });
}
}
