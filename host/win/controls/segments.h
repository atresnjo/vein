// Several side by side, of which one is chosen, for the controls that are this and for toolbars.
#pragma once
#include "control.h"
#include <algorithm>
#include <cmath>

namespace vein::controls {

class Segments : public Control {
public:
    void args(Reader r) override {
        on = r.u32();
        const uint32_t flags = r.u32();
        many = flags & 1; flashes = flags & 2; off = flags & 4;
        size = std::min(r.u32(), 4u); tint = r.color();
        put(strings(r));
    }
    /// How wide each has to be, for `segmented`: as its words, with room around them.
    static float room(Caption &c, uint32_t size) { return std::ceil(c.size().w) + 2 * metrics(size).pad; }
    static Size natural(Reader r, float max) {
        r.u32(); r.u32();
        const uint32_t size = std::min(r.u32(), 4u);
        r.color();
        float w = 2 * EDGE;
        for (auto &t : strings(r)) { Caption c; c.set(t, {.size = metrics(size).font}, metrics(size).icon); w += room(c, size); }
        return {std::min(w, max), metrics(size).height};
    }
    Rect at(int i) const {
        const int n = int(items.size());
        if (i < 0 || i >= n) return {};
        const float in = drawn.w - 2 * EDGE;
        if (equal || needed <= 0) return turned({EDGE + in * float(i) / float(n), EDGE, in / float(n), drawn.h - 2 * EDGE});
        // What is left over, or missing, is shared out.
        const float more = (in - needed) / float(n), scale = more < 0 ? in / needed : 1;
        float x = EDGE;
        for (int j = 0; j < i; j++) x += more < 0 ? wide[j] * scale : wide[j] + more;
        return turned({x, EDGE, more < 0 ? wide[i] * scale : wide[i] + more, drawn.h - 2 * EDGE});
    }
    bool lit(int i) const { return !flashes && (many ? i < 32 && on >> i & 1 : int64_t(i) == int64_t(on)); }
    int partAt(Point p) override {
        if (!all().contains(p)) return -1;
        for (int i = 0; i < int(items.size()); i++) { const Rect r = at(i); if (p.x >= r.x && p.x < r.x + r.w) return i; }
        return -1;
    }
    bool press(const Press &p) override {
        if (p.phase == P_HOVER) { const int i = partAt(p.at); if (i >= 0) { const Title &t = items[i].title(); tip = t.text.empty() ? t.label : ""; about = i; } }
        if (p.phase == P_DOWN && !p.button && !off) if (const int i = partAt(p.at); i >= 0) cursor = i;
        return Control::press(p);
    }
    Rect tipped() override { return at(about); }
    int chosen() override { return many || flashes ? cursor : -1; }
    Rect ringed() override { return many || flashes ? at(cursor) : all(); }
    void act(int part, uint32_t) override { tell(part); }
    bool key(const Key &k) override {
        const int n = int(items.size());
        if (!k.down || off || k.mods || !n) return Control::key(k);
        int by = 0, from = many || flashes ? cursor : on < uint32_t(n) ? int(on) : -1, to = from;
        switch (k.vk) {
            case VK_LEFT: by = rtl() ? 1 : -1; break;
            case VK_RIGHT: by = rtl() ? -1 : 1; break;
            case VK_UP: by = -1; break;
            case VK_DOWN: by = 1; break;
            case VK_HOME: to = 0; break;
            case VK_END: to = n - 1; break;
            default: return Control::key(k);
        }
        if (by) to = from < 0 ? by > 0 ? 0 : n - 1 : std::clamp(from + by, 0, n - 1);
        if (to == from) return true;
        if (many || flashes) { cursor = to; redraw(); access::focusMoved(this); return true; }
        tell(to);
        return true;
    }
    bool moves(double ms) override { return x.moves(ms) || w.moves(ms); }
    void setFrame(Rect r, bool animate) override { Control::setFrame(r, animate); place(true); }
    void draw(Draw &d) override {
        const Palette &p = palette();
        if (!bar) {
            fill(d, all(), 5, p.plain ? p.fill[REST] : p.alt[REST]);
            stroke(d, all(), 5, off && p.plain ? p.off : p.edge);
        }
        const double t = now();
        const float u = float(x.at(t)), v = float(w.at(t));
        if (!many && on < items.size() && !flashes) lamp(d, {u, EDGE, v, drawn.h - 2 * EDGE});
        for (int i = 0; i < int(items.size()); i++) {
            const Rect r = at(i);
            const State s = how(i);
            const bool l = lit(i);
            if (many && l) lamp(d, r);
            const Argb under = fade(i, l && s != OFF ? p.plain ? p.accent & 0xFFFFFF : p.subtle[REST] : p.subtle[s]);
            if (!l) fill(d, inset(r, 1), 4, under);
            Argb ink = s == OFF ? p.off : s == PRESSED ? p.second : l || flashes ? p.text : p.dark ? p.text : p.second;
            if (p.plain && s != OFF) ink = l ? p.onAccent : s == REST ? p.text : p.accent;
            const Rect in = inset(r, 0);
            if (!stacked) items[i].draw(d, {in.x + 4, in.y, std::max(in.w - 8, 0.f), in.h}, ink, MIDDLE, rtl());
            else {
                icons[i].draw(d, {in.x, in.y + 6, in.w, 22}, ink, MIDDLE, rtl());
                words[i].draw(d, {in.x + 2, in.y + (icons[i].empty() ? 0 : 28), std::max(in.w - 4, 0.f), icons[i].empty() ? in.h : 18}, ink, MIDDLE, rtl());
            }
        }
    }
    void axAbout(uint32_t part, access::About &a) override {
        a.disabled = off;
        if (!part) { a.role = bar ? access::R_TAB_LIST : many || flashes ? access::R_TOOLBAR : access::R_RADIO_GROUP; a.cols = int64_t(items.size()); return; }
        const int i = int(part) - 1;
        if (i >= int(items.size())) return;
        a.name = items[i].title().name();
        a.role = bar ? access::R_TAB : many || flashes ? access::R_BUTTON : access::R_RADIO;
        a.selected = lit(i);
        if (!bar && !flashes) a.checked = lit(i) ? 2 : 1;
        a.col = i;
        a.presses = true;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        if (!part) for (size_t i = 0; i < items.size(); i++) out.push_back({uint32_t(i + 1)});
        return out;
    }
    Rect axPlace(uint32_t part) override { return at(int(part) - 1); }
    uint32_t axFocus() override { return many || flashes ? uint32_t(cursor + 1) : on < items.size() ? on + 1 : 0; }
    bool axPress(uint32_t part) override { if (off || !part || part > items.size()) return false; tell(int(part) - 1); return true; }
protected:
    static constexpr float EDGE = 1;
    virtual void tell(int i) { emit(slot, ON_CHOOSE, float(i)); }
    void put(const std::vector<std::string> &titles) {
        const Metrics m = metrics(size);
        const bool fresh = items.size() != titles.size();
        items.resize(titles.size()); icons.resize(titles.size()); words.resize(titles.size());
        wide.clear();
        needed = 0;
        for (size_t i = 0; i < titles.size(); i++) {
            items[i].set(titles[i], type.size > 0 ? type : Type{.size = m.font}, m.icon);
            wide.push_back(room(items[i], size));
            needed += wide.back();
            if (!stacked) continue;
            Title t = items[i].title();
            words[i].set(t.text, {.size = 12, .weight = 400});
            t.text.clear();
            icons[i].set(t, {}, 20);
        }
        cursor = std::clamp(cursor, 0, std::max(int(titles.size()) - 1, 0));
        place(fresh);
        redraw();
    }
    /// The plate goes to the one that is chosen.
    void place(bool at_once) {
        if (many || flashes || on >= items.size() || drawn.w <= 0) { placed = false; return; }
        const Rect r = at(int(on));
        glide(*this, x, r.x, 167, at_once || !placed);
        glide(*this, w, r.w, 167, at_once || !placed);
        placed = true;
    }
    uint32_t on = ~0u, size = 2;
    bool many = false, flashes = false, equal = false, bar = false, stacked = false;
    VeinColor tint{};
    Type type{.size = 0};
private:
    /// What marks a chosen one: a plate with a short line in the accent under its words.
    void lamp(Draw &d, Rect r) {
        const Palette &p = palette();
        if (p.plain) { fill(d, r, 4, off ? p.off : p.accent); return; }
        if (!bar) plate(d, r, 4, look(STANDARD, off ? OFF : REST));
        const float w = std::min(bar ? 24.f : 16.f, r.w - 8);
        fill(d, {r.x + (r.w - w) / 2, r.y + r.h - 3, w, 3}, 1.5f, off ? p.accentOff : accentOr(tint));
    }
    std::vector<Caption> items, icons;
    std::vector<Label> words;
    std::vector<float> wide;
    float needed = 0;
    int cursor = 0, about = 0;
    motion::Number x, w;
    bool placed = false;
};

}
