// What a window shows is paint.blood. This is what it asks of the C++ in blood.h, and what a node does of it: it is drawn
// again, and when it is destroyed no window knows it any more. A `Node` and its destructor are C++ for as long as nodes are.
#include "blood.h"
#include "core.h"

using namespace vein;

namespace vein {
void Node::redraw() { if (Window *w = window()) w->redraw(*this); }
Node::~Node() {
    if (last.known) VeinPaintEnds(this);
    forgotten(*this);
}
}

extern "C" {
void VeinCoveredOf(const Node *n, Covered *out) {
    const auto &k = n->last;
    *out = {k.all, k.own, k.from, k.to, k.touched, k.known, k.paints, k.edged};
}
void VeinSetCovered(Node *n, const Covered *c) {
    auto &k = n->last;
    k.all = c->all;
    k.own = c->own;
    k.from = uint8_t(c->from);
    k.to = uint8_t(c->to);
    k.touched = c->touched;
    k.known = c->known;
    k.paints = c->paints;
    k.edged = c->edged;
}
bool VeinStandOf(Node *n, const Matrix *around, Stood *out) {
    Stand s;
    if (!stand(*n, *around, false, s)) return false;
    *out = {s.at, s.own, s.reach, s.shown.width, s.shown.ring.width, s.shown.bg.a};
    return true;
}
uint32_t VeinDecorCount(const Node *n) { return uint32_t(n->decors.size()); }
float VeinDecorsRead(Node *n) {
    float reads = -1;
    for (Decor *one : n->decors) reads = std::max(reads, one->reads(*n));
    return reads;
}
bool VeinDecorsTop(Node *n, const Rect *part) {
    for (Decor *d : n->decors) if (d->tops(*n, *part)) return true;
    return false;
}
void VeinWinPainted(Window *w, Painted *out) {
    const Win &v = static_cast<const Win &>(*w);
    *out = {v.pixels, v.seeing, v.glass, v.viewed, v.buttons(), v.painter.wantsGlass, v.strip()};
}
void VeinWinWake(Window *w) { static_cast<Win *>(w)->wake(); }
void VeinWinBackdrop(Window *w) { static_cast<Win *>(w)->showBackdrop(); }
void VeinPaintTree(Window *w, float dots, int32_t sheet, plain::Rect part, bool buttons) {
    Win &v = static_cast<Win &>(*w);
    ID2D1DeviceContext *dc = gfx().dc;
    Draw d{dc, &v, dots, 1, D2D1::Matrix3x2F::Identity()};
    d.sheet = sheet;
    drawTree(d, *v.content, {part.x, part.y, part.w, part.h});
    dc->SetTransform(D2D1::IdentityMatrix());
    if (buttons) v.drawButtons(d);
}
void VeinLostDevice(HRESULT why) { lostDevice(why); }
void VeinDrawingBusy(bool on) {
    static std::vector<std::unique_ptr<Drawing>> busy;
    if (on) busy.push_back(std::make_unique<Drawing>());
    else if (!busy.empty()) busy.pop_back();
}
}
