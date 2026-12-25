// What pages, tabs and columns have in common: they are laid out at the size the host gives them.
#include "nav.h"
#include <algorithm>
#include <cmath>

namespace vein::nav {

static uint64_t news; // how often a room was told
static auto &all() { static auto &v = *new std::vector<Owner *>; return v; }
const std::vector<Owner *> &owners() { return all(); }
Owner::Owner() { all().push_back(this); }
Owner::~Owner() { all().erase(std::find(all().begin(), all().end(), this)); }
void Owner::changed() {
    if (std::exchange(queued, true)) return;
    afterCommit([r = Ref(this)] {
        auto *o = static_cast<Owner *>(r.get());
        if (!o) return;
        o->queued = false;
        o->settle();
    });
}

bool shows(const Node *n) {
    for (; n; n = n->parent) if (n->hidden || n->leaving) return false;
    return true;
}
float covered(const Node &n) {
    Window *w = n.window();
    if (!w || scrollAround(n.parent)) return 0;
    const Matrix m = n.toWindow();
    return std::clamp(w->titleBar() - m._32, 0.f, std::max(n.frame.h, 0.f));
}

void Room::give(Rect r, float top) {
    if (r.w <= 0 || r.h <= 0) return;
    placed = true;
    if (r.x != frame.x || r.y != frame.y || r.w != frame.w || r.h != frame.h) Node::setFrame(r, false);
    if (std::abs(told[0] - r.w) < 0.01f && std::abs(told[1] - r.h) < 0.01f && std::abs(told[2] - top) < 0.01f) return;
    told[0] = r.w; told[1] = r.h; told[2] = top;
    news++;
    Bytes b;
    for (float f : {r.w, r.h, 0.f, top, 0.f, 0.f}) b.f32(f);
    emit(slot, ON_SIZE, 0, b);
}
void Room::show(bool on) {
    if (hidden == !on) return;
    if (!on) if (Window *w = window()) if (Node *f = w->focused(); f && isIn(f, this)) w->focus(nullptr);
    hidden = !on;
    redraw();
}

bool Room::leaves() {
    if (auto *o = dynamic_cast<Owner *>(parent)) o->changed();
    return Node::leaves();
}

// ---- Badges

void Badge::set(bool on, std::string_view words) {
    has = on;
    label.set(words, {.size = 11, .weight = 600});
}
Size Badge::size() {
    if (!has) return {};
    if (label.empty()) return {6, 6};
    const Size s = label.size(120);
    const float h = std::ceil(s.h) + 2;
    return {std::max(std::ceil(s.w) + 8, h), h};
}
void Badge::draw(Draw &d, Point at, controls::Argb accent) {
    const Size s = size();
    if (!has) return;
    const controls::Palette &p = controls::palette();
    const Rect r{at.x - s.w / 2, at.y - s.h / 2, s.w, s.h};
    controls::fill(d, r, s.h / 2, accent);
    if (!label.empty()) label.draw(d, r, accent == p.accent ? p.onAccent : controls::readsOn(accent), controls::MIDDLE);
}

// ---- After Blood answered

static bool settling;
static void settled() {
    if (settling) return;
    settling = true;
    // A room that has another size gives those in it another one, and so on.
    for (int i = 0; i < 12; i++) {
        const uint64_t before = news;
        std::vector<Ref> now;
        for (Owner *o : all()) if (!o->leaving && o->window()) now.push_back(Ref(o));
        for (const Ref &r : now) if (Node *n = r.get(); n && !n->leaving && n->window()) static_cast<Owner *>(n)->arrange();
        if (!settleToolbars() && news == before) break;
    }
    settling = false;
}

VEIN_LOAD { hooks().settled = settled; }
}
