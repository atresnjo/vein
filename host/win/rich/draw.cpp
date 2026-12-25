// Drawing the text: what lies behind paragraphs (boxes, bars, the color of code), their letters, atoms, lines under and
// through them, and what goes before them.
#include "story.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace vein::rich {

/// Brushes that stay what they are, for the letters of a layout: the shared one is another color with the next call.
static ID2D1SolidColorBrush *pen(D2D1_COLOR_F c) {
    static auto &all = *new std::unordered_map<uint32_t, Com<ID2D1SolidColorBrush>>;
    static uint32_t generation;
    if (generation != gfx().generation || all.size() > 512) { all.clear(); generation = gfx().generation; }
    auto part = [](float f) { return uint32_t(std::lround(std::clamp(f, 0.f, 1.f) * 255)); };
    auto &one = all[part(c.a) << 24 | part(c.r) << 16 | part(c.g) << 8 | part(c.b)];
    if (!one) gfx().dc->CreateSolidColorBrush(c, &one);
    return one.Get();
}
static void fill(Draw &d, Rect r, float radius, VeinColor c) {
    if (r.w <= 0 || r.h <= 0 || clear(c)) return;
    if (radius > 0) d.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), brush(c)); else d.dc->FillRectangle(r.d2d(), brush(c));
}
/// A stretch of a paragraph as boxes, each with its line; points are from the paragraph's first line.
template <class F> static void spread(const Para &p, uint32_t from, uint32_t to, F each) {
    for (const auto &l : p.lines) {
        const uint32_t a = std::max(from, l.from), b = std::min(to, l.to);
        if (a < b) for (const Rect &r : p.page.rects(a, b - a)) each(r, l, a, b);
    }
}

// ---- Letters

/// Gives the letters of a layout their colors: those on the line, or with `rise` those that stand so much higher. The
/// others are clear, for they are drawn in another pass.
static void dye(Para &p, float rise, bool raised) {
    std::vector<uint32_t> now;
    bool some = false;
    for (const Piece &one : p.pieces) {
        const float r = one.run->rise();
        some = some || r != 0;
        now.push_back(r == (raised ? rise : 0) ? argb(one.run->ink()) : 0);
    }
    if (p.inked == gfx().generation + 1 && now == p.inks) return;
    p.inks = now;
    p.inked = gfx().generation + 1;
    uint32_t at = 0;
    for (size_t i = 0; i < p.pieces.size(); i++) {
        const uint32_t n = p.pieces[i].length;
        // The first piece's color is that of the layout, unless it is not to be seen.
        const bool plain = !some && now[i] == now[0];
        p.page.layout->SetDrawingEffect(plain ? nullptr : pen(now[i] ? color(p.pieces[i].run->ink()) : D2D1::ColorF(0, 0)), {at, n});
        at += n;
    }
}
/// The letters, in their own colors or all of them in `ink`.
static void letters(Draw &d, Para &p, Point at, const D2D1_COLOR_F *ink) {
    if (!p.page.layout || p.text.empty()) return;
    IDWriteTextLayout *l = p.page.layout.Get();
    std::vector<float> rises;
    for (const Piece &one : p.pieces) if (const float r = one.run->rise(); r != 0 && std::find(rises.begin(), rises.end(), r) == rises.end()) rises.push_back(r);
    const auto options = D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT;
    // Those that stand higher or lower are drawn again there, each in no more than its own room.
    auto raised = [&](float rise, ID2D1Brush *b) {
        uint32_t from = 0;
        for (const Piece &one : p.pieces) {
            if (one.run->rise() == rise) spread(p, from, from + one.length, [&](Rect r, const text::Page::Line &line, uint32_t, uint32_t) {
                d.dc->PushAxisAlignedClip({at.x + r.x, at.y + line.top - one.run->size, at.x + r.x + r.w, at.y + line.top + line.height + one.run->size}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                d.dc->DrawTextLayout({at.x, at.y - rise}, l, b, options);
                d.dc->PopAxisAlignedClip();
            });
            from += one.length;
        }
    };
    if (!ink) {
        dye(p, 0, false);
        d.dc->DrawTextLayout({at.x, at.y}, l, pen(color(p.pieces[0].run->ink())), options);
        for (float r : rises) { dye(p, r, true); raised(r, pen(color(p.pieces[0].run->ink()))); }
    } else {
        ID2D1Brush *b = pen(*ink), *none = pen(D2D1::ColorF(0, 0));
        l->SetDrawingEffect(nullptr, {0, UINT32(p.text.size())});
        uint32_t from = 0;
        for (const Piece &one : p.pieces) { if (one.run->rise() != 0) l->SetDrawingEffect(none, {from, one.length}); from += one.length; }
        d.dc->DrawTextLayout({at.x, at.y}, l, b, options);
        for (float r : rises) {
            from = 0;
            for (const Piece &one : p.pieces) { l->SetDrawingEffect(one.run->rise() == r ? nullptr : none, {from, one.length}); from += one.length; }
            raised(r, b);
        }
        p.inked = 0;
    }
    for (Atom &a : p.atoms) if (a.run->says() && a.words.layout) spread(p, a.at, a.at + 1, [&](Rect r, const text::Page::Line &line, uint32_t, uint32_t) {
        const Face f = faceOf(*a.run);
        const Point to{at.x + r.x + 3, at.y + line.base - a.words.baseline()};
        if (ink) { d.dc->DrawTextLayout({to.x, to.y}, a.words.layout.Get(), pen(*ink), options); return; }
        fill(d, {at.x + r.x + 1, at.y + line.base - f.up - 1, a.size.w - 2, f.up + f.down + 2}, 4, a.run->bg);
        a.words.draw(d, to, a.run->ink());
    });
}
/// Lines under links and what is underlined, and through what is struck.
static void rules(Draw &d, const Para &p, Point at, const D2D1_COLOR_F *ink) {
    uint32_t from = 0;
    for (const Piece &one : p.pieces) {
        const Run &r = *one.run;
        const uint32_t a = from, b = from += one.length;
        const bool under = r.flags & (UNDER | LINK);
        if ((!under && !(r.flags & STRUCK)) || r.flags & (WORDS | VIEW)) continue;
        const float size = r.points(), thick = std::max(size / 14, 1 / d.scale);
        for (const auto &l : p.lines) {
            uint32_t x = std::max(a, l.from), y = std::min(b, l.to);
            // The spaces a line breaks at have no line under them.
            if (y == l.to && l.to == l.end && l.to < p.text.size()) while (y > x && iswspace(p.text[y - 1])) y--;
            if (x >= y) continue;
            const float base = at.y + l.base - r.rise();
            for (const Rect &q : p.page.rects(x, y - x)) {
                auto *c = brush(ink ? *ink : color(r.ink()));
                if (under) { const float v = std::round((base + size * 0.1f) * d.scale) / d.scale; d.dc->FillRectangle({at.x + q.x, v, at.x + q.x + q.w, v + thick}, c); }
                if (r.flags & STRUCK) { const float v = std::round((base - size * 0.27f) * d.scale) / d.scale; d.dc->FillRectangle({at.x + q.x, v, at.x + q.x + q.w, v + thick}, c); }
            }
        }
    }
}

// ---- Around the letters

static const Box *boxOf(const Para &p, uint32_t number) {
    for (const Box &b : p.dress->boxes) if (b.number == number) return &b;
    return nullptr;
}
/// The boxes a paragraph is in, each once for all of its paragraphs.
void Story::drawBoxes(Draw &d, Point at, size_t i, std::vector<uint32_t> &drawn) {
    for (const Box &b : all[i].dress->boxes) {
        if ((clear(b.back) && clear(b.bar)) || std::find(drawn.begin(), drawn.end(), b.number) != drawn.end()) continue;
        drawn.push_back(b.number);
        size_t a = i, z = i;
        const Box *top = &b, *bottom = &b;
        while (!top->first && a) { const Box *o = boxOf(all[a - 1], b.number); if (!o) break; top = o; a--; }
        while (!bottom->last && z + 1 < all.size()) { const Box *o = boxOf(all[z + 1], b.number); if (!o) break; bottom = o; z++; }
        const float y = row(a).top - top->over, end = row(z).bottom + bottom->under;
        const Rect r{at.x + (all[i].rtl ? b.end : b.place), at.y + y, wide - b.place - b.end, end - y};
        fill(d, r, 8, b.back);
        fill(d, {all[i].rtl ? r.x + r.w - 3 : r.x, r.y, 3, r.h}, 1.5f, b.bar);
    }
}
void Story::drawBehind(Draw &d, Point at, size_t i) {
    const Para &p = all[i];
    const Dress &y = *p.dress;
    const Row r = row(i);
    // A bar goes on through the room between two paragraphs that both have it.
    if (!(y.flags & L_RULE)) for (const float x : y.bars) {
        auto has = [&](size_t k) { const auto &o = all[k].dress->bars; return std::find(o.begin(), o.end(), x) != o.end(); };
        const float top = i && has(i - 1) ? p.outer : r.top, bottom = i + 1 < all.size() && has(i + 1) ? p.bottom : r.bottom;
        fill(d, {at.x + (p.rtl ? wide - x - 3 : x), at.y + top, 3, bottom - top}, 0, y.bar);
    }
    uint32_t from = 0;
    for (const Piece &one : p.pieces) {
        const Run &run = *one.run;
        if (!clear(run.bg) && !(run.flags & (WORDS | VIEW))) {
            const Face f = faceOf(run);
            spread(p, from, from + one.length, [&](Rect q, const text::Page::Line &l, uint32_t, uint32_t) {
                fill(d, {at.x + p.x + q.x - 1, at.y + p.top + l.base - run.rise() - f.up - 1, q.w + 2, f.up + f.down + 2}, 3, run.bg);
            });
        }
        from += one.length;
    }
}
/// The box of a task, a marker, or the line that a rule is.
void Story::drawLead(Draw &d, Point at, size_t i) {
    Para &p = all[i];
    const Dress &y = *p.dress;
    const Row r = row(i);
    if (y.flags & L_RULE) fill(d, {at.x + (p.rtl ? y.tail : y.inset), at.y + std::round((r.top + r.bottom) / 2), wide - y.inset - y.tail, 1}, 0, y.bar);
    if (y.flags & L_TASK) {
        const Rect b = taskBox(i);
        const float x = at.x + b.x, t = at.y + b.y, n = b.w, w = std::max(n / 11, 1.f);
        if (!(y.flags & L_CHECKED)) {
            d.dc->DrawRoundedRectangle(D2D1::RoundedRect({x + w / 2, t + w / 2, x + n - w / 2, t + n - w / 2}, n * 0.2f, n * 0.2f), brush(clear(y.marker) ? VeinColor{2, 2} : y.marker), w);
            return;
        }
        fill(d, {x, t, n, n}, n * 0.22f, {4, 4});
        Com<ID2D1PathGeometry> path;
        Com<ID2D1GeometrySink> sink;
        if (FAILED(gfx().d2dFactory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
        sink->BeginFigure({x + n * 0.26f, t + n * 0.53f}, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine({x + n * 0.44f, t + n * 0.71f});
        sink->AddLine({x + n * 0.75f, t + n * 0.31f});
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close())) return;
        static Com<ID2D1StrokeStyle> round;
        if (!round) gfx().d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
        // What Windows writes on the accent, for that can be a light color.
        d.dc->DrawGeometry(path.Get(), brush(text::ON_SELECTED), w * 1.3f, round.Get());
    } else if (p.mark.layout) {
        const float x = y.inset - 7 - p.markWide;
        p.mark.draw(d, {at.x + (p.rtl ? wide - x - p.markWide : x), at.y + r.base - p.mark.baseline()}, clear(y.marker) ? VeinColor{2, 2} : y.marker);
    }
}

// ---- All of it

/// What of a paragraph is selected, as boxes in the text.
std::vector<Rect> Story::chosen(size_t i, uint32_t from, uint32_t to) const {
    const Para &p = all[i];
    if (from > p.to() || to <= p.from) return {};
    text::Page::Chosen c;
    c.from = std::max(from, p.from) - p.from;
    c.to = std::min(to - p.from, uint32_t(p.text.size()));
    c.on = to > p.to() && i + 1 < all.size();
    auto boxes = p.page.chosen(c);
    for (Rect &r : boxes) { r.x += p.x; r.y += p.top; }
    return boxes;
}
static Rect settled(Draw &d, Point at, const Rect &r) {
    auto even = [&](float v) { return std::round(v * d.scale) / d.scale; };
    const float x = even(at.x + r.x), y = even(at.y + r.y);
    return {x, y, even(at.x + r.x + r.w) - x, even(at.y + r.y + r.h) - y};
}
void Story::draw(Draw &d, Point at, float top, float bottom, const Marks *c) {
    ready();
    // Boxes and the color of code reach a little out of their paragraphs.
    const size_t first = paraAt(top - 24);
    size_t end = first;
    while (end < all.size() && all[end].outer <= bottom + 24) end++;
    std::vector<uint32_t> boxes;
    size_t code = 0;
    for (size_t i = first; i < end; i++) {
        drawBoxes(d, at, i, boxes);
        const Para &p = all[i];
        if (p.is(L_CODE) && !clear(p.dress->back) && i >= code) {
            // All lines of the code have one background.
            size_t a = i, z = i;
            while (a && !all[a].dress->first) a--;
            while (z + 1 < all.size() && !all[z].dress->last) z++;
            code = z + 1;
            const float y = row(a).top - 7, h = row(z).bottom + 7 - y;
            fill(d, {at.x + (p.rtl ? p.dress->tail : p.dress->inset), at.y + y, wide - p.dress->inset - p.dress->tail, h}, 6, p.dress->back);
        }
        drawBehind(d, at, i);
    }
    // The system's color covers the letters, which are drawn again on it; one of the app's lies behind them.
    const bool covers = c && c->active && clear(c->color);
    if (c && !covers) for (size_t i = first; i < end; i++) for (const Rect &r : chosen(i, c->from, c->to)) d.dc->FillRectangle(settled(d, at, r).d2d(), brush(c->active ? c->color : VeinColor{8, 8}));
    for (size_t i = first; i < end; i++) {
        Para &p = all[i];
        const Point to{at.x + p.x, at.y + p.top};
        letters(d, p, to, nullptr);
        rules(d, p, to, nullptr);
        drawLead(d, at, i);
    }
    if (covers) over(d, at, c->from, c->to, color(text::SELECTED), color(text::ON_SELECTED));
}
void Story::over(Draw &d, Point at, uint32_t from, uint32_t to, D2D1_COLOR_F back, D2D1_COLOR_F ink) {
    ready();
    for (size_t i = paraOf(from); i < all.size() && all[i].from <= to; i++) {
        Para &p = all[i];
        const Point here{at.x + p.x, at.y + p.top};
        if (d.window) if (const float y = here.y * d.at._22 + d.at._32; d.at._12 == 0 && d.at._21 == 0 && (y > d.window->size().h || y + p.high * d.at._22 < 0)) continue;
        for (const Rect &r : chosen(i, from, to)) {
            const Rect box = settled(d, at, r);
            d.dc->FillRectangle(box.d2d(), brush(back));
            d.dc->PushAxisAlignedClip(box.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
            letters(d, p, here, &ink);
            rules(d, p, here, &ink);
            d.dc->PopAxisAlignedClip();
        }
    }
}
}
