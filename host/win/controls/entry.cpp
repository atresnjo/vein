// Typing in a control: the letters, the caret, the selection, input methods, and what the app makes of it.
#include "entry.h"
#include "../drop/clipboard.h"
#include <algorithm>
#include <cmath>

namespace vein::controls {

Entry::Entry(Control &of) : reads(*this), of(of), typing(*this) { Editor::line = true; }
Entry::~Entry() { cancel(blinks); }

void Entry::style(float to, bool enabled) {
    if (size != to) { size = to; scale = 0; }
    if (readOnly == !enabled) return;
    readOnly = !enabled;
    if (readOnly) typing.finish();
    if (active) typing.focus(enabled);
    typing.renewed();
}
text::Page &Entry::page() {
    if (!fresh || scale != textScale()) {
        fresh = true; scale = textScale(); hintSet.clear();
        text::Words w;
        w.text = value(); w.size = size * scale; w.align = 3;
        laid = text::set(w, 100000, -1);
    }
    return laid;
}
/// The top left of the words, in the control's points.
Point Entry::origin() {
    text::Page &p = page();
    const float wide = value().empty() ? 0 : p.used().w, high = p.lines().empty() ? 0 : p.lines()[0].height;
    const float x = of.rtl() && wide < room.w ? room.x + room.w - wide : room.x - scroll;
    return {x, room.y + std::floor((room.h - high) / 2)};
}
void Entry::follow() {
    const float x = page().caret(caret(), upper()).x, wide = value().empty() ? 0 : page().used().w + 1;
    if (x < scroll) scroll = x; else if (x + 1 > scroll + room.w) scroll = x + 1 - room.w;
    scroll = std::clamp(scroll, 0.f, std::max(wide - room.w, 0.f));
}
void Entry::wake() {
    cancel(std::exchange(blinks, 0));
    lit = true;
    of.redraw();
    const UINT ms = GetCaretBlinkTime();
    if (!active || !ms || ms == INFINITE) return;
    // It rests after a while, as Windows' own.
    blinks = every(ms, [this, until = now() + 5000] {
        lit = !lit || now() > until;
        if (now() > until) cancel(std::exchange(blinks, 0));
        of.redraw();
    });
}

// ---- What the app says, and what it hears

void Entry::put(std::string_view s, bool all) {
    typing.finish();
    Editor::write(wide(s));
    const uint32_t end = uint32_t(value().size());
    Editor::select(all ? 0 : end, end);
    fresh = false;
    if (active) follow(); else scroll = 0;
    typing.changed();
    access::wordsChanged(&of);
    wake();
}
void Entry::settle() {
    if (!controlled || composing || value() == given) return;
    Editor::write(given);
    fresh = false;
    if (active) follow(); else scroll = 0;
    typing.changed();
    access::wordsChanged(&of);
    of.redraw();
}
void Entry::give(std::string_view s) { given = wide(s); controlled = true; if (!waiting) settle(); }
void Entry::tell(uint32_t code) {
    const Ref me(&of);
    waiting = busy();
    emit(sends ? sends : of.slot, code, 0, said());
    if (!me) return;
    if (waiting) of.later([this] { waiting = false; settle(); }); else settle();
}
void Entry::edited() {
    fresh = false;
    follow();
    wake();
    typing.changed();
    access::wordsChanged(&of);
    // What was being composed was told before, and the control may have gone with that.
    if (changed && of.live()) changed();
}
void Entry::moved() {
    follow();
    wake();
    typing.changed();
    access::selectionChanged(&of);
}
void Entry::selectAll() { Editor::selectAll(); moved(); }

// ---- Drawing

void Entry::draw(Draw &d) {
    const Palette &p = palette();
    text::Page &t = page();
    const Point o = origin();
    d.dc->PushAxisAlignedClip({room.x - 1, 0, room.x + room.w + 2, of.drawn.h}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (value().empty() && !hint.empty()) {
        if (hintSet != hint || hintWidth != room.w) {
            text::Words w;
            w.text = wide(hint); w.size = size * textScale(); w.lines = 1; w.align = of.rtl() ? 5 : 3;
            hinted = text::set(w, room.w, -1);
            hintSet = hint; hintWidth = room.w;
        }
        hinted.draw(d, {room.x, room.y + std::floor((room.h - hinted.used().h) / 2)}, same(readOnly ? p.off : p.second));
    }
    const text::Page::Chosen c{from(), to(), {}, false, active};
    t.draw(d, o, same(readOnly ? p.off : p.text), active && selects() && !composing ? &c : nullptr);
    if (composing) {
        auto under = [&](uint32_t a, uint32_t b, float thick, bool dots) {
            for (const Rect &r : t.rects(a, b - a)) {
                const float y = o.y + r.y + r.h - thick, end = o.x + r.x + r.w - 1;
                for (float x = o.x + r.x + 1; x < end; x += dots ? 3 : end) fill(d, {x, y, dots ? std::min(1.5f, end - x) : end - x, thick}, 0, p.text);
            }
        };
        if (clauses.empty()) under(markFrom, markTo, 1, true);
        for (const text::Clause &k : clauses) if (k.line != text::Clause::NONE) under(k.at, k.at + k.length, k.bold ? 2 : 1, k.line != text::Clause::SOLID && !k.bold);
    }
    if (active && lit && !selects() && !readOnly) {
        const Rect at = t.caret(caret(), upper());
        DWORD w = 1;
        SystemParametersInfoW(SPI_GETCARETWIDTH, 0, &w, 0);
        fill(d, {std::round((o.x + at.x) * d.scale) / d.scale, o.y + at.y, float(std::max<DWORD>(w, 1)) / d.scale, at.h}, 0, p.text);
    }
    d.dc->PopAxisAlignedClip();
}
void fieldPlate(Draw &d, Rect r, State s, bool focused, Argb accent, Argb filled) {
    const Palette &p = palette();
    const float round = 4;
    fill(d, r, round, filled);
    if (p.plain) { stroke(d, r, round, s == OFF ? p.lineOff : focused ? p.accent : p.line, focused ? 2 : 1); return; }
    stroke(d, r, round, p.edge);
    if (s == OFF) return;
    const float line = focused ? 2 : 1;
    d.dc->PushAxisAlignedClip({r.x, r.y + r.h - line, r.x + r.w, r.y + r.h}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (focused) fill(d, r, round, accent); else stroke(d, r, round, p.line);
    d.dc->PopAxisAlignedClip();
}

// ---- What it hears

void Entry::focus(bool on, Focused how) {
    const bool came = on && !active;
    active = on;
    if (!on) {
        typing.focus(false);
        cancel(std::exchange(blinks, 0));
        // The window alone may have gone to the back.
        if (Window *w = of.window(); !w || w->focused() != &of) { seal(); scroll = 0; }
        of.redraw();
        return;
    }
    if (how == Focused::Next || how == Focused::Previous) Editor::selectAll();
    if (came && !readOnly) typing.focus(true);
    if (how != Focused::Clicked) follow();
    wake();
}
bool Entry::key(const Key &k) {
    if (!k.down) return false;
    // A key that is the text's own ends what is being composed; an input method takes those it wants before.
    if (composing && (k.mods & M_CTRL || k.vk == VK_BACK || k.vk == VK_DELETE || (k.vk >= VK_PRIOR && k.vk <= VK_DOWN))) typing.finish();
    return Editor::key(k);
}
bool Entry::message(UINT msg, WPARAM w, LPARAM, LRESULT &result) {
    std::wstring s;
    if (msg == WM_CHAR) {
        const wchar_t c = wchar_t(w);
        if (IS_HIGH_SURROGATE(c)) { high = c; return true; }
        if (IS_LOW_SURROGATE(c)) { if (!high) return true; s += high; }
        high = 0;
        if (c < ' ' || c == 0x7F) return true;
        s += c;
    } else if (msg == WM_UNICHAR) {
        result = TRUE;
        if (w == UNICODE_NOCHAR) return true;
        if (w >= 0x10000) { s += wchar_t(0xD7C0 + (w >> 10)); s += wchar_t(0xDC00 + (w & 0x3FF)); } else s += wchar_t(w);
    } else { typing.message(msg); return false; }
    if (readOnly) return true;
    typing.finish();
    text::hidePointer();
    if (Editor::type(s)) edited();
    return true;
}
void Entry::down(const Press &p) {
    typing.finish();
    if (p.button == 1) { if (!selects()) Editor::press(local(p.at), 1, false); return; }
    Editor::press(local(p.at), p.clicks, p.mods & M_SHIFT);
}
void Entry::type(const text::Composed &c) {
    const bool was = composing, words = c.length || !c.text.empty();
    if (c.composing && !was) begin();
    composing = c.composing;
    if (words) replace(c.at, c.at + c.length, c.text);
    Editor::select(c.from, c.to);
    markFrom = c.start; markTo = c.start + c.count;
    clauses = c.clauses;
    if (was && !composing) end();
    if (words || was != composing) edited(); else moved();
}
static Rect across(const Node &n, Rect r) {
    const D2D1_MATRIX_3X2_F m = n.toWindow();
    return {r.x * m._11 + r.y * m._21 + m._31, r.x * m._12 + r.y * m._22 + m._32, r.w * m._11, r.h * m._22};
}
Rect Entry::boxOf(uint32_t a, uint32_t b) {
    const auto all = page().rects(a, b - a);
    const Rect r = all.empty() ? page().caret(a) : all[0];
    const Point o = origin();
    return across(of, {r.x + o.x, r.y + o.y, r.w, r.h});
}
Rect Entry::box() { return across(of, of.all()); }
uint32_t Entry::placeOf(Point p) { return page().hit(local(of.local(p))); }

std::vector<Rect> Entry::Reads::rects(access::Range r) {
    const Point o = e.origin();
    std::vector<Rect> all;
    for (Rect q : e.page().rects(r.at, r.length)) {
        const float x = std::max(q.x + o.x, e.room.x), end = std::min(q.x + o.x + q.w, e.room.x + e.room.w);
        if (end > x) all.push_back({x, q.y + o.y, end - x, q.h});
    }
    return all;
}
bool Entry::Reads::select(access::Range r) { e.typing.finish(); e.Editor::select(r.at, r.end()); e.moved(); return true; }
bool Entry::Reads::write(access::Range r, std::wstring_view s) {
    if (e.readOnly) return false;
    e.typing.finish();
    if (!e.replace(r.at, r.end(), s)) return false;
    e.edited();
    return true;
}

bool Entry::can(text::Act a) const {
    switch (a) {
        case text::Act::Undo: return canUndo();
        case text::Act::Redo: return canRedo();
        case text::Act::Cut: case text::Act::Delete: return selects() && !readOnly;
        case text::Act::Copy: return selects();
        case text::Act::Paste: return !readOnly && board::hasText();
        case text::Act::SelectAll: return !value().empty();
    }
    return false;
}
void Entry::act(text::Act a) {
    typing.finish();
    switch (a) {
        case text::Act::Undo: undo(); break;
        case text::Act::Redo: redo(); break;
        case text::Act::Cut: cut(); break;
        case text::Act::Copy: copy(); break;
        case text::Act::Paste: paste(); break;
        case text::Act::Delete: if (selects() && replace(from(), to(), {}, ERASING)) edited(); break;
        case text::Act::SelectAll: selectAll(); break;
    }
}
bool Entry::insert(std::wstring_view s, const Point *at) {
    if (readOnly) return false;
    typing.finish();
    if (at) { const uint32_t place = page().hit(local(*at)); Editor::select(place, place); }
    const uint32_t start = from();
    if (!replace(start, to(), s)) return false;
    if (at) Editor::select(start, caret());
    edited();
    return true;
}
Point Entry::below() { const Rect c = page().caret(caret()); const Point o = origin(); return {std::clamp(o.x + c.x, room.x, room.x + room.w), o.y + c.y + c.h}; }
}
