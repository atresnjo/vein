// The small label beside a control that shows a symbol alone.
#include "control.h"
#include "../overlay/menu.h"
#include <algorithm>

namespace vein::controls {

struct Tip final : Node {
    Label words;
    void draw(Draw &d) override {
        const Palette &p = palette();
        if (p.plain || !d.window->frosted()) {
            fill(d, {0, 0, drawn.w, drawn.h}, p.plain ? 0 : 4, p.flyout);
            stroke(d, {0, 0, drawn.w, drawn.h}, p.plain ? 0 : 4, p.flyoutEdge);
        }
        words.draw(d, {9, 6, drawn.w - 18, drawn.h - 14}, p.text, START, rightToLeft(this));
    }
};
static struct { Ref of; Timer timer = 0; Window *panel = nullptr; } now_;
static double last = -1e9; // when one went: another follows at once

static void open() {
    auto *c = static_cast<Control *>(now_.of.get());
    Window *w = c ? c->window() : nullptr;
    if (!w || c->off || !w->open() || menu::isOpen() || !(now_.panel = openPanel(w, true, true))) return;
    auto *t = new Tip;
    t->words.set(c->tip, {.size = 12, .lines = 6});
    putIn(t, now_.panel->root());
    const float s = w->scale();
    const Size z = t->words.size(320 - 18);
    const LONG across = lround((z.w + 18) * s), high = lround((z.h + 14) * s);
    t->setFrame({0, 0, float(across) / s, float(high) / s}, false);
    const RECT at = screenOf(*c, c->tipped());
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(MonitorFromRect(&at, MONITOR_DEFAULTTONEAREST), &m);
    const LONG gap = lround(6 * s), x = std::clamp((at.left + at.right - across) / 2, m.rcWork.left, std::max(m.rcWork.right - across, m.rcWork.left));
    LONG y = at.top - gap - high;
    if (y < m.rcWork.top) y = at.bottom + gap;
    placePanel(now_.panel, {x, y, x + across, y + high}, s);
}
void showTip(Control &c) {
    if (c.tip.empty() || (now_.of.id == c.id && (now_.timer || now_.panel))) return;
    hideTip();
    now_.of = Ref(&c);
    UINT wait = 400;
    SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0, &wait, 0);
    now_.timer = after(now() - last < 300 ? 1 : wait, [] { now_.timer = 0; open(); });
}
void hideTip(const Control *c) {
    if (c && now_.of.id != c->id) return;
    cancel(std::exchange(now_.timer, 0));
    if (now_.panel) {
        last = now();
        for (Node *n : std::vector<Node *>(now_.panel->root()->children)) putAway(n);
        closePanel(std::exchange(now_.panel, nullptr));
    }
    now_.of = {};
}
VEIN_LOAD {
    // Its panel goes with what it is over.
    hooks().closing = [](Window &w) { if (Node *n = now_.of.get(); n && hostOf(n->window()) == hostOf(&w) && now_.panel != &w) hideTip(); };
}
}
