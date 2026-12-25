// Reading the document's blocks, keeping the paragraphs in step with them and with what is typed, and setting them.
#include "story.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace vein::rich {

static bool same(VeinColor a, VeinColor b) { return a.light == b.light && a.dark == b.dark; }
bool Run::operator==(const Run &o) const {
    return flags == o.flags && weight == o.weight && atom == o.atom && size == o.size && same(fg, o.fg) && same(bg, o.bg) && link == o.link && title == o.title && family == o.family && words == o.words;
}
bool Box::operator==(const Box &o) const {
    return number == o.number && first == o.first && last == o.last && place == o.place && end == o.end && over == o.over && under == o.under && same(back, o.back) && same(bar, o.bar);
}
bool Dress::operator==(const Dress &o) const {
    return flags == o.flags && level == o.level && align == o.align && depth == o.depth && inset == o.inset && tail == o.tail && above == o.above && below == o.below && spacing == o.spacing
        && same(marker, o.marker) && same(bar, o.bar) && same(back, o.back) && mark == o.mark && bars == o.bars && boxes == o.boxes && base == o.base && first == o.first && last == o.last;
}

// ---- Reading

/// A number that a layout can work with, whatever came.
static float sane(float f, float least, float most) { return std::isfinite(f) ? std::clamp(f, least, most) : least; }
Run readRun(Reader &r, uint32_t *length) {
    const uint32_t n = r.u32();
    if (length) *length = n;
    Run a;
    a.flags = r.u32();
    a.size = sane(r.f32(), 1, 2000);
    a.weight = r.u32();
    a.fg = r.color(); a.bg = r.color();
    if (a.flags & LINK) { a.link = std::string(r.str()); a.title = std::string(r.str()); }
    if (a.flags & FAMILY) a.family = std::string(r.str());
    if (a.flags & WORDS) { a.atom = r.u32(); a.words = std::string(r.str()); }
    if (a.flags & VIEW) a.atom = r.u32();
    return a;
}
static std::vector<Piece> cut(const std::vector<Piece> &all, uint32_t from, uint32_t to) {
    std::vector<Piece> some;
    uint32_t at = 0;
    for (const Piece &p : all) {
        const uint32_t a = std::max(at, from), b = std::min(at + p.length, to);
        if (a < b) some.push_back({b - a, p.run});
        at += p.length;
    }
    return some;
}
static void add(std::vector<Piece> &all, Piece p) {
    if (!p.length) return;
    // Two atoms that look the same stay two.
    if (!all.empty() && !(p.run->flags & (WORDS | VIEW)) && (all.back().run == p.run || *all.back().run == *p.run)) all.back().length += p.length;
    else all.push_back(std::move(p));
}
/// Whether a paragraph runs from right to left: by its first letter, and as the view does when it has none.
static bool turned(std::wstring_view s, bool code, bool fromRight) {
    if (text::runsBack(s)) return true;
    if (code || !fromRight) return false;
    for (wchar_t c : s) if (IsCharAlphaW(c)) return false;
    return true;
}
/// Reads one block: a paragraph, or one for each line of code.
static void readBlock(Reader &r, std::vector<Para> &out, bool fromRight) {
    Dress d;
    d.flags = r.u32(); d.level = r.u32(); d.align = r.u32();
    d.inset = sane(r.f32(), 0, 100000); d.tail = sane(r.f32(), 0, 100000);
    d.above = sane(r.f32(), 0, 100000); d.below = sane(r.f32(), 0, 100000);
    const float share = sane(r.f32(), 0, 100);
    d.marker = r.color(); d.mark = wide(r.str()); d.depth = r.u32();
    uint32_t n = r.u32();
    d.bar = r.color();
    for (; n && r.at < r.end; n--) d.bars.push_back(r.f32());
    for (n = r.u32(); n && r.at < r.end; n--) {
        Box b;
        b.number = r.u32();
        const uint32_t side = r.u32();
        b.first = side & 1; b.last = side & 2;
        b.place = r.f32(); b.end = r.f32(); b.over = r.f32(); b.under = r.f32();
        b.back = r.color(); b.bar = r.color();
        d.boxes.push_back(b);
    }
    d.back = r.color();
    d.base = readRun(r);
    d.spacing = std::max(share - 1, 0.f) * d.base.size * 1.2f;
    const std::wstring words = wide(r.str());
    const auto base = std::make_shared<const Run>(d.base);
    std::vector<Piece> pieces;
    uint32_t at = 0;
    const uint32_t size = uint32_t(words.size());
    for (n = r.u32(); n && r.at < r.end; n--) {
        uint32_t length = 0;
        Run one = readRun(r, &length);
        length = std::min(length, size - at);
        add(pieces, {length, std::make_shared<const Run>(std::move(one))});
        at += length;
    }
    add(pieces, {size - at, base});

    const bool code = d.flags & L_CODE, rtl = turned(words, code, fromRight);
    std::vector<uint32_t> stops;
    for (uint32_t i = 0; i < size; i++) if (words[i] == L'\n') stops.push_back(i);
    stops.push_back(size);
    // All the lines between the first and the last are dressed alike.
    DressRef middle;
    for (size_t i = 0; i < stops.size(); i++) {
        const uint32_t from = i ? stops[i - 1] + 1 : 0;
        const bool first = !i, last = i + 1 == stops.size();
        Para p;
        p.text = words.substr(from, stops[i] - from);
        p.pieces = cut(pieces, from, stops[i]);
        p.rtl = rtl;
        if (first || last || !middle) {
            Dress own = d;
            own.first = first; own.last = last;
            own.above = first ? d.above + (code ? 7 : 0) : 0;
            own.below = last ? d.below + (code ? 7 : 0) : 0;
            if (!first) { own.flags &= ~uint32_t(L_TASK); own.mark.clear(); }
            for (Box &b : own.boxes) { b.first = b.first && first; b.last = b.last && last; }
            p.dress = std::make_shared<const Dress>(std::move(own));
            if (!first && !last) middle = p.dress;
        } else p.dress = middle;
        out.push_back(std::move(p));
    }
}

// ---- The text

Story::Story() {
    all.emplace_back();
    all[0].dress = std::make_shared<const Dress>();
}
uint32_t Moves::of(uint32_t x) const {
    // What is put in at a place comes after it.
    for (const One &m : all) x = x <= m.at ? x : x >= m.at + m.length ? x - m.length + m.put : std::min(x, m.at + m.put);
    return x;
}
const Run &Para::run(uint32_t at) const {
    uint32_t end = 0;
    for (const Piece &p : pieces) if ((end += p.length) >= std::max(at, 1u)) return *p.run;
    return dress->base;
}
std::wstring Story::text() const {
    std::wstring s;
    s.reserve(length());
    for (size_t i = 0; i < all.size(); i++) { if (i) s += L'\n'; s += all[i].text; }
    return s;
}
std::wstring Story::slice(uint32_t from, uint32_t to) const {
    std::wstring s;
    to = std::min(to, length());
    if (from >= to) return s;
    for (size_t i = paraOf(from); i < all.size() && all[i].from < to; i++) {
        const Para &p = all[i];
        const uint32_t a = std::max(from, p.from) - p.from, b = std::min(to - p.from, uint32_t(p.text.size()));
        if (a < b) s.append(p.text, a, b - a);
        if (to > p.to() && i + 1 < all.size()) s += L'\n';
    }
    return s;
}
size_t Story::paraOf(uint32_t at) const {
    auto i = std::upper_bound(all.begin(), all.end(), at, [](uint32_t at, const Para &p) { return at < p.from; });
    return i == all.begin() ? 0 : size_t(i - all.begin()) - 1;
}
const Run *Story::letter(uint32_t at) const {
    const Para &p = para(at);
    uint32_t end = p.from;
    for (const Piece &one : p.pieces) if (at < (end += one.length)) return one.run.get();
    return nullptr;
}
std::pair<uint32_t, uint32_t> Story::linkAt(uint32_t at) const {
    const Para &p = para(at);
    uint32_t from = p.from;
    std::pair<uint32_t, uint32_t> found{0, 0};
    const std::string *link = nullptr;
    for (const Piece &one : p.pieces) {
        const uint32_t to = from + one.length;
        if (one.run->link.empty() || (link && *link != one.run->link)) { if (found.second > at && found.first <= at) return found; link = nullptr; found = {0, 0}; }
        if (!one.run->link.empty()) { if (!link) found.first = from; link = &one.run->link; found.second = to; }
        from = to;
    }
    return found.second > at && found.first <= at ? found : std::pair<uint32_t, uint32_t>{0, 0};
}
void Story::number() {
    uint32_t at = 0;
    for (Para &p : all) { p.from = at; at += uint32_t(p.text.size()) + 1; }
    placed = false;
}
void Story::edit(uint32_t at, uint32_t length, std::wstring_view with, const RunRef &run) {
    const size_t i = paraOf(at), j = paraOf(at + length);
    const uint32_t a = at - all[i].from, b = std::min(at + length - all[j].from, uint32_t(all[j].text.size()));
    Para p;
    p.dress = all[i].dress;
    p.text = all[i].text.substr(0, a) + std::wstring(with) + all[j].text.substr(b);
    for (Piece &one : cut(all[i].pieces, 0, a)) add(p.pieces, std::move(one));
    add(p.pieces, {uint32_t(with.size()), run ? run : std::make_shared<const Run>(p.dress->base)});
    for (Piece &one : cut(all[j].pieces, b, uint32_t(all[j].text.size()))) add(p.pieces, std::move(one));
    std::vector<Para> now;
    for (uint32_t from = 0;;) {
        const size_t stop = p.text.find(L'\n', from);
        const uint32_t to = uint32_t(stop == p.text.npos ? p.text.size() : stop);
        Para one;
        one.dress = p.dress;
        one.text = p.text.substr(from, to - from);
        one.pieces = cut(p.pieces, from, to);
        // Code runs as the whole of it does, which the document knows.
        one.rtl = p.dress->flags & L_CODE ? all[i].rtl : turned(one.text, false, fromRight);
        now.push_back(std::move(one));
        if (stop == p.text.npos) break;
        from = to + 1;
    }
    if (now.size() == 1 && i == j) all[i] = std::move(now[0]);
    else {
        all.erase(all.begin() + i, all.begin() + j + 1);
        all.insert(all.begin() + i, std::make_move_iterator(now.begin()), std::make_move_iterator(now.end()));
    }
    number();
}
static bool alike(const Para &a, const Para &b) {
    if (a.rtl != b.rtl || a.text != b.text || a.pieces.size() != b.pieces.size()) return false;
    for (size_t i = 0; i < a.pieces.size(); i++) if (a.pieces[i].length != b.pieces[i].length || !(a.pieces[i].run == b.pieces[i].run || *a.pieces[i].run == *b.pieces[i].run)) return false;
    return a.dress == b.dress || *a.dress == *b.dress;
}
bool Story::patch(Reader &r, uint32_t from, uint32_t left, bool more, uint32_t count, Moves &moves) {
    std::vector<Para> now;
    for (uint32_t i = 0; i < count && r.at < r.end; i++) readBlock(r, now, fromRight);
    if (now.empty() && !more) return true;
    const uint32_t size = length();
    if (from > size || left > size - from) return false;
    // It is whole paragraphs that change.
    const uint32_t end = size - left;
    const size_t a = paraOf(from);
    if (all[a].from != from) return false;
    size_t b = all.size();
    if (more) { b = paraOf(end); if (all[b].from != end || b < a) return false; } else if (left) return false;

    auto words = [&](const Para *p, const Para *stop) {
        std::wstring s;
        for (; p != stop; p++) { s += p->text; if (more || p + 1 != stop) s += L'\n'; }
        return s;
    };
    const std::wstring was = words(all.data() + a, all.data() + b), is = words(now.data(), now.data() + now.size());
    size_t head = 0, tail = 0;
    const size_t least = std::min(was.size(), is.size());
    while (head < least && was[head] == is[head]) head++;
    while (tail < least - head && was[was.size() - 1 - tail] == is[is.size() - 1 - tail]) tail++;
    if (head && IS_HIGH_SURROGATE(is[head - 1])) head--;
    if (tail && IS_LOW_SURROGATE(is[is.size() - tail])) tail--;
    if (was.size() > head + tail || is.size() > head + tail) moves.all.push_back({from + uint32_t(head), uint32_t(was.size() - head - tail), uint32_t(is.size() - head - tail)});

    // Paragraphs that stayed as they are keep what they were set to.
    const size_t olds = b - a, most = std::min(olds, now.size());
    size_t first = 0, last = 0;
    while (first < most && alike(all[a + first], now[first])) { now[first] = std::move(all[a + first]); first++; }
    while (last < most - first && alike(all[b - 1 - last], now[now.size() - 1 - last])) { now[now.size() - 1 - last] = std::move(all[b - 1 - last]); last++; }
    if (olds == now.size()) std::move(now.begin(), now.end(), all.begin() + a);
    else {
        all.erase(all.begin() + a, all.begin() + b);
        all.insert(all.begin() + a, std::make_move_iterator(now.begin()), std::make_move_iterator(now.end()));
    }
    number();
    return true;
}

// ---- Setting it

Face faceOf(const Run &r) {
    static auto &known = *new std::map<std::tuple<std::string, bool, bool, uint32_t, float>, Face>;
    const float size = r.points();
    auto [i, fresh] = known.try_emplace({r.family, bool(r.flags & MONO), bool(r.flags & ITALIC), r.weight, size}, Face{size * 1.08f, size * 0.25f, size * 0.7f});
    if (!fresh) return i->second;
    auto [name, fonts] = text::family(r.family, r.flags & MONO, size);
    if (!fonts) gfx().dwrite->GetSystemFontCollection(&fonts);
    UINT32 at = 0;
    BOOL there = FALSE;
    Com<IDWriteFontFamily> family;
    Com<IDWriteFont> font;
    if (fonts && SUCCEEDED(fonts->FindFamilyName(name.c_str(), &at, &there)) && there && SUCCEEDED(fonts->GetFontFamily(at, &family))
        && SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT(std::clamp(r.weight, 1u, 999u)), DWRITE_FONT_STRETCH_NORMAL, r.flags & ITALIC ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, &font))) {
        DWRITE_FONT_METRICS m;
        font->GetMetrics(&m);
        const float unit = size / float(std::max<UINT16>(m.designUnitsPerEm, 1));
        i->second = {m.ascent * unit, m.descent * unit, m.capHeight * unit};
    }
    return i->second;
}
static text::Words plain(const std::wstring &s, const Run &r) {
    text::Words w;
    w.text = s;
    w.size = r.points();
    w.weight = r.weight ? r.weight : 400;
    w.style.family = r.family;
    w.style.flags = (r.flags & ITALIC ? uint32_t(text::T_ITALIC) : 0u) | (r.flags & MONO ? uint32_t(text::T_MONO) : 0u);
    return w;
}
static float widthOf(const text::Page &p) {
    DWRITE_TEXT_METRICS m{};
    return p.layout && SUCCEEDED(p.layout->GetMetrics(&m)) ? m.widthIncludingTrailingWhitespace : 0;
}
static const float ENDLESS = 1000000;

void Story::lay(Para &p) {
    const Dress &d = *p.dress;
    const bool code = d.flags & L_CODE;
    const float pad = code ? 10 : 0;
    p.set = true;
    p.width = std::max(wide - d.inset - d.tail - 2 * pad, 1.f);
    p.x = (p.rtl ? d.tail : d.inset) + pad;
    p.atoms.clear(); p.inks.clear(); p.lines.clear();
    p.inked = 0;

    // One look for all of it is the paragraph's own; else each piece says all of what it looks like.
    const bool one = p.pieces.empty() || (p.pieces.size() == 1 && !(p.pieces[0].run->flags & (WORDS | VIEW)));
    text::Words w = plain(p.text, p.pieces.empty() || !one ? d.base : *p.pieces[0].run);
    if (!one) { w.style.flags = 0; w.style.family.clear(); }
    w.style.cut = 3; // nothing is cut from what is typed
    w.style.reading = p.rtl ? 2 : 1;
    if (d.flags & L_JUSTIFIED) w.style.flags |= text::T_JUSTIFY;
    w.align = d.align == 1 ? 3 : d.align == 2 ? 1 : d.align == 3 ? 5 : 0;
    const Face own = faceOf(d.base);
    float tallest = own.up + own.down;
    if (!one || d.flags & L_RULE) {
        uint32_t at = 0;
        for (const Piece &piece : p.pieces) {
            const Run &r = *piece.run;
            text::Span s;
            s.at = at; s.length = piece.length;
            s.size = r.points(); s.weight = r.weight ? r.weight : 400;
            s.family = r.family;
            s.flags = (r.flags & ITALIC ? uint32_t(text::T_ITALIC) : 0u) | (r.flags & MONO ? uint32_t(text::T_MONO) : 0u);
            const Face face = faceOf(r);
            if (r.says()) {
                Atom a{at, piece.run, {}, {}};
                text::Words words = plain(vein::wide(r.words), r);
                words.lines = 1;
                if (r.flags & (UNDER | LINK)) words.style.under = 1;
                if (r.flags & STRUCK) words.style.through = 1;
                a.words = text::set(words, std::max(p.width - 7, 1.f), -1);
                a.size = {std::min(std::ceil(widthOf(a.words)) + 6, p.width), face.up + face.down};
                s.holds = true;
                s.width = a.size.w; s.height = face.up + face.down; s.base = face.up;
                p.atoms.push_back(std::move(a));
            } else if (r.view() || d.flags & L_RULE) {
                // It stands on the line, and the letters' room below that stays.
                Atom a{at, piece.run, r.view() && sizeOf ? sizeOf(r.atom) : Size{1, 1}, {}};
                s.holds = true;
                s.width = std::max(a.size.w, 1.f); s.base = std::max(a.size.h, own.up); s.height = s.base + own.down;
                if (r.view()) p.atoms.push_back(std::move(a));
            }
            if (s.holds) tallest = std::max(tallest, s.height);
            at += piece.length;
            w.spans.push_back(std::move(s));
        }
    }
    p.page = text::set(w, p.width, -1);
    if (p.page.layout && code) {
        // A tab is four digits wide.
        const text::Page digits = text::set(plain(L"0000", d.base), ENDLESS, -1);
        if (const float tab = widthOf(digits); tab > 0) p.page.layout->SetIncrementalTabStop(tab);
    }
    Com<IDWriteTextLayout3> spaced;
    if (d.spacing > 0 && p.page.layout && SUCCEEDED(p.page.layout.As(&spaced))) {
        const DWRITE_LINE_SPACING s{DWRITE_LINE_SPACING_METHOD_PROPORTIONAL, 1 + d.spacing / std::max(tallest, 1.f), 1, 0, DWRITE_FONT_LINE_GAP_USAGE_DEFAULT};
        spaced->SetLineSpacing(&s);
    }
    p.lines = p.page.lines();
    p.high = 0;
    for (auto &l : p.lines) {
        // A break within a paragraph is no place on its line.
        if (l.to > l.from && l.to == l.end && p.text[l.to - 1] == L'\u2028') l.to--;
        p.high += l.height;
    }
    p.mark = {};
    p.markWide = 0;
    if (!d.mark.empty()) {
        text::Words m = plain(d.mark, d.base);
        m.lines = 1;
        m.style.reading = 1;
        p.mark = text::set(m, ENDLESS, -1);
        p.markWide = widthOf(p.mark);
        if (p.rtl) { m.style.reading = 2; p.mark = text::set(m, std::ceil(p.markWide), -1); }
    }
}
void Story::ready() {
    if (placed) return;
    placed = true;
    float y = 0;
    widestLine = 0;
    for (size_t i = 0; i < all.size(); i++) {
        Para &p = all[i];
        if (!p.set) lay(p);
        // The room above the first paragraph and below the last is in the insets.
        p.outer = y;
        p.top = y + (i ? p.dress->above : 0);
        y = p.top + p.high;
        if (i + 1 < all.size()) y += p.dress->below;
        p.bottom = y;
        widestLine = std::max(widestLine, p.dress->inset + widthOf(p.page) + p.dress->tail);
    }
    high = y;
}
void Story::room(float w) {
    if (w == wide) return;
    wide = w;
    for (Para &p : all) p.set = false;
    placed = false;
}
void Story::resized() {
    if (!sizeOf) return;
    for (Para &p : all) for (const Atom &a : p.atoms) if (a.run->view()) {
        const Size now = sizeOf(a.run->atom);
        if (now.w != a.size.w || now.h != a.size.h) { p.set = placed = false; break; }
    }
}
Size Story::size() { ready(); return {widestLine, high}; }
float Story::natural() {
    ready();
    float most = 0;
    for (Para &p : all) {
        if (p.is(L_SOLID) || !p.page.layout || p.text.empty()) continue;
        IDWriteTextLayout *l = p.page.layout.Get();
        const auto side = l->GetTextAlignment();
        l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        l->SetMaxWidth(ENDLESS);
        most = std::max(most, p.dress->inset + (p.is(L_CODE) ? 10 : 0) + widthOf(p.page));
        l->SetMaxWidth(p.width);
        l->SetTextAlignment(side);
    }
    return std::ceil(most);
}
float Story::widest() {
    ready();
    float most = 0;
    for (const Para &p : all) if (!p.is(L_SOLID)) for (const Atom &a : p.atoms) if (a.run->view()) most = std::max(most, std::ceil(p.dress->inset + a.size.w + p.dress->tail));
    return most;
}

// ---- Where things are

size_t Story::paraAt(float y) {
    ready();
    auto i = std::upper_bound(all.begin(), all.end(), y, [](float y, const Para &p) { return y < p.outer; });
    return i == all.begin() ? 0 : size_t(i - all.begin()) - 1;
}
/// The line of a paragraph a place is on, as `Page::lineOf`, by the lines as they are here.
static size_t lineIn(const Para &p, uint32_t at, bool upper) {
    size_t i = 0;
    while (i + 1 < p.lines.size() && (at > p.lines[i].end || (at == p.lines[i].end && !(upper && p.lines[i].to == p.lines[i].end)))) i++;
    return i;
}
uint32_t Story::hit(Point p, bool *upper) {
    size_t i = paraAt(p.y);
    // The room between two belongs to the nearer one.
    if (i && p.y < all[i].top && all[i].top - p.y > p.y - all[i - 1].top - all[i - 1].high) i--;
    const Para &one = all[i];
    const uint32_t at = one.page.hit({p.x - one.x, p.y - one.top}, upper);
    for (const auto &l : one.lines) if (at == l.end && l.to < l.end && p.y - one.top < l.top + l.height) { if (upper) *upper = false; return one.from + l.to; }
    return one.from + at;
}
int64_t Story::letterAt(Point p) {
    const Para &one = all[paraAt(p.y)];
    if (one.text.empty() || !one.page.layout) return -1;
    BOOL after = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    if (FAILED(one.page.layout->HitTestPoint(p.x - one.x, p.y - one.top, &after, &inside, &m)) || !inside) return -1;
    return m.textPosition < one.text.size() ? int64_t(one.from + m.textPosition) : -1;
}
Rect Story::caret(uint32_t at, bool upper) {
    ready();
    const Para &p = para(at);
    at = std::min(at - p.from, uint32_t(p.text.size()));
    if (p.lines.empty() || !p.page.layout) return {p.x, p.top, 0, p.high};
    const auto &l = p.lines[lineIn(p, at, upper)];
    // The letter before it says how high it is, or the first one of the line; a view as the paragraph does.
    const Run *r = &p.run(at > l.from ? at : at + 1);
    if (r->view()) r = &p.dress->base;
    const Face f = faceOf(*r);
    FLOAT x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS m;
    const bool end = upper && at > l.from && at == l.to;
    p.page.layout->HitTestTextPosition(end ? at - 1 : at, end, &x, &y, &m);
    return {p.x + x, p.top + l.base - f.up - r->rise(), 0, f.up + f.down};
}
Line Story::line(uint32_t at, bool upper) {
    ready();
    const size_t i = paraOf(at);
    const Para &p = all[i];
    if (p.lines.empty()) return {p.from, p.to(), p.to(), p.top, p.high};
    const size_t n = lineIn(p, std::min(at - p.from, uint32_t(p.text.size())), upper);
    const auto &l = p.lines[n];
    Line a{p.from + l.from, p.from + l.to, p.from + l.end, p.top + l.top, l.height};
    if (n + 1 == p.lines.size() && i + 1 < all.size()) a.end = all[i + 1].from;
    return a;
}
std::vector<Rect> Story::rects(uint32_t from, uint32_t to, float top, float bottom) {
    ready();
    std::vector<Rect> some;
    for (size_t i = paraOf(from); i < all.size() && all[i].from < to; i++) {
        const Para &p = all[i];
        if (p.bottom < top || p.outer > bottom) continue;
        for (const auto &l : p.lines) {
            const uint32_t a = std::max(from, p.from + l.from) - p.from, b = std::min(to - p.from, l.to);
            if (a < b) for (const Rect &r : p.page.rects(a, b - a)) some.push_back({p.x + r.x, p.top + l.top, r.w, l.height});
        }
    }
    return some;
}
Rect Story::box(uint32_t from, uint32_t to) {
    if (from < to) if (const auto some = rects(from, to); !some.empty()) {
        Rect r = some[0];
        for (const Rect &o : some) { const float x = std::max(r.x + r.w, o.x + o.w), y = std::max(r.y + r.h, o.y + o.h); r.x = std::min(r.x, o.x); r.y = std::min(r.y, o.y); r.w = x - r.x; r.h = y - r.y; }
        return r;
    }
    const Line l = line(from);
    return {caret(from).x, l.top, 1, l.height};
}
Row Story::row(size_t i) {
    ready();
    const Para &p = all[i];
    const Face f = faceOf(p.dress->base);
    if (p.lines.empty()) return {p.top, p.top + p.high, p.top + f.up};
    const auto &a = p.lines.front(), &z = p.lines.back();
    Row r{p.top + a.base - f.up, p.top + z.base + f.down, p.top + a.base};
    // A view reaches higher than letters do.
    if (!p.atoms.empty()) r.top = std::min(r.top, p.top + a.top);
    return r;
}
static const float BESIDE = 7; // between a marker and its text
Rect Story::taskBox(size_t i) {
    const Row r = row(i);
    const Para &p = all[i];
    const float side = std::round(p.dress->base.size * 0.95f), x = p.dress->inset - BESIDE - side;
    return {p.rtl ? wide - x - side : x, std::round(r.base - faceOf(p.dress->base).cap / 2 - side / 2), side, side};
}
Story::Gap Story::gapAt(float y) {
    size_t a = paraAt(y);
    if (a && y < all[a].top && all[a].top - y > y - all[a - 1].top - all[a - 1].high) a--;
    size_t z = a;
    // A block of code moves whole.
    while (all[a].is(L_CODE) && !all[a].dress->first && a) a--;
    while (all[z].is(L_CODE) && !all[z].dress->last && z + 1 < all.size()) z++;
    const float top = all[a].top, bottom = all[z].top + all[z].high;
    if (y < (top + bottom) / 2) return {all[a].from, top - 3};
    return {z + 1 < all.size() ? int64_t(all[z + 1].from) : -1, bottom + 3};
}
void Story::views(const std::function<void(uint32_t, Point)> &each) {
    ready();
    for (const Para &p : all) for (const Atom &a : p.atoms) {
        if (!a.run->view() || p.lines.empty()) continue;
        FLOAT x = 0, y = 0;
        DWRITE_HIT_TEST_METRICS m{};
        p.page.layout->HitTestTextPosition(a.at, FALSE, &x, &y, &m);
        each(a.run->atom, {p.x + m.left, p.top + p.lines[lineIn(p, a.at, false)].base - a.size.h});
    }
}
}
