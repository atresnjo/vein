// Pull to refresh (facet 12): a ring fills while the content is pulled past its top, and turns while the app refreshes.
#include "touch.h"
#include <algorithm>
#include <cmath>

namespace vein::touch {

static const float ENOUGH = 60, ROOM = 36, RING = 16;

struct Puller final : Decor {
    float by = 0;          // how far it is pulled
    bool asked = false;    // since it was let go
    bool turns = false;
    double began = 0;
    Ticket ticket = 0;
    void gone(Node &) override { stopFrames(ticket); ticket = 0; }
    /// Under the content, which uncovers it.
    void filled(Draw &d, Node &n) override {
        if (d.paper || (!turns && by <= 0)) return;
        const Scrolled s = scrolled(&n);
        const float share = turns ? 1 : std::clamp(by / ENOUGH, 0.f, 1.f), r = RING / 2, top = s.inset[1] - (turns ? ROOM : 0) + 10;
        const D2D1_POINT_2F mid{n.drawn.w / 2, top + r};
        const float width = 2, all = 6.2831853f;
        float from = -all / 4, length = all * share * 0.9f;
        if (turns && !reduceMotion()) {
            // Once around in two seconds, while the arc grows and shrinks.
            const double t = (now() - began) / 1000;
            from += float(std::fmod(t * 1.5, 1.0)) * all;
            length = all * (0.45f + 0.3f * float(std::sin(t * 3)));
        } else if (turns) length = all * 0.75f;
        if (length <= 0.05f) return;
        auto *ink = brush(VeinColor{4, 4}); // the accent
        ink->SetOpacity(turns ? 1 : share);
        Com<ID2D1PathGeometry> g;
        Com<ID2D1GeometrySink> path;
        static Com<ID2D1StrokeStyle> round;
        if (!round) gfx().d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &round);
        if (FAILED(gfx().d2dFactory->CreatePathGeometry(&g)) || FAILED(g->Open(&path))) return;
        const float in = r - width / 2;
        path->BeginFigure({mid.x + in * std::cos(from), mid.y + in * std::sin(from)}, D2D1_FIGURE_BEGIN_HOLLOW);
        path->AddArc(D2D1::ArcSegment({mid.x + in * std::cos(from + length), mid.y + in * std::sin(from + length)}, {in, in}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, length > all / 2 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        path->EndFigure(D2D1_FIGURE_END_OPEN);
        path->Close();
        d.dc->DrawGeometry(g.Get(), ink, width, round.Get());
        ink->SetOpacity(1);
    }
};
static Puller &pullerOf(Node &n) {
    if (Puller *p = n.get<Puller>()) return *p;
    auto &p = n.ensure<Puller>();
    n.decorate(&p);
    return p;
}

void pulled(Node *n, float by, bool let) {
    Puller &p = pullerOf(*n);
    if (!let) p.asked = false;
    if (p.by != by) { p.by = by; n->redraw(); }
    if (!let || p.asked || p.turns) return;
    p.asked = true; // however far it is on its way back
    if (by >= ENOUGH) emit(n->slot, 3100);
}

VEIN_LOAD {
    hooks().scrolls = [](Node &n) {
        const uint32_t flags = scrolls(&n).flags;
        const bool turns = flags & SCROLL_REFRESH && flags & SCROLL_REFRESHING;
        Puller *has = n.get<Puller>();
        if (!has && !turns) return;
        Puller &p = pullerOf(n);
        if (p.turns == turns) return;
        p.turns = turns;
        const Scrolled s = scrolled(&n);
        const bool top = s.at.y <= -s.inset[1] + 1;
        if (turns) {
            p.began = now();
            p.ticket = frames([r = Ref(&n)](double) {
                Node *n = r.get();
                Puller *p = n ? n->get<Puller>() : nullptr;
                if (!p || !p->turns) return false;
                if (!reduceMotion()) n->redraw();
                return true;
            });
            scrollRoom(&n, ROOM);
            // Who reads further down is not moved.
            if (top) scrollTo(&n, {s.at.x, -s.inset[1] - ROOM}, true);
        } else {
            stopFrames(p.ticket);
            p.ticket = 0;
            settle(&n, [r = Ref(&n)] { if (Node *n = r.get()) scrollRoom(n, 0); });
        }
        n.redraw();
    };
}
}
