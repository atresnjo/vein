// What is on or off: `checkbox`, `radio`, `switch`, `disclosure` and K_SWITCH.
#include "control.h"
#include <algorithm>
#include <cmath>

namespace vein::controls {

/// What native/check.blood wrote.
struct Told_ { uint32_t state, size; bool off; VeinColor tint; std::string label; };
static Told_ readCheck(Reader &r) { Told_ t; t.state = r.u32(); t.size = std::min(r.u32(), 4u); t.off = r.flag(); t.tint = r.color(); t.label = std::string(r.str()); return t; }
static const float BOX[] = {14, 16, 20, 22, 24}, GAP = 8;
static Size natural(const Told_ &t, float room) {
    const Metrics m = metrics(t.size);
    const float b = BOX[t.size];
    if (t.label.empty()) return {b, std::max(b, m.height)};
    Label l(t.label, {.size = m.font, .lines = 0});
    const Size z = l.size(std::max(room - b - GAP, 0.f));
    return {std::min(std::ceil(b + GAP + z.w), std::max(room, b)), std::max(m.height, std::ceil(z.h + 10))};
}

class Ticked : public Control {
public:
    void args(Reader r) override {
        const Told_ t = readCheck(r);
        const bool first = !known, on = t.state != 0;
        known = true;
        if (t.state) mark = t.state;
        state_ = t.state; size = t.size; off = t.off; tint = t.tint;
        label.set(t.label, {.size = metrics(size).font, .lines = 0});
        glide(*this, share, on ? 1 : 0, on ? 167 : 83, first);
        redraw();
    }
    int partAt(Point p) override { return ringed().contains(p) || all().contains(p) ? 0 : -1; }
    Rect ringed() override { return all(); }
    bool takesReturn() override { return false; }
    bool moves(double ms) override { return share.moves(ms); }
    void act(int, uint32_t) override { emit(slot, ON_PRESS, state_ != 1); }
    void axAbout(uint32_t, access::About &a) override {
        a.name = label.text();
        a.checked = state_ == 1 ? 2 : state_ == 2 ? 3 : 1;
        a.disabled = off;
        a.presses = true;
    }
protected:
    Rect box() const { const float b = BOX[size]; return turned({0, (drawn.h - b) / 2, b, b}); }
    void words(Draw &d) {
        const float x = BOX[size] + GAP;
        label.draw(d, turned({x, 0, drawn.w - x, drawn.h}), off ? palette().off : palette().text, START, rtl());
    }
    /// The body while it is on.
    Argb filled(State s) const { return s == OFF ? palette().accentOff : look(ACCENT, s, argb(tint)).fill; }
    Argb inked(State s) const { return look(ACCENT, s, palette().plain ? 0 : argb(tint)).ink; }
    uint32_t state_ = 0, size = 2, mark = 1;
    VeinColor tint{};
    Label label;
    motion::Number share;
private:
    bool known = false;
};

struct Checkbox final : Ticked {
    void draw(Draw &d) override {
        const Palette &p = palette();
        const State s = how();
        const Rect b = box();
        const float on = float(share.at(now()));
        if (state_) {
            fill(d, b, 4, fade(0, filled(s)));
            if (p.plain) stroke(d, b, 4, s == OFF ? p.lineOff : p.accent);
        } else {
            fill(d, b, 4, fade(0, p.alt[s]));
            stroke(d, b, 4, s == OFF || s == PRESSED ? p.plain ? p.line : p.lineOff : p.line);
        }
        if (on > 0 && state_) { if (mark == 2) mixedMark(d, b, inked(s)); else check(d, b, inked(s), on); }
        words(d);
    }
    void axAbout(uint32_t part, access::About &a) override { Ticked::axAbout(part, a); a.role = access::R_CHECKBOX; }
};

struct Radio final : Ticked {
    void draw(Draw &d) override {
        const Palette &p = palette();
        const State s = how();
        const Rect b = box();
        const Point m{b.x + b.w / 2, b.y + b.h / 2};
        if (state_) {
            fill(d, b, b.w / 2, fade(0, filled(s)));
            const float z = b.w / 20 * (s == HOVER ? 14 : s == PRESSED ? 10 : 12) / 2;
            glide(*this, dot, z, 167, !shown_);
            circle(d, m, float(dot.at(now()) * std::max(share.at(now()), 0.3)), inked(s));
        } else {
            fill(d, b, b.w / 2, fade(0, p.alt[s]));
            stroke(d, b, b.w / 2, s == OFF ? p.lineOff : p.line);
            // The dot shows itself under the finger already.
            if (s == PRESSED) circle(d, m, b.w / 4, p.plain ? p.text : p.dark ? 0xFF000000 : 0xFFFFFFFF);
        }
        shown_ = true;
        words(d);
    }
    bool moves(double ms) override { return share.moves(ms) || dot.moves(ms); }
    void act(int, uint32_t) override { emit(slot, ON_PRESS, 1); }
    bool key(const Key &k) override {
        const bool back = k.vk == VK_UP || k.vk == VK_LEFT, on = k.vk == VK_DOWN || k.vk == VK_RIGHT;
        if (!k.down || k.mods || off || !(back || on)) return Control::key(k);
        // Left and right by the way it runs.
        const bool forward = (k.vk == VK_LEFT || k.vk == VK_RIGHT) && rtl() ? back : on;
        const auto all = group();
        const int n = int(all.size()), at = int(std::find(all.begin(), all.end(), this) - all.begin());
        for (int i = 1; i < n; i++) {
            Radio *r = all[(at + (forward ? i : n - i)) % n];
            if (r->off) continue;
            const Ref to(r);
            if (Window *w = window()) w->focus(r, forward ? Focused::Next : Focused::Previous);
            if (to) emit(r->slot, ON_PRESS, 1);
            break;
        }
        return true;
    }
    void axAbout(uint32_t part, access::About &a) override {
        Ticked::axAbout(part, a);
        a.role = access::R_RADIO;
        const auto all = group();
        a.row = std::find(all.begin(), all.end(), this) - all.begin();
        a.rows = int64_t(all.size());
    }
private:
    motion::Number dot;
    bool shown_ = false;
    /// The choices it is one of: those in the innermost box around it that holds another.
    std::vector<Radio *> group() {
        std::vector<Radio *> all;
        for (Node *n = parent; n && all.size() < 2; n = n->parent) { all.clear(); find(n, all); if (n->floats || n->host) break; }
        if (all.empty()) all.push_back(this);
        return all;
    }
    static void find(Node *n, std::vector<Radio *> &all) {
        for (Node *c : n->children) { if (c->hidden || c->leaving) continue; if (auto *r = dynamic_cast<Radio *>(c)) all.push_back(r); else find(c, all); }
    }
};

/// The switch: K_SWITCH and `switch`. It can be pressed or dragged.
struct Switch : Control {
    static Size bodyOf(uint32_t size) { static const float H[] = {14, 16, 20, 24, 28}; return {2 * H[size], H[size]}; }
    void args(Reader r) override {
        const Told_ t = readCheck(r);
        label = t.label; size = t.size; tint = t.tint; off = t.off;
        show(t.state == 1);
    }
    void show(bool to) { glide(*this, way, to ? 1 : 0, 167, !known); on = to; known = true; redraw(); }
    Rect body() const { const Size z = bodyOf(size); return {(drawn.w - z.w) / 2, (drawn.h - z.h) / 2, z.w, z.h}; }
    int partAt(Point p) override { return all().contains(p) || inset(body(), -6).contains(p) ? 0 : -1; }
    Rect ringed() override { return body(); }
    float round() override { return body().h / 2; }
    bool takesReturn() override { return false; }
    bool moves(double ms) override { return way.moves(ms) || wide.moves(ms) || high.moves(ms); }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const State s = how();
        const Rect b = body();
        const float u = b.h / 20, r = b.h / 2;
        if (on) {
            fill(d, b, r, fade(0, s == OFF ? p.accentOff : look(ACCENT, s, p.plain ? 0 : argb(tint)).fill));
            if (p.plain) stroke(d, b, r, s == OFF ? p.lineOff : p.accent);
        } else {
            fill(d, b, r, fade(0, p.alt[s]));
            stroke(d, b, r, s == OFF ? p.lineOff : p.line);
        }
        glide(*this, wide, s == PRESSED ? 17 : s == HOVER ? 14 : 12, 167, !seen);
        glide(*this, high, s == PRESSED || s == HOVER ? 14 : 12, 167, !seen);
        seen = true;
        const double t = now();
        const float w = float(wide.at(t)) * u, h = float(high.at(t)) * u, edge = (b.h - 12 * u) / 2 - (w - 12 * u) / 4;
        float at = held >= 0 && dragged ? drag : float(way.at(t));
        if (rtl()) at = 1 - at;
        const float x = b.x + edge + (b.w - 2 * edge - w) * at;
        const Argb knob = on ? look(ACCENT, s, p.plain ? 0 : argb(tint)).ink : s == OFF ? p.off : p.second;
        fill(d, {x, b.y + (b.h - h) / 2, w, h}, h / 2, fade(1, knob));
    }
    bool down(const Press &p) override { if (over < 0) return false; held = 0; from = p.at.x; dragged = false; return true; }
    uint32_t drags(Point) override { return off ? 0 : 1; }
    void moved(const Press &p) override {
        const float by = (p.at.x - from) * (rtl() ? -1 : 1);
        if (!dragged && std::abs(by) < 4) return;
        dragged = true;
        over = 0;
        drag = std::clamp((on ? 1.f : 0.f) + by / (body().w - body().h), 0.f, 1.f);
        redraw();
    }
    void up(const Press &, bool cancelled) override {
        held = -1;
        redraw();
        const bool was = std::exchange(dragged, false);
        if (was) { way.set(drag); glide(*this, way, on ? 1 : 0); }
        if (cancelled || off || (was ? (drag > 0.5f) == on : over < 0)) return;
        ask(!on);
    }
    void act(int, uint32_t) override { ask(!on); }
    virtual void ask(bool to) { emit(slot, ON_PRESS, to); }
    void axAbout(uint32_t, access::About &a) override {
        a.role = access::R_SWITCH; a.name = label; a.checked = on ? 2 : 1; a.disabled = off; a.presses = true;
    }
protected:
    bool on = false, known = false, seen = false, dragged = false;
    uint32_t size = 2;
    float from = 0, drag = 0;
    VeinColor tint{};
    std::string label;
    motion::Number way, wide{12}, high{12};
};
struct OldSwitch final : Switch {
    void setValue(uint32_t value, bool disabled) override { off = disabled; show(value != 0); }
    void ask(bool to) override { event(EV_TOGGLE, slot, to); }
};

/// `disclosure`: the head of what opens under it, as an Expander has it.
struct Disclosure final : Control {
    static Size natural(Reader r, float room) { const Told_ t = readCheck(r); return {room, metrics(t.size).height + 4}; }
    void args(Reader r) override {
        const Told_ t = readCheck(r);
        glide(*this, turn, t.state == 1 ? 1 : 0, 167, !known);
        known = true;
        on = t.state == 1; off = t.off; tint = t.tint;
        caption.set(t.label, {.size = metrics(t.size).font}, metrics(t.size).icon);
        redraw();
    }
    bool moves(double ms) override { return turn.moves(ms); }
    void draw(Draw &d) override {
        const Look l = look(SUBTLE, how());
        const Argb own = off || palette().plain ? 0 : argb(tint);
        fill(d, all(), 4, fade(0, l.fill));
        if (palette().plain) stroke(d, all(), 4, l.edge);
        caption.draw(d, turned({PAD, 0, drawn.w - 3 * PAD - 12, drawn.h}), l.ink, START, rtl());
        glyph(d, glyphs::DOWN, turned({drawn.w - PAD - 12, 0, 12, drawn.h}), 12, own ? own : l.ink, float(turn.at(now()) * 180));
    }
    void act(int, uint32_t) override { emit(slot, ON_PRESS, !on); }
    bool key(const Key &k) override {
        // Left closes and right opens it, as in a tree.
        if (k.down && !k.mods && !off && (k.vk == VK_LEFT || k.vk == VK_RIGHT)) {
            if (((k.vk == VK_RIGHT) != rtl()) != on) act(0, 0);
            return true;
        }
        return Control::key(k);
    }
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_BUTTON; a.name = caption.title().name(); a.expanded = on ? 2 : 1; a.disabled = off; a.presses = true; }
    bool axExpand(uint32_t, bool to) override { if (to != on) return axPress(0); return true; }
private:
    static constexpr float PAD = 10;
    bool on = false, known = false;
    VeinColor tint{};
    Caption caption;
    motion::Number turn;
};

VEIN_LOAD {
    const auto size = [](Reader r, float w) { return natural(readCheck(r), w); };
    onNative("checkbox", [] { return new Checkbox; }, size);
    onNative("radio", [] { return new Radio; }, size);
    onNative("switch", [] { return new Switch; }, [](Reader r, float) { return Switch::bodyOf(readCheck(r).size); });
    onNative("disclosure", [] { return new Disclosure; }, Disclosure::natural);
    onKind(K_SWITCH, [](uint32_t, uint32_t) -> Node * { return new OldSwitch; });
}
}
