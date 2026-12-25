// What keys and the pointer do to a text, and where its characters, words and paragraphs are.
#include "edit.h"
#include "../drop/clipboard.h"
#include <icu.h>
#include <algorithm>
#include <cmath>
#pragma comment(lib, "icu.lib")
#pragma comment(lib, "user32.lib")

namespace vein::text {

// ---- Characters, words and paragraphs

namespace bounds {
static bool breaks(wchar_t c) { return (c >= 0x0A && c <= 0x0D) || c == 0x85 || c == 0x2028 || c == 0x2029; }
uint32_t breakAt(std::wstring_view s, uint32_t at) {
    if (at >= s.size() || !breaks(s[at])) return 0;
    return s[at] == '\r' && at + 1 < s.size() && s[at + 1] == '\n' ? 2 : 1;
}
static uint32_t breakBefore(std::wstring_view s, uint32_t at) {
    if (!at || !breaks(s[at - 1])) return 0;
    return at > 1 && s[at - 1] == '\n' && s[at - 2] == '\r' ? 2 : 1;
}
uint32_t whole(std::wstring_view s, uint32_t at) {
    at = std::min(at, uint32_t(s.size()));
    return at && at < s.size() && IS_LOW_SURROGATE(s[at]) && IS_HIGH_SURROGATE(s[at - 1]) ? at - 1 : at;
}
std::pair<uint32_t, uint32_t> paragraph(std::wstring_view s, uint32_t at) {
    const uint32_t n = uint32_t(s.size());
    at = std::min(at, n);
    if (at && at < n && s[at - 1] == '\r' && s[at] == '\n') at--;
    uint32_t a = at, b = at;
    while (a && !breaks(s[a - 1])) a--;
    while (b < n && !breaks(s[b])) b++;
    return {a, b};
}
/// An iterator over the paragraph around a place, or over what of a long one is near enough.
struct Around {
    uint32_t a, b;
    UBreakIterator *it;
    std::wstring_view s;
    Around(std::wstring_view all, uint32_t at, UBreakIteratorType type) : s(all) {
        const uint32_t REACH = 2048;
        std::tie(a, b) = paragraph(s, at);
        if (at - a > REACH) for (a = whole(s, at - REACH); a + 1024 < at && !iswspace(s[a]); a++) {}
        if (b - at > REACH) b = whole(s, at + REACH);
        static UBreakIterator *all_[2];
        UBreakIterator *&one = all_[type == UBRK_WORD];
        UErrorCode e = U_ZERO_ERROR;
        if (!one) one = ubrk_open(type, nullptr, nullptr, 0, &e);
        if (one) ubrk_setText(one, reinterpret_cast<const UChar *>(s.data() + a), int32_t(b - a), &e);
        it = U_SUCCESS(e) ? one : nullptr;
    }
    uint32_t after(uint32_t at) const {
        if (at >= b) return b;
        const int32_t i = it ? ubrk_following(it, int32_t(at - a)) : -1;
        return i < 0 ? it ? b : std::min(at + 1, b) : a + uint32_t(i);
    }
    uint32_t before(uint32_t at) const {
        if (at <= a) return a;
        const int32_t i = it ? ubrk_preceding(it, int32_t(at - a)) : -1;
        return i < 0 ? it ? a : at - 1 : a + uint32_t(i);
    }
    enum Kind { SPACE, WORD, OTHER };
    Kind kind(uint32_t at) const {
        if (at < b && iswspace(s[at])) return SPACE;
        after(at);
        return it && ubrk_getRuleStatus(it) >= UBRK_WORD_NONE_LIMIT ? WORD : OTHER;
    }
};
uint32_t next(std::wstring_view s, uint32_t at) {
    if (at >= s.size()) return uint32_t(s.size());
    if (uint32_t n = breakAt(s, at)) return at + n;
    return Around(s, at, UBRK_CHARACTER).after(at);
}
uint32_t prev(std::wstring_view s, uint32_t at) {
    at = std::min(at, uint32_t(s.size()));
    if (!at) return 0;
    if (uint32_t n = breakBefore(s, at)) return at - n;
    return Around(s, at, UBRK_CHARACTER).before(at);
}
uint32_t back(std::wstring_view s, uint32_t at) {
    at = std::min(at, uint32_t(s.size()));
    if (!at) return 0;
    const uint32_t a = prev(s, at);
    if (breakBefore(s, at)) return a;
    for (uint32_t i = a; i < at; i++) {
        const wchar_t c = s[i];
        // Emoji and flags are pairs from D83C on; joiners, the emoji form and the frame of a key belong to them.
        if ((c >= 0xD83C && c <= 0xD83E) || c == 0x200D || c == 0xFE0F || c == 0x20E3) return a;
    }
    return std::max(a, whole(s, at - 1));
}
uint32_t nextWord(std::wstring_view s, uint32_t at) {
    if (at >= s.size()) return uint32_t(s.size());
    if (uint32_t n = breakAt(s, at)) return at + n;
    Around w(s, at, UBRK_WORD);
    const auto kind = w.kind(at);
    if (kind != Around::SPACE) at = w.after(at);
    if (kind == Around::OTHER) while (at < w.b && w.kind(at) == Around::OTHER) at = w.after(at);
    while (at < w.b && iswspace(s[at])) at++;
    return at;
}
uint32_t prevWord(std::wstring_view s, uint32_t at) {
    at = std::min(at, uint32_t(s.size()));
    if (!at) return 0;
    if (uint32_t n = breakBefore(s, at)) return at - n;
    Around w(s, at, UBRK_WORD);
    while (at > w.a && iswspace(s[at - 1])) at--;
    if (at == w.a) return at;
    at = w.before(at);
    if (w.kind(at) == Around::OTHER) while (at > w.a) {
        const uint32_t more = w.before(at);
        if (w.kind(more) != Around::OTHER) break;
        at = more;
    }
    return at;
}
std::pair<uint32_t, uint32_t> word(std::wstring_view s, uint32_t at, bool spaces) {
    at = std::min(at, uint32_t(s.size()));
    Around w(s, at, UBRK_WORD);
    if (w.a == w.b) return {w.a, w.a};
    if (at >= w.b) at = whole(s, w.b - 1);
    uint32_t a = at, b;
    if (iswspace(s[at])) {
        while (a > w.a && iswspace(s[a - 1])) a--;
        for (b = at; b < w.b && iswspace(s[b]);) b++;
        return {a, b};
    }
    if (!w.it || !ubrk_isBoundary(w.it, int32_t(at - w.a))) a = w.before(at);
    b = w.after(a);
    if (spaces) while (b < w.b && iswspace(s[b])) b++;
    return {a, b};
}
}

uint32_t scalars(std::wstring_view s) {
    uint32_t n = 0;
    for (size_t i = 0; i < s.size(); i++) if (!(i && IS_LOW_SURROGATE(s[i]) && IS_HIGH_SURROGATE(s[i - 1]))) n++;
    return n;
}
static uint32_t bytesOf(std::wstring_view s, uint32_t at) {
    const wchar_t c = s[at];
    if (IS_HIGH_SURROGATE(c) && at + 1 < s.size() && IS_LOW_SURROGATE(s[at + 1])) return 4;
    return c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
}
uint32_t bytesBefore(std::wstring_view s, uint32_t at) {
    at = bounds::whole(s, at);
    uint32_t n = 0;
    for (uint32_t i = 0; i < at; i++) { const uint32_t b = bytesOf(s, i); n += b; if (b == 4) i++; }
    return n;
}
uint32_t unitsBefore(std::wstring_view s, uint32_t bytes) {
    uint32_t i = 0;
    for (uint32_t n = 0; i < s.size();) { const uint32_t b = bytesOf(s, i); if ((n += b) > bytes) break; i += b == 4 ? 2 : 1; }
    return i;
}

Change difference(std::wstring_view was, std::wstring_view now, uint32_t caret) {
    const size_t a = was.size(), b = now.size(), behind = a - std::min<size_t>(caret, a);
    size_t tail = 0, head = 0;
    while (tail < behind && tail < b && was[a - 1 - tail] == now[b - 1 - tail]) tail++;
    while (head < a - tail && head < b - tail && was[head] == now[head]) head++;
    // Never between the halves of a character.
    if (tail && IS_LOW_SURROGATE(was[a - tail])) tail--;
    if (head && IS_HIGH_SURROGATE(was[head - 1])) head--;
    return {uint32_t(head), uint32_t(a - tail - head), std::wstring(now.substr(head, b - tail - head))};
}
uint32_t shifted(uint32_t at, const Change &c) {
    const uint32_t n = uint32_t(c.with.size());
    return at >= c.at + c.length ? at - c.length + n : std::min(at, c.at + n);
}

// ---- Editing

static const size_t STEPS = 1000;

void Editor::select(uint32_t a, uint32_t c, bool upper) {
    a = bounds::whole(text, a);
    c = bounds::whole(text, c);
    if (a != held || c != tip) joins = false;
    held = a; tip = c; above = upper;
    goal = -1;
}
void Editor::put(uint32_t at, uint32_t length, std::wstring_view with) { text.replace(at, length, with); above = false; goal = -1; }
void Editor::write(std::wstring_view s) {
    const Change c = difference(text, s, to());
    if (!c.length && c.with.empty()) return;
    const uint32_t a = shifted(held, c), b = shifted(tip, c);
    put(c.at, c.length, c.with);
    held = bounds::whole(text, a); tip = bounds::whole(text, b);
    // Undoing past a value the app wrote would only bring it back.
    undone.clear(); redone.clear();
    joins = false;
}
std::wstring Editor::fitting(std::wstring_view given, uint32_t a, uint32_t b) const {
    std::wstring s;
    s.reserve(given.size());
    for (uint32_t i = 0; i < given.size(); i++) {
        const uint32_t n = bounds::breakAt(given, i);
        if (n && (line || given[i] == '\r')) { s += line ? L' ' : L'\n'; i += n - 1; } else if (given[i]) s += given[i];
    }
    if (!longest || grouped) return s;
    const uint32_t kept = scalars(text) - scalars(std::wstring_view(text).substr(a, b - a)), room = longest > kept ? longest - kept : 0;
    if (scalars(s) <= room) return s;
    uint32_t stop = 0, used = 0;
    while (stop < s.size()) {
        const uint32_t to = bounds::next(s, stop);
        used += scalars(std::wstring_view(s).substr(stop, to - stop));
        if (used > room) break;
        stop = to;
    }
    s.resize(stop);
    return s;
}
bool Editor::replace(uint32_t a, uint32_t b, std::wstring_view with, Kind kind) {
    if (readOnly) return false;
    if (a > b) std::swap(a, b);
    a = bounds::whole(text, a);
    b = std::min(b, uint32_t(text.size()));
    std::wstring s = fitting(with, a, b);
    if (a == b && s.empty()) return false;
    if (!grouped) keep({a, text.substr(a, b - a), s, held, tip, kind});
    put(a, b - a, s);
    held = tip = a + uint32_t(s.size());
    return true;
}
void Editor::keep(Step s) {
    redone.clear();
    if (joins && !undone.empty()) {
        Step &l = undone.back();
        if (s.kind == TYPING && l.kind == TYPING && s.was.empty() && s.at == l.at + l.now.size() && !s.now.empty() && !bounds::breakAt(s.now, 0)
            && !(!l.now.empty() && iswspace(l.now.back()) && !iswspace(s.now[0]))) { l.now += s.now; return; }
        if (s.kind == ERASING && l.kind == ERASING && s.now.empty()) {
            if (s.at + s.was.size() == l.at) { l.at = s.at; l.was = s.was + l.was; return; }
            if (s.at == l.at) { l.was += s.was; return; }
        }
    }
    joins = s.kind != OTHER;
    undone.push_back(std::move(s));
    if (undone.size() > STEPS) undone.erase(undone.begin(), undone.begin() + STEPS / 10);
}
void Editor::begin() {
    if (std::exchange(grouped, true)) return;
    before = text; beforeAnchor = held; beforeCaret = tip;
}
void Editor::end() {
    if (!std::exchange(grouped, false)) return;
    Change c = difference(before, text, uint32_t(before.size()));
    if (c.length || !c.with.empty()) keep({c.at, before.substr(c.at, c.length), std::move(c.with), beforeAnchor, beforeCaret, OTHER});
    before.clear();
    joins = false;
}
void Editor::undo() {
    if (!canUndo() || grouped) return;
    Step s = std::move(undone.back());
    undone.pop_back();
    put(s.at, uint32_t(s.now.size()), s.was);
    held = s.anchor; tip = s.caret;
    redone.push_back(std::move(s));
    joins = false;
    edited();
}
void Editor::redo() {
    if (!canRedo() || grouped) return;
    Step s = std::move(redone.back());
    redone.pop_back();
    put(s.at, uint32_t(s.was.size()), s.now);
    held = tip = s.at + uint32_t(s.now.size());
    undone.push_back(std::move(s));
    joins = false;
    edited();
}

// ---- The clipboard

bool Editor::copy() { return !secret && selects() && board::copy(narrow(selected())); }
bool Editor::cut() {
    if (readOnly || !copy()) return false;
    return erase(from(), to());
}
bool Editor::paste() {
    if (readOnly) return false;
    if (pasteOther()) return true;
    auto s = board::text();
    if (!s || !replace(from(), to(), wide(*s))) return false;
    edited();
    return true;
}
bool Editor::erase(uint32_t a, uint32_t b) {
    if (!replace(a, b, {}, ERASING)) return false;
    edited();
    return true;
}

// ---- Keys

void Editor::move(uint32_t to, bool extend, bool upper) {
    if (!extend) held = to;
    tip = to; above = upper;
    joins = false; goal = -1;
    moved();
}
void Editor::vertical(int lines, float by, bool extend) {
    const Line l = lineAt(tip, above);
    const Rect c = caretAt(tip, above);
    const float x = goal >= 0 ? goal : c.x;
    Point p{x, c.y + c.h / 2 + by};
    if (lines) {
        uint32_t at;
        bool up = false;
        if (lines > 0) {
            const uint32_t n = bounds::breakAt(text, l.to);
            if (l.to >= text.size()) { if (extend) move(uint32_t(text.size()), true); return; }
            at = l.to + n;
        } else {
            if (!l.from) { if (extend) move(0, true); return; }
            const uint32_t n = bounds::breakBefore(text, l.from);
            at = l.from - n;
            up = !n;
        }
        const Rect to = caretAt(at, up);
        p.y = to.y + to.h / 2;
    }
    bool upper = false;
    const uint32_t to = placeAt(p, upper);
    move(to, extend, upper);
    goal = x;
}
bool Editor::key(const Key &k) {
    const bool shift = k.mods & M_SHIFT, ctrl = k.mods & M_CTRL, alt = k.mods & M_ALT;
    const uint32_t size = uint32_t(text.size());
    if (!k.down || k.mods & M_WIN || (ctrl && alt)) return false;
    if (alt) {
        if (k.vk != VK_BACK) return false;
        if (shift) redo(); else undo();
        return true;
    }
    switch (k.vk) {
        case VK_LEFT: case VK_RIGHT: {
            const bool on = (k.vk == VK_RIGHT) != runsBack(tip);
            if (!shift && !ctrl && selects()) move(on ? to() : from(), false);
            else if (ctrl && secret) move(on ? size : 0, shift);
            else if (ctrl) move(on ? bounds::nextWord(text, tip) : bounds::prevWord(text, tip), shift);
            else move(on ? bounds::next(text, tip) : bounds::prev(text, tip), shift);
            return true;
        }
        case VK_HOME: move(ctrl ? 0 : lineAt(tip, above).from, shift); return true;
        case VK_END: {
            const uint32_t to = ctrl ? size : lineAt(tip, above).to;
            move(to, shift, !ctrl && to < size && !bounds::breakAt(text, to));
            return true;
        }
        case VK_UP: case VK_DOWN:
            if (line) return false;
            if (!ctrl) { vertical(k.vk == VK_UP ? -1 : 1, 0, shift); return true; }
            if (auto [a, b] = bounds::paragraph(text, tip); k.vk == VK_UP) move(tip > a || !a ? a : bounds::paragraph(text, a - bounds::breakBefore(text, a)).first, shift);
            else move(b + bounds::breakAt(text, b), shift);
            return true;
        case VK_PRIOR: case VK_NEXT: {
            if (line || ctrl) return false;
            const float page = std::max(shows() - caretAt(tip, above).h, 2.f);
            vertical(0, k.vk == VK_PRIOR ? -page : page, shift);
            return true;
        }
        case VK_BACK:
            if (readOnly) return false;
            if (selects()) erase(from(), to()); else erase(!ctrl ? bounds::back(text, tip) : secret ? 0 : bounds::prevWord(text, tip), tip);
            return true;
        case VK_DELETE:
            if (readOnly) return false;
            if (shift && !ctrl) cut();
            else if (selects()) erase(from(), to());
            else erase(tip, !ctrl ? bounds::next(text, tip) : secret ? size : bounds::nextWord(text, tip));
            return true;
        case VK_INSERT:
            if (ctrl == shift) return false;
            if (ctrl) copy(); else paste();
            return true;
    }
    if (!ctrl) return false;
    if (k.vk == 'V') { paste(); return true; }
    if (k.vk == 'Z') { if (shift) redo(); else undo(); return true; }
    if (shift) return false;
    switch (k.vk) {
        case 'A': selectAll(); joins = false; moved(); return true;
        case 'C': copy(); return true;
        case 'X': cut(); return true;
        case 'Y': redo(); return true;
    }
    return false;
}

// ---- The pointer

void Editor::press(Point p, uint32_t clicks, bool extend) {
    bool up = false;
    uint32_t at = placeAt(p, up);
    joins = false; goal = -1;
    unit = clicks ? (clicks - 1) % 3 + 1 : 1;
    if (unit == 1 || extend) {
        if (!extend) held = at;
        tip = at; above = up;
        unit = 1;
        first = last = held;
    } else {
        // The letter under the pointer, not the gap nearest to it.
        if (at && (up || (caretAt(at, up).x > p.x) != runsBack(at))) at = bounds::prev(text, at);
        std::tie(first, last) = secret || (line && unit == 3) ? std::pair{0u, uint32_t(text.size())} : unit == 2 ? bounds::word(text, at) : bounds::paragraph(text, at);
        if (unit == 3 && !line) last += bounds::breakAt(text, last);
        held = first; tip = last; above = false;
    }
    moved();
}
void Editor::drag(Point p) {
    bool up = false;
    const uint32_t at = placeAt(p, up), a = held, b = tip;
    if (unit == 1) { tip = at; above = up; }
    else if (!secret) {
        auto [from, to] = unit == 2 ? bounds::word(text, at) : bounds::paragraph(text, at);
        if (unit == 3) to += bounds::breakAt(text, to);
        if (at < first) { held = last; tip = from; } else { held = first; tip = at > last ? to : last; }
        above = false;
    }
    if (held != a || tip != b) moved();
}
}
