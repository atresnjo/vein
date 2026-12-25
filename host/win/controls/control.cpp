// What all controls do alike: what the pointer and the keys do to them, their states and the ways between, the focus.
#include "control.h"
#include "../core/core.h"
#include "flyout.h"
#include <algorithm>

namespace vein::controls {

/// Around a control while the keyboard has brought the focus to it.
struct Halo final : Decor {
    Control *of = nullptr;
    bool on() const { return of->state & S_FOCUSED && of->focusable(); }
    void under(Draw &, Node &) override {
        of->shown = now();
        if (of->stirs(of->shown)) of->run();
    }
    void over(Draw &d, Node &) override { if (on()) ring(d, of->ringed(), of->round()); }
    float reach(Node &) override { return on() ? 3 : 0; }
};

Control::Control() {
    auto &h = ensure<Halo>();
    h.of = this;
    decorate(&h);
}
void Control::setPaint(const VeinPaint &p) {
    // Its body is its own: the style of the node says how large it is and how much of it shows.
    VeinPaint own = p;
    own.bg = own.hover = own.border = {};
    own.borderWidth = own.radius = 0;
    Node::setPaint(own);
}
State Control::how(int part) const {
    if (off) return OFF;
    if (held >= 0) return part == held && (keyed || over == held) ? PRESSED : REST;
    if (open) return PRESSED;
    return part == over ? HOVER : REST;
}

// ---- On the way

static const double FADE = 83;
Argb Control::fade(int which, Argb to) {
    // On paper it is another color for the one page.
    if (onPaper()) return to;
    const double t = now();
    for (Fade &f : fades) if (f.which == which) {
        const Argb at = between(f.from, f.to, float((t - f.began) / FADE));
        if (f.to == to) return at;
        if (reduceMotion() || palette().plain) { f.from = f.to = to; return to; }
        f = {which, at, to, t};
        run();
        return at;
    }
    fades.push_back({which, to, to, 0});
    return to;
}
bool Control::stirs(double ms) {
    for (const Fade &f : fades) if (f.from != f.to && ms - f.began < FADE) return true;
    return moves(ms);
}
void Control::run() {
    if (ticket) return;
    shown = now();
    ticket = frames([this](double ms) {
        redraw();
        // Not drawn for a while: scrolled away or hidden. It goes on when it is drawn again.
        if (stirs(ms) && ms - shown < 300) return true;
        ticket = 0;
        return false;
    });
}
void glide(Control &c, motion::Number &n, double to, double ms, bool at_once) {
    if (at_once || reduceMotion() || !c.window()) { n.set(to); c.redraw(); return; }
    if (n.goal() == to) return;
    n.go(to, motion::comes(ms / 1000));
    c.run();
}
void Control::later(std::function<void()> fn) { post([r = Ref(this), fn = std::move(fn)] { if (r) fn(); }); }

// ---- The pointer

void Control::tell(int part, uint32_t mods, bool key) {
    hideTip(this);
    // What it tells may be the end of it.
    const Ref still(this);
    viaKey = key;
    act(part, mods);
    if (still) viaKey = false;
}

void Control::repeat(uint32_t ms) {
    timer = after(ms, [this] {
        timer = 0;
        if (held < 0) return;
        const Ref still(this);
        if (keyed || over == held) tell(held, 0, keyed);
        if (still && held >= 0) repeat(50);
    });
}
void Control::letGo() {
    cancel(std::exchange(timer, 0));
    held = -1; keyed = 0;
    redraw();
}
bool Control::press(const Press &p) {
    auto look = [&](int part) {
        if (std::exchange(over, part) == part) return;
        redraw();
        if (tip.empty()) return;
        hideTip(this);
        if (part >= 0 && p.phase == P_HOVER) showTip(*this);
    };
    switch (p.phase) {
        case P_HOVER: look(off ? -1 : partAt(p.at)); return !off;
        case P_LEAVE: look(-1); return true;
        case P_DOWN: {
            if (p.button || off) return false;
            hideTip(this);
            look(partAt(p.at));
            if ((follows = down(p))) { redraw(); return true; }
            if (over < 0) return false;
            held = over; keyed = 0;
            redraw();
            if (repeats(held)) {
                later([this, part = held] { tell(part, 0, false); });
                repeat(400);
            }
            return true;
        }
        case P_MOVE:
            look(off ? -1 : partAt(p.at));
            if (follows) moved(p);
            return true;
        case P_UP: case P_CANCEL: {
            look(off || p.phase == P_CANCEL ? -1 : partAt(p.at));
            if (std::exchange(follows, false)) { redraw(); up(p, p.phase == P_CANCEL); return true; }
            const int part = held;
            const bool on = part >= 0 && over == part && !keyed && !off && !repeats(part);
            letGo();
            if (on) tell(part, p.mods, false);
            return true;
        }
    }
    return false;
}

// ---- The keyboard

bool Control::key(const Key &k) {
    if (off) return false;
    if (!k.down) {
        if (k.vk != keyed) return false;
        const int part = held;
        const bool acts = !repeats(part);
        letGo();
        if (acts) tell(part, k.mods, true);
        return true;
    }
    if (k.mods & ~uint32_t(M_SHIFT)) return false;
    if (k.vk == VK_SPACE) {
        const int part = chosen();
        if (part < 0) return false;
        if (k.repeat || held >= 0) return true;
        held = part; keyed = k.vk;
        redraw();
        if (repeats(part)) { repeat(400); tell(part, k.mods, true); }
        return true;
    }
    if (k.vk == VK_RETURN && takesReturn() && chosen() >= 0) {
        if (!k.repeat) tell(chosen(), k.mods, true);
        return true;
    }
    if (k.vk == VK_ESCAPE && keyed) { letGo(); return true; }
    return false;
}
void Control::focus(bool on, Focused how) {
    if (!on) hideTip(this); else if (!tip.empty() && (how == Focused::Next || how == Focused::Previous)) showTip(*this);
    if (!on && keyed) letGo();
    redraw();
}
bool Control::axPress(uint32_t) {
    if (off || chosen() < 0) return false;
    tell(chosen(), 0, true);
    return true;
}

// ---- The buttons that Return and Escape press

static std::vector<Ref> mains, outs;
static void list(std::vector<Ref> &all, Control &c, bool on) {
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Ref &r) { return !r || r.id == c.id; }), all.end());
    if (on) all.push_back(Ref(&c));
}
void answersReturn(Control &c, bool on) { list(mains, c, on); }
void answersEscape(Control &c, bool on) { list(outs, c, on); }
static bool there(Node *n) {
    for (; n; n = n->parent) if (n->hidden || n->paint.opacity <= 0) return false;
    return true;
}
static Control *answering(const std::vector<Ref> &all, Window &w) {
    Node *stage = hooks().stage ? hooks().stage(w) : nullptr;
    for (size_t i = all.size(); i-- > 0;) {
        auto *c = static_cast<Control *>(all[i].get());
        if (!c || c->off || c->leaving || c->window() != &w || (stage && !isIn(c, stage)) || !there(c)) continue;
        return c;
    }
    return nullptr;
}
static bool pressed(const std::vector<Ref> &all, Window &w) {
    Control *c = answering(all, w);
    if (c) c->act(c->chosen(), 0);
    return c;
}
bool escapes(Window &w) { return answering(outs, w); }
void Control::gone() {
    flyout::gone(*this);
    hideTip(this);
    cancel(std::exchange(timer, 0));
    if (ticket) stopFrames(std::exchange(ticket, 0));
    list(mains, *this, false);
    list(outs, *this, false);
}

RECT screenOf(const Node &n, Rect r) {
    Window *w = n.window();
    if (!w) return {};
    const D2D1_MATRIX_3X2_F m = n.toWindow();
    auto at = [&](float x, float y) { return w->screen({x * m._11 + y * m._21 + m._31, x * m._12 + y * m._22 + m._32}); };
    const POINT a = at(r.x, r.y), b = at(r.x + r.w, r.y + r.h);
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

// ---- Events

std::vector<std::string> strings(Reader &r) {
    std::vector<std::string> out;
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) out.emplace_back(r.str());
    return out;
}

VEIN_LOAD {
    hooks().unused = [](Window &w, const Key &k) {
        if (!k.down || k.repeat || k.mods) return false;
        return k.vk == VK_RETURN ? pressed(mains, w) : k.vk == VK_ESCAPE && pressed(outs, w);
    };
}
}
