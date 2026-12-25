// Paragraphs under each other, each set for itself.
#include "sheet.h"
#include <algorithm>
#include <cmath>

namespace vein::text {

void Sheet::look(const Words &w, bool hidden) {
    words = w;
    words.text.clear();
    words.spans.clear(); words.views.clear();
    // The value is what is typed: nothing is cut from it, and no letter becomes another.
    words.lines = 0;
    words.style.cut = 3;
    words.style.shrink = 1;
    words.style.letters = 0;
    hides = hidden;
    for (Set &s : pages) lay(s);
    stack();
}
void Sheet::room(float w, bool wrapped) {
    if (w == width && wrapped == wraps) return;
    width = w; wraps = wrapped;
    for (Set &s : pages) lay(s);
    stack();
}
void Sheet::lay(Set &s) {
    Words one = words;
    one.lines = wraps ? 0 : 1;
    one.text = s.text;
    // A dot for each letter, and nothing for the second half of one: places stay the same.
    if (hides) for (wchar_t &c : one.text) c = IS_LOW_SURROGATE(c) ? L'\u200B' : L'\u25CF';
    s.page = set(one, std::max(width, 1.f), -1);
    auto measure = [&] {
        DWRITE_TEXT_METRICS m{};
        if (s.page.layout) s.page.layout->GetMetrics(&m);
        return m.widthIncludingTrailingWhitespace;
    };
    s.wide = measure();
    if (!wraps && s.wide > width) s.page = set(one, std::ceil(s.wide) + 1, -1);
    s.page.words.style.cut = 0; // which would clip the letters to it
    s.high = 0;
    for (auto &l : s.page.lines()) s.high += l.height;
}
void Sheet::stack() {
    wide = high = 0;
    uint32_t at = 0;
    for (size_t i = 0; i < pages.size(); i++) {
        index[i] = {at, uint32_t(pages[i].text.size()), index[i].apart, high};
        at += index[i].length + index[i].apart;
        high += pages[i].high;
        wide = std::max(wide, pages[i].wide);
    }
    units = at;
}
void Sheet::write(std::wstring_view s) {
    struct Piece { uint32_t from, length, apart; };
    std::vector<Piece> all;
    for (uint32_t at = 0;;) {
        uint32_t end = at;
        while (end < s.size() && !bounds::breakAt(s, end)) end++;
        const uint32_t n = bounds::breakAt(s, end);
        all.push_back({at, end - at, n});
        if (!n) break;
        at = end + n;
    }
    auto same = [&](const Set &a, const Piece &b) { return a.text == s.substr(b.from, b.length); };
    size_t head = 0, tail = 0;
    const size_t most = std::min(pages.size(), all.size());
    while (head < most && same(pages[head], all[head])) head++;
    while (tail < most - head && same(pages[pages.size() - 1 - tail], all[all.size() - 1 - tail])) tail++;
    std::vector<Set> fresh(all.size() - head - tail);
    for (size_t i = 0; i < fresh.size(); i++) { fresh[i].text = s.substr(all[head + i].from, all[head + i].length); lay(fresh[i]); }
    pages.erase(pages.begin() + head, pages.end() - tail);
    pages.insert(pages.begin() + head, std::make_move_iterator(fresh.begin()), std::make_move_iterator(fresh.end()));
    index.assign(all.size(), {});
    for (size_t i = 0; i < all.size(); i++) index[i].apart = all[i].apart;
    stack();
}
size_t Sheet::partOf(uint32_t at) const {
    auto i = std::upper_bound(index.begin(), index.end(), at, [](uint32_t at, const Part &p) { return at < p.from; });
    return i == index.begin() ? 0 : size_t(i - index.begin()) - 1;
}
size_t Sheet::partAt(float y) const {
    auto i = std::upper_bound(index.begin(), index.end(), y, [](float y, const Part &p) { return y < p.top; });
    return i == index.begin() ? 0 : size_t(i - index.begin()) - 1;
}
uint32_t Sheet::hit(Point p, bool *upper) const {
    if (upper) *upper = false;
    if (pages.empty()) return 0;
    const size_t i = partAt(p.y);
    return index[i].from + pages[i].page.hit({p.x, p.y - index[i].top}, upper);
}
Rect Sheet::caret(uint32_t at, bool upper) const {
    if (pages.empty()) return {0, 0, 0, words.size * 1.33f};
    const size_t i = partOf(at);
    Rect r = pages[i].page.caret(std::min(at - index[i].from, index[i].length), upper);
    r.y += index[i].top;
    return r;
}
Page::Line Sheet::lineBox(uint32_t at, bool upper) const {
    if (pages.empty()) return {};
    const size_t i = partOf(at);
    const auto &all = pages[i].page.lines();
    if (all.empty()) return {index[i].from, index[i].from, index[i].from, index[i].top, 0, 0};
    const size_t n = pages[i].page.lineOf(std::min(at - index[i].from, index[i].length), upper);
    Page::Line l = all[n];
    l.from += index[i].from; l.to += index[i].from; l.end += index[i].from;
    if (n + 1 == all.size()) l.end = i + 1 < index.size() ? index[i + 1].from : units;
    l.top += index[i].top;
    return l;
}
std::pair<uint32_t, uint32_t> Sheet::line(uint32_t at, bool upper) const { const Page::Line l = lineBox(at, upper); return {l.from, l.to}; }
bool Sheet::runsBack(uint32_t at) const {
    if (pages.empty()) return false;
    return words.style.reading ? words.style.reading == 2 : text::runsBack(pages[partOf(at)].text);
}
std::vector<Rect> Sheet::rects(uint32_t from, uint32_t to, float top, float bottom) const {
    std::vector<Rect> all;
    if (pages.empty()) return all;
    for (size_t i = partOf(from); i < pages.size() && index[i].from < to; i++) {
        if (index[i].top + pages[i].high < top || index[i].top > bottom) continue;
        const uint32_t a = std::max(from, index[i].from) - index[i].from, b = std::min(to - index[i].from, index[i].length);
        if (a < b) for (Rect r : pages[i].page.rects(a, b - a)) all.push_back({r.x, r.y + index[i].top, r.w, r.h});
    }
    return all;
}
void Sheet::draw(Draw &d, Point at, float top, float bottom, VeinColor fg, const Page::Chosen *c) {
    for (size_t i = partAt(top); i < pages.size() && index[i].top <= bottom; i++) {
        const Part &p = index[i];
        Page::Chosen here;
        const bool in = c && c->from < c->to && c->from <= p.from + p.length && c->to > p.from;
        if (in) {
            here = *c;
            here.from = std::max(c->from, p.from) - p.from;
            here.to = std::min(c->to - p.from, p.length);
            here.on = c->to > p.from + p.length && i + 1 < pages.size();
        }
        pages[i].page.draw(d, {at.x, at.y + p.top}, fg, in ? &here : nullptr);
    }
}
void Sheet::over(Draw &d, Point at, uint32_t from, uint32_t to, D2D1_COLOR_F back, D2D1_COLOR_F ink) {
    for (size_t i = partOf(from); i < pages.size() && index[i].from < to; i++) {
        Page::Chosen here;
        here.from = std::max(from, index[i].from) - index[i].from;
        here.to = std::min(to - index[i].from, index[i].length);
        if (here.from < here.to) pages[i].page.over(d, {at.x, at.y + index[i].top}, here, back, ink);
    }
}
}
