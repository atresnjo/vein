// The code editor (component `code`, facets 540 to 543). Blood has the text, the carets and all that is done with them
// (base/code_editor.blood); here is the view: what is typed, composed, pressed, dropped and scrolled is told to Blood, and
// what it answers is shown. The rows are sheet.h.
#include "sheet.h"
#include "../access/access.h"
#include "../drop/drag.h"
#include "../text/field.h"
#include <InputScope.h>
#include <cmath>

namespace vein::code {

/// What is told of an editor.
enum : uint32_t { TOLD_SEEN = 6400, TOLD_FONT, TOLD_COMMAND, TOLD_TYPED, TOLD_COMPOSED, TOLD_COMMIT, TOLD_PRESS, TOLD_SELECT, TOLD_PASTE, TOLD_HOVER, TOLD_MORE, TOLD_GOT, TOLD_LOST, TOLD_FACES };
enum : uint32_t { PRESS_DOWN, PRESS_MOVED, PRESS_UP, PRESS_MENU, PRESS_TAP, PRESS_SELECTED };
enum : uint32_t { HOVER_REST, HOVER_MOVED, HOVER_LEFT };
/// Commands by their place in `CODE_COMMANDS` of base/code_keys.blood.
enum : uint32_t { DOES_SELECT_ALL = 17, DOES_SINGLE = 25, DOES_BACKSPACE = 31, DOES_DELETE = 32, DOES_UNDO = 57, DOES_REDO = 58, DOES_COPY = 59, DOES_CUT = 60, DOES_COMPLETE = 71 };

static Ref pointed; // the editor the pointer is over
static uint32_t keysOf(uint32_t mods) { return (mods & M_SHIFT ? 1 : 0) | (mods & M_ALT ? 4 : 0) | (mods & M_CTRL ? 8 : 0); }

class CodeNode final : public Node, public text::Acts, public access::Speaks {
    static constexpr float BAR = 12;
public:
    CodeNode() : in(*this), reads(*this), typing(in) {}
    ~CodeNode() override {
        for (Timer t : {blinking, pulling, resting, fading}) vein::cancel(t);
        stopFrames(gliding);
        if (caretOf) DestroyCaret();
    }

    // ---- What Blood says

    void args(Reader r) override {
        if (!std::exchange(takes, true)) drag::takes(this, {[](Node &n, const drag::Over &o) { return static_cast<CodeNode &>(n).dragged(o); },
                                                            [](Node &n) { static_cast<CodeNode &>(n).dropAt({}); },
                                                            [](Node &n, const drag::Over &o) { return static_cast<CodeNode &>(n).dropped(o); }});
        sheet.take(r);
        soon();
    }
    void facet(uint32_t id, Reader r) {
        if (id == 543) { chords(r); return; }
        if (id != 542 && !r.has()) return;
        if (id == 540) sheet.mirror(r); else if (id == 541) sheet.look(r); else sheet.more(r);
        soon();
    }
    void setFrame(Rect r, bool animate) override {
        const bool same = r.w == frame.w && r.h == frame.h;
        Node::setFrame(r, animate);
        if (!same) soon();
    }

    // ---- What the core asks

    bool focusable() override { return true; }
    bool types() override { return !readOnly(); }
    /// A press on a fold only folds, and one on a bar only scrolls.
    bool focuses(Point p) override { return held ? !folding && held != BARS : sheet.place(p, true).part != ON_FOLDS; }
    uint32_t rolls() override { const auto [x, y] = ways(); return (x ? 1 : 0) | (y ? 2 : 0); }
    /// Where a finger that rests selects.
    uint32_t cursor(Point p) override { return overBar(p) || sheet.place(p, true).part != ON_TEXT ? 0 : 2; }
    HCURSOR systemCursor(Point p) override {
        if (overBar(p)) return LoadCursorW(nullptr, IDC_ARROW);
        const uint32_t part = sheet.place(p, true).part;
        return part == ON_TEXT ? nullptr : LoadCursorW(nullptr, part == ON_FOLDS ? IDC_HAND : IDC_ARROW);
    }
    void draw(Draw &d) override;
    void focus(bool on, Focused how) override;
    bool key(const Key &k) override;
    bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result) override;
    bool press(const Press &p) override;
    void gone() override { typing.focus(false); }

    // ---- Menus and other parts

    bool can(text::Act a) override {
        const bool has = sheet.now.anchor != sheet.now.head, edits = !readOnly();
        switch (a) {
            case text::Act::Undo: return edits && sheet.now.flags & CAN_UNDO;
            case text::Act::Redo: return edits && sheet.now.flags & CAN_REDO;
            // Without a selection these are for the whole line.
            case text::Act::Cut: return edits && sheet.text.size();
            case text::Act::Copy: case text::Act::SelectAll: return sheet.text.size();
            case text::Act::Paste: return edits && board::hasText();
            case text::Act::Delete: return edits && has;
        }
        return false;
    }
    void act(text::Act a) override {
        const Ref me(this);
        typing.finish();
        if (me.get() != this) return;
        switch (a) {
            case text::Act::Undo: run(DOES_UNDO); break;
            case text::Act::Redo: run(DOES_REDO); break;
            case text::Act::Cut: run(DOES_CUT); break;
            case text::Act::Copy: run(DOES_COPY); break;
            case text::Act::Paste: paste(board::text().value_or("")); break;
            case text::Act::Delete: run(DOES_DELETE); break;
            case text::Act::SelectAll: run(DOES_SELECT_ALL); break;
        }
    }
    bool insert(std::wstring_view s, const Point *at) override {
        if (readOnly()) return false;
        const Ref me(this);
        typing.finish();
        if (me.get() == this) { if (at) putAt(sheet.place(*at, false).at, narrow(s)); else paste(narrow(s)); }
        return true;
    }

    // ---- For assistive technology

    void axAbout(uint32_t, access::About &a) override {
        a.role = access::R_FIELD;
        // What can be edited is asked for piece by piece.
        if (readOnly() && sheet.text.size() < 65536) a.value = sheet.text.all();
        if (a.name.empty()) a.name = narrow(sheet.asks()); else a.hint = narrow(sheet.asks());
    }
    access::Words *axWords() override { return &reads; }

    /// Ctrl went down or up: what is under the pointer may be a link now.
    void turned() { if (!held) hover(HOVER_MOVED); }

private:
    bool readOnly() const { return sheet.now.flags & READ_ONLY; }

    // ---- Telling Blood

    /// False when the editor is gone after it.
    bool tell(uint32_t code, float b = 0, std::string_view body = {}) {
        if (!slot || at(slot) != this) return false;
        const Ref me(this);
        emit(slot, code, b, body);
        return me.get() == this;
    }
    bool run(uint32_t does, bool grow = false) { Bytes b; b.u32(grow); return tell(TOLD_COMMAND, float(does), b); }
    bool type(std::string_view s, uint32_t from = NOWHERE, uint32_t to = NOWHERE) { Bytes b; b.u32(from); b.u32(to); b.str(s); return tell(TOLD_TYPED, 0, b); }
    bool paste(std::string_view s) { if (s.empty()) return true; Bytes b; b.str(s); return tell(TOLD_PASTE, 0, b); }
    bool select(uint32_t anchor, uint32_t head) {
        if (anchor == sheet.now.anchor && head == sheet.now.head && sheet.carets.size() <= 1) return true;
        Bytes b; b.u32(anchor); b.u32(head);
        return tell(TOLD_SELECT, 0, b);
    }
    bool tellPress(uint32_t phase, Point p, uint32_t clicks, uint32_t mods) {
        Placed at = sheet.place(p, true);
        // Once it goes on, a press that left the text for the numbers still selects by letters.
        if (phase == PRESS_MOVED && at.part != ON_TEXT) { const Placed in = sheet.place({std::max(p.x, sheet.now.gutter + sheet.now.pad), p.y}, false); at.at = in.at; at.over = in.over; }
        Bytes b;
        b.u32(phase); b.u32(at.at); b.u32(at.over); b.u32(std::max(clicks, 1u)); b.u32(keysOf(mods));
        b.f32(p.x - sheet.textLeft()); b.f32(float(p.y + sheet.scroll.y - sheet.now.pad));
        b.u32(at.part);
        return tell(TOLD_PRESS, 0, b);
    }
    bool hover(uint32_t what) {
        const Placed at = what == HOVER_LEFT ? Placed{} : sheet.place(pointer, false);
        const bool inText = pointer.x >= sheet.now.gutter && !overIt;
        Bytes b; b.u32(at.at); b.u32(at.over && inText ? what : uint32_t(HOVER_LEFT)); b.u32(what == HOVER_LEFT ? 0 : keysOf(mods()));
        return tell(TOLD_HOVER, 0, b);
    }
    bool unhover() {
        vein::cancel(resting); resting = 0;
        return std::exchange(hovering, false) ? hover(HOVER_LEFT) : true;
    }
    static void advances(Bytes &b, const Face &f) { for (const float a : f.advances) b.f32(a); }
    /// What shows, when that matters to it, and what it does not know of the fonts and the text yet.
    void tellSeen() {
        Sheet &s = sheet;
        if (s.waits() || !slot) return;
        if (std::exchange(s.got, false)) { Bytes b; b.u32(s.version()); if (!tell(TOLD_GOT, 0, b)) return; }
        if (std::exchange(s.lost, false) && !tell(TOLD_LOST)) return;
        if (std::exchange(s.sized, false)) {
            const Face &f = *s.face();
            Bytes b;
            advances(b, f);
            b.f32(std::max(std::round(f.size * 1.5f), std::ceil(f.ascent + f.descent)));
            if (!tell(TOLD_FONT, 0, b)) return;
        }
        if (std::exchange(s.measured, false)) {
            Bytes b;
            b.u32(s.turn());
            for (size_t i = 1; i < s.fonts().size(); i++) advances(b, s.fonts()[i]);
            if (!tell(TOLD_FACES, 0, b)) return;
        }
        if (s.view.w > 0 && s.view.h > 0) {
            const Rect seen{float(s.scroll.x), float(s.scroll.y), s.view.w, s.view.h};
            const double pad = s.now.pad, above = s.scroll.y - pad - s.from, below = s.to + pad - (s.scroll.y + s.view.h), few = s.view.h / 4;
            const bool out = (above < few && s.from > 0) || (below < few && s.to + pad * 2 < s.now.height - s.now.row && s.to > 0);
            const bool moved = !s.told || seen.x != s.told->x || seen.y != s.told->y;
            if (!s.told || seen.w != s.told->w || seen.h != s.told->h || (moved && (out || s.now.flags & TELLS_SCROLL || std::abs(seen.y - s.told->y) > few))) {
                s.told = seen;
                Bytes b; b.f32(seen.x); b.f32(seen.y); b.f32(seen.w); b.f32(seen.h);
                if (!tell(TOLD_SEEN, 0, b)) return;
            }
        }
        if (s.now.flags & HAS_MORE && !std::exchange(s.asked, true)) post([me = Ref(this)] { if (auto *n = static_cast<CodeNode *>(me.get())) n->tell(TOLD_MORE); });
    }

    // ---- What came

    void soon() {
        if (std::exchange(due, true)) return;
        afterCommit([me = Ref(this)] { if (auto *n = static_cast<CodeNode *>(me.get())) { n->due = false; n->settle(); } });
    }
    void settle() {
        const Ref me(this);
        sheet.view = {frame.w, frame.h};
        const bool changed = sheet.settle();
        const Far was = sheet.scroll;
        sheet.scroll = snapped(sheet.held(was));
        if (const auto to = sheet.wants()) { stopGliding(); sheet.scroll = snapped(*to); }
        const bool moved = sheet.scroll.x != was.x || sheet.scroll.y != was.y;
        if (moved) seen();
        const bool composes = sheet.now.composes(), dropped = std::exchange(composed_, composes) && !composes;
        if (!composes) sheet.marks.clear();
        // Blood ended it by itself: the input method has to begin anew.
        if (dropped && !inType) { inType = ignores = true; typing.finish(); inType = ignores = false; if (me.get() != this) return; }
        if (std::exchange(locked, readOnly()) != readOnly()) { if (active) typing.focus(!locked); typing.renewed(); if (me.get() != this) return; }
        if (changed && !inType) typing.changed();
        typing.placed();
        if (sheet.version() != saidRev) { saidRev = sheet.version(); access::wordsChanged(this); }
        if (sheet.now.anchor != saidAnchor || sheet.now.head != saidHead) { saidAnchor = sheet.now.anchor; saidHead = sheet.now.head; access::selectionChanged(this); }
        if (changed) wake();
        redraw();
        if (moved && !unhover()) return;
        tellSeen(); // may bring the next batch
    }

    // ---- Scrolling

    Far snapped(Far p) const {
        const Window *w = window();
        const double k = w ? w->scale() : 1;
        return sheet.held({std::round(p.x * k) / k, std::round(p.y * k) / k});
    }
    std::pair<bool, bool> ways() const { const Size s = sheet.size(); return {sheet.now.width > 0 && s.w > frame.w + 0.5f, s.h > frame.h + 0.5f}; }
    bool moveTo(Far p) {
        p = snapped(p);
        if (p.x == sheet.scroll.x && p.y == sheet.scroll.y) return true;
        sheet.scroll = p;
        seen();
        redraw();
        typing.placed();
        if (!unhover()) return false;
        const Ref me(this);
        tellSeen();
        return me.get() == this;
    }
    void stopGliding() { stopFrames(gliding); gliding = 0; }
    void glideTo(Far p) {
        p = sheet.held(p);
        if (reduceMotion()) { stopGliding(); moveTo(p); return; }
        glideFrom = sheet.scroll; goal = p; began = now();
        if (gliding) return;
        gliding = frames([me = Ref(this)](double ms) {
            auto *n = static_cast<CodeNode *>(me.get());
            if (!n) return false;
            const double t = std::clamp((ms - n->began) / 200, 0., 1.), k = 1 - std::pow(1 - t, 3);
            const Ticket mine = n->gliding;
            if (!n->moveTo({n->glideFrom.x + (n->goal.x - n->glideFrom.x) * k, n->glideFrom.y + (n->goal.y - n->glideFrom.y) * k})) return false;
            if (t < 1 || n->gliding != mine) return n->gliding == mine;
            n->gliding = 0;
            return false;
        });
    }
    bool wheeled(const Press &p) {
        const auto [x, y] = ways();
        const bool across = std::abs(p.delta.x) > std::abs(p.delta.y);
        if (p.mods & M_CTRL || !(across ? x : y)) return false;
        const int raw = p.wheel[across ? 0 : 1];
        const bool precise = p.hand || raw % WHEEL_DELTA != 0 || now() < touchUntil;
        if (precise && !p.hand) touchUntil = now() + 150;
        const Far base = gliding && !precise ? goal : sheet.scroll;
        const Far to{base.x - (across ? p.delta.x : 0), base.y - (across ? 0 : p.delta.y)};
        if (precise) { stopGliding(); moveTo(to); } else glideTo(to);
        return true;
    }
    struct Bar { Rect track, thumb; double most; };
    std::optional<Bar> bar(int which) const {
        const auto [x, y] = ways();
        const bool below = which == 1;
        if (!(below ? x : y)) return {};
        const Frame &f = sheet.now;
        const Size all = sheet.size();
        const float start = below ? f.left : f.top, length = (below ? frame.w - f.right : frame.h - f.bottom) - start - (x && y ? BAR : 0);
        if (length < 24) return {};
        const float shown = below ? frame.w : frame.h, whole = below ? all.w : all.h, span = std::max(length * shown / whole, 24.f);
        const double most = whole - shown;
        const float a = start + float((length - span) * ((below ? sheet.scroll.x : sheet.scroll.y) / most));
        const float side = below ? frame.h - f.bottom - BAR : frame.w - f.right - BAR;
        return below ? Bar{{start, side, length, BAR}, {a, side, span, BAR}, most} : Bar{{side, start, BAR, length}, {side, a, BAR, span}, most};
    }
    bool overBar(Point p) const { for (int i : {1, 2}) if (const auto b = bar(i); b && b->track.contains(p)) return true; return false; }
    /// The bars show for a while.
    void seen() {
        barUntil = now() + 850;
        if (!fading) fade();
    }
    void fade() {
        fading = after(900, [me = Ref(this)] {
            auto *n = static_cast<CodeNode *>(me.get());
            if (!n) return;
            n->fading = 0;
            if (n->overIt || n->grabbed || now() < n->barUntil) n->fade(); else n->redraw();
        });
    }
    void drawBars(Draw &d) const {
        if (d.paper || !(overIt || grabbed || now() < barUntil)) return;
        for (int i : {1, 2}) if (const auto b = bar(i)) {
            const float thick = overIt || grabbed ? 6 : 2;
            Rect r = b->thumb;
            r = i == 1 ? Rect{r.x + 2, r.y + r.h - thick - 3, r.w - 4, thick} : Rect{r.x + r.w - thick - 3, r.y + 2, thick, r.h - 4};
            d.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), thick / 2, thick / 2), brush(contrast() ? D2D1::ColorF(contrastColor(COLOR_WINDOWTEXT) & 0xFFFFFF) : dark() ? D2D1::ColorF(0xFFFFFF, 0.54f) : D2D1::ColorF(0, 0.45f)));
        }
    }
    bool pressBar(Point p) {
        for (int i : {1, 2}) if (const auto b = bar(i); b && b->track.contains(p)) {
            stopGliding();
            const float here = i == 1 ? p.x : p.y, a = i == 1 ? b->thumb.x : b->thumb.y, span = i == 1 ? b->thumb.w : b->thumb.h;
            if (here >= a && here < a + span) { grabbed = i; grab = here - a; redraw(); return true; }
            const double by = (here < a ? -0.875 : 0.875) * (i == 1 ? frame.w : frame.h);
            glideTo({sheet.scroll.x + (i == 1 ? by : 0), sheet.scroll.y + (i == 1 ? 0 : by)});
            return true;
        }
        return false;
    }
    void dragBar(Point p) {
        const auto b = bar(grabbed);
        if (!b) return;
        const bool below = grabbed == 1;
        const float room = below ? b->track.w - b->thumb.w : b->track.h - b->thumb.h, a = below ? p.x - grab - b->track.x : p.y - grab - b->track.y;
        const double to = b->most * (room > 0 ? std::clamp(a / room, 0.f, 1.f) : 0);
        moveTo(below ? Far{to, sheet.scroll.y} : Far{sheet.scroll.x, to});
    }
    /// Shows a place, for what does not go through Blood.
    void showPlace(uint32_t at) {
        Far p = sheet.scroll;
        float y;
        if (const auto c = sheet.caret(at)) {
            y = c->y;
            if (c->x < sheet.now.gutter) p.x += c->x - sheet.now.gutter - 20; else if (c->x > frame.w - 20) p.x += c->x - frame.w + 40;
        } else y = float(sheet.now.pad + double(sheet.text.line(at)) * sheet.now.row - sheet.scroll.y); // as near as can be told of a row nobody sent
        if (y < 0) p.y += y; else if (y + sheet.now.row > frame.h) p.y += y + sheet.now.row - frame.h;
        stopGliding();
        moveTo(p);
    }

    // ---- The caret

    void stopBlinking() { vein::cancel(blinking); blinking = 0; }
    void wake() {
        stopBlinking();
        sheet.lit = true;
        const UINT ms = GetCaretBlinkTime();
        if (!active || !ms || ms == INFINITE) return;
        DWORD ends = 5000;
        SystemParametersInfoW(SPI_GETCARETTIMEOUT, 0, &ends, 0);
        blinking = every(ms, [me = Ref(this), until = now() + ends] {
            auto *n = static_cast<CodeNode *>(me.get());
            if (!n) return;
            n->sheet.lit = !n->sheet.lit || now() > until; // it rests after a while, as Windows' own
            if (n->sheet.lit && now() > until) n->stopBlinking();
            n->redraw();
        });
    }
    Rect inWindow(Rect r) const {
        const Matrix m = toWindow();
        const auto through = [&](float x, float y) { return Point{x * m._11 + y * m._21 + m._31, x * m._12 + y * m._22 + m._32}; };
        const Point a = through(r.x, r.y), b = through(r.x + r.w, r.y + r.h);
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)};
    }
    /// A caret of Windows' own that nobody sees, for the magnifier and others that follow it.
    void mirrorCaret() {
        Window *w = active ? window() : nullptr;
        const HWND h = w ? w->hwnd() : nullptr;
        const auto c = sheet.caret(sheet.now.head);
        if (!h || GetFocus() != h || !c) return;
        const Rect r = inWindow(*c);
        const RECT px{LONG(std::lround(r.x * w->scale())), LONG(std::lround(r.y * w->scale())), 0, std::max(LONG(std::lround(r.h * w->scale())), 1l)};
        if (caretOf != h || caretAt.bottom != px.bottom) { CreateCaret(h, nullptr, 1, int(px.bottom)); caretOf = h; caretAt = {-1, -1, 0, px.bottom}; }
        if (caretAt.left != px.left || caretAt.top != px.top) { SetCaretPos(int(px.left), int(px.top)); caretAt = px; }
    }

    // ---- Keys

    struct Bound { std::string chord; uint32_t does; bool grows; };
    /// Facet 543: "left 0+ delete 31 ...".
    void chords(Reader r) {
        bound.clear();
        std::string_view all = r.has() ? std::string_view((const char *)r.at, size_t(r.end - r.at)) : std::string_view();
        const auto next = [&] {
            while (!all.empty() && uint8_t(all[0]) <= ' ') all.remove_prefix(1);
            size_t n = 0;
            while (n < all.size() && uint8_t(all[n]) > ' ') n++;
            const std::string_view word = all.substr(0, n);
            all.remove_prefix(n);
            return word;
        };
        for (std::string_view chord = next(); !chord.empty(); chord = next()) {
            const std::string_view does = next();
            bound.push_back({std::string(chord), uint32_t(strtoul(std::string(does).c_str(), nullptr, 10)), !does.empty() && does.back() == '+'});
        }
    }
    /// Whether there is something to do for a command now.
    bool may(uint32_t does) const {
        if (does == DOES_SINGLE) return sheet.now.flags & WANTS_ESCAPE;
        return !readOnly() || !((does >= DOES_BACKSPACE && does <= DOES_REDO) || does == DOES_CUT || does == DOES_COMPLETE);
    }

    // ---- Input methods

    void composed(const text::Composed &c);

    struct In final : text::Typed {
        CodeNode &n;
        explicit In(CodeNode &n) : n(n) {}
        /// All of it, or the lines around what is selected and composed; of a line without an end, a part.
        Shown shown() override {
            const Mirror &t = n.sheet.text;
            const Frame &f = n.sheet.now;
            uint32_t from = 0, to = t.size();
            if (to > 65536) {
                const uint32_t a = std::min(f.from(), f.composes() ? f.marked : NOWHERE), b = std::max(f.head, f.composes() ? f.markedTo : 0);
                from = t.start(a);
                to = t.stop(b);
                if (to - from > 65536) {
                    from = std::max(from, a / 32768 * 32768);
                    to = std::min(to, std::max(from + 65536, (b / 32768 + 1) * 32768));
                    if (to - from > 262144) to = from + 262144;
                    from = t.place(t.units(from)); to = t.place(t.units(to));
                }
            }
            Shown s;
            s.text = t.slice(from, to);
            s.base = t.units(from);
            const uint32_t end = s.base + uint32_t(s.text.size());
            s.from = std::clamp(t.units(f.from()), s.base, end);
            s.to = std::clamp(t.units(f.to()), s.base, end);
            s.backwards = f.head < f.anchor;
            return s;
        }
        void type(const text::Composed &c) override { n.composed(c); }
        Rect boxOf(uint32_t from, uint32_t to) override {
            const uint32_t a = n.sheet.text.place(from), b = n.sheet.text.place(to);
            Rect r{n.sheet.now.gutter, 0, 1, n.sheet.now.row};
            if (const auto all = n.sheet.boxes(a, b); b > a && !all.empty()) {
                r = all[0];
                for (const Rect &o : all) { const float x = std::max(r.x + r.w, o.x + o.w), y = std::max(r.y + r.h, o.y + o.h); r.x = std::min(r.x, o.x); r.y = std::min(r.y, o.y); r.w = x - r.x; r.h = y - r.y; }
            } else if (const auto c = n.sheet.caret(a)) r = *c;
            return n.inWindow(r);
        }
        Rect box() override { return n.inWindow({0, 0, n.frame.w, n.frame.h}); }
        uint32_t placeOf(Point p) override { return n.sheet.text.units(n.sheet.place(n.local(p), false).at); }
        Window *shownIn() override { return n.window(); }
        Takes takes() override { return n.readOnly() ? Takes::Nothing : Takes::All; }
        int scope() override { return IS_DEFAULT; }
    } in;

    // ---- Assistive technology

    struct Reads final : access::Words {
        CodeNode &n;
        explicit Reads(CodeNode &n) : n(n) {}
        const Mirror &text() const { return n.sheet.text; }
        access::Range range(uint32_t from, uint32_t to) const { const uint32_t a = text().units(from); return {a, text().units(to) - a}; }
        uint32_t length() override { return text().units(); }
        std::wstring slice(access::Range r) override { return text().slice(text().place(r.at), text().place(r.end())); }
        std::vector<Rect> rects(access::Range r) override {
            std::vector<Rect> all;
            for (const Rect &q : n.sheet.boxes(text().place(r.at), text().place(r.end()))) {
                const float x = std::max(q.x, n.sheet.now.gutter), y = std::max(q.y, 0.f), x2 = std::min(q.x + q.w, n.frame.w), y2 = std::min(q.y + q.h, n.frame.h);
                if (x2 > x && y2 > y) all.push_back({x, y, x2 - x, y2 - y});
            }
            return all;
        }
        uint32_t at(Point p) override { return text().units(n.sheet.place(p, false).at); }
        access::Range line(uint32_t at) override {
            const uint32_t p = text().place(at);
            uint32_t from = text().start(p), to = text().stop(p);
            if (const Row *r = n.sheet.rowOf(p)) { from = r->at; to = r->at + r->length; }
            return range(from, to < text().size() && text().all()[to] == '\n' ? to + 1 : to);
        }
        access::Range type(uint32_t at, access::Type &t) override {
            const Face *f = n.sheet.face();
            if (!f) return {0, length()};
            t.family = f->name; t.size = f->size; t.weight = 400; t.fg = n.sheet.raw(0);
            const uint32_t p = text().place(at);
            const Row *r = n.sheet.rowOf(p);
            if (!r) return range(text().start(p), text().stop(p));
            const Laid &l = *r->laid;
            const uint32_t u = l.unit(r->shown(p - r->at));
            uint32_t from = 0, to = uint32_t(l.text.size());
            for (const Laid::Look &k : l.looks) {
                if (k.from <= u && u < k.to) {
                    const Face &own = l.face(k);
                    t.family = own.name; t.size = own.size; t.weight = k.flags & 1 ? 700 : 400;
                    t.italic = k.flags & 2; t.underlined = k.flags & 4; t.struck = k.flags & 8;
                    t.fg = n.sheet.raw(k.colors & 0xFFFF);
                    if (k.colors >> 16) t.bg = n.sheet.raw(k.colors >> 16);
                    from = k.from; to = k.to;
                    break;
                }
                if (k.to <= u) from = std::max(from, k.to); else to = std::min(to, k.from);
            }
            return range(r->at + r->place(l.byte(from)), r->at + r->place(l.byte(to)));
        }
        access::Range seen() override {
            const uint32_t a = n.sheet.place({n.sheet.now.gutter, 1}, false).at, b = n.sheet.place({n.frame.w, n.frame.h - 1}, false).at;
            return range(a, std::max(a, b));
        }
        void show(access::Range r) override { const uint32_t a = text().place(r.at); const Ref me(&n); n.showPlace(text().place(r.end())); if (me.get()) n.showPlace(a); }
        bool edits() override { return !n.readOnly(); }
        bool selects() override { return true; }
        access::Range selection() override { return range(n.sheet.now.from(), n.sheet.now.to()); }
        uint32_t caret() override { return text().units(n.sheet.now.head); }
        bool select(access::Range r) override {
            const uint32_t a = text().place(r.at), b = text().place(r.end());
            const Ref me(&n);
            n.typing.finish();
            if (me.get()) n.select(a, b);
            return true;
        }
        bool write(access::Range r, std::wstring_view s) override {
            if (n.readOnly()) return false;
            const uint32_t a = text().place(r.at), b = text().place(r.end());
            const Ref me(&n);
            n.typing.finish();
            if (me.get()) n.type(narrow(s), a, b);
            return true;
        }
    } reads;

    // ---- The pointer

    /// The pointer rests outside while something is selected: it goes on there.
    void pull() {
        if (held != SELECTS) { vein::cancel(pulling); pulling = 0; return; }
        const auto past = [](float at, float from, float to) { const float by = at < from ? at - from : at > to ? at - to : 0; return by ? std::clamp(by * 0.3f, -60.f, 60.f) + (by < 0 ? -1 : 1) : 0; };
        const Far was = sheet.scroll;
        if (!moveTo({was.x + past(pointer.x, sheet.now.gutter, frame.w), was.y + past(pointer.y, 0, frame.h)})) return;
        if (was.x != sheet.scroll.x || was.y != sheet.scroll.y) tellPress(PRESS_MOVED, pointer, clicks, mods());
    }
    bool overSelection(Point p) {
        const Frame &f = sheet.now;
        if (f.anchor == f.head || sheet.carets.size() > 1) return false;
        for (const Rect &r : sheet.boxes(f.from(), f.to())) if (r.contains(p)) return true;
        return false;
    }
    void menuAt(Point p, uint32_t phase) {
        if (!tellPress(phase, p, 1, phase == PRESS_MENU ? mods() : 0)) return;
        if (sheet.now.flags & SYSTEM_MENU) text::actMenu(*this, *this, p, phase == PRESS_SELECTED);
    }

    // ---- Dragging text in and out

    void dropAt(std::optional<uint32_t> at) { if (at != sheet.drop) { sheet.drop = at; redraw(); } }
    /// Puts text at a place, where it is selected then.
    void putAt(uint32_t at, const std::string &s) {
        const Frame &f = sheet.now;
        if (s.empty() || !(f.anchor == f.head && at == f.head ? paste(s) : type(s, at, at))) return;
        if (!busy() && sheet.now.head > at) select(at, sheet.now.head);
    }
    uint32_t dragged(const drag::Over &o) {
        if (readOnly() || !o.what.has("public.utf8-plain-text")) { dropAt({}); return drag::NONE; }
        // Near an end it goes on there.
        const float edge = std::min(24.f, frame.h / 4), by = o.at.y < edge ? -1.f : o.at.y > frame.h - edge ? 1.f : 0.f;
        if (by && now() > pushed + 40) { pushed = now(); if (!moveTo({sheet.scroll.x, sheet.scroll.y + by * sheet.now.row})) return drag::NONE; }
        dropAt(sheet.place(o.at, false).at);
        const uint32_t wish = o.from == this && !(o.mods & M_CTRL) ? drag::MOVE : drag::COPY;
        return o.allowed & wish ? wish : o.allowed & drag::COPY ? drag::COPY : o.allowed & drag::MOVE;
    }
    uint32_t dropped(const drag::Over &o) {
        const uint32_t how = dragged(o);
        dropAt({});
        const auto words = o.what.text();
        if (how == drag::NONE || !words) return drag::NONE;
        const Ref me(this);
        typing.finish();
        if (me.get() != this) return how;
        const uint32_t at = sheet.place(o.at, false).at, a = sheet.now.from(), b = sheet.now.to();
        if (o.from == this && how == drag::MOVE) {
            carried = false; // moved here, and not by who carried it
            if (at >= a && at <= b) return how;
            // As one change, which one undo takes back.
            const std::string moved(sheet.text.cut(a, b));
            const bool up = at < a;
            const std::string all = up ? moved + std::string(sheet.text.cut(at, a)) : std::string(sheet.text.cut(b, at)) + moved;
            if (!type(all, up ? at : a, up ? b : at)) return how;
            const uint32_t to = up ? at : at - (b - a);
            if (!select(to, to + uint32_t(moved.size()))) return how;
        } else putAt(at, *words);
        if (me.get() == this) if (Window *w = window()) w->focus(this);
        return how;
    }
    void carryOff() {
        drag::Carry c;
        c.what.text = std::string(sheet.text.cut(sheet.now.from(), sheet.now.to()));
        c.allowed = readOnly() ? drag::COPY : drag::COPY | drag::MOVE;
        carried = true;
        c.done = [me = Ref(this)](uint32_t how) {
            auto *n = static_cast<CodeNode *>(me.get());
            if (n && std::exchange(n->carried, false) && how == drag::MOVE && n->sheet.now.anchor != n->sheet.now.head) n->run(DOES_DELETE);
        };
        drag::carry(this, std::move(c));
    }

    Sheet sheet;
    text::Typing typing;
    std::vector<Bound> bound;
    bool takes = false, due = false, active = false, locked = false;
    // Typing: Blood had something composed; a step of an input method is being told; what it says now is nothing new.
    bool composed_ = false, inType = false, ignores = false;
    wchar_t high = 0;         // the first half of a character that comes in two
    bool leaving = false;     // Escape had nothing to do: the next Tab leaves the editor
    uint32_t saidRev = 0, saidAnchor = 0, saidHead = 0;
    // The pointer
    enum { NOT, SELECTS, LIFTS, BARS, MENU } held = NOT;
    Point pointer, pressedAt;
    uint32_t clicks = 1;
    bool folding = false, hovering = false, overIt = false, carried = false;
    int grabbed = 0;          // 1 the bar below, 2 the one at the side
    float grab = 0;
    double barUntil = 0, touchUntil = 0, pushed = 0, began = 0;
    Far glideFrom, goal;
    Ticket gliding = 0;
    Timer blinking = 0, pulling = 0, resting = 0, fading = 0;
    HWND caretOf = nullptr;
    RECT caretAt{};
};

void CodeNode::draw(Draw &d) {
    sheet.draw(d, {drawn.w, drawn.h});
    drawBars(d);
    if (active && !d.paper && !d.picture) mirrorCaret();
}

// ---- The focus and keys

void CodeNode::focus(bool on, Focused) {
    const Ref me(this);
    active = sheet.active = on;
    leaving = false;
    typing.focus(on && !readOnly());
    if (me.get() != this) return;
    if (!on) {
        if (std::exchange(caretOf, nullptr)) DestroyCaret();
        dropAt({});
    }
    wake();
    redraw();
}
bool CodeNode::key(const Key &k) {
    if (!k.down) return false;
    const Ref me(this);
    const bool ctrl = k.mods & M_CTRL, alt = k.mods & M_ALT, shift = k.mods & M_SHIFT, wasLeaving = std::exchange(leaving, k.vk == VK_SHIFT && leaving);
    if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_LWIN || k.vk == VK_RWIN) return false;
    if (k.vk == VK_TAB && (readOnly() || wasLeaving)) return false;
    // A key that is the text's own ends what is being composed; an input method takes those it wants before.
    if (typing.composing() && (ctrl || k.vk == VK_BACK || k.vk == VK_DELETE || k.vk == VK_RETURN || k.vk == VK_TAB || k.vk == VK_ESCAPE || (k.vk >= VK_PRIOR && k.vk <= VK_DOWN))) {
        typing.finish();
        if (me.get() != this) return true;
    }
    if (k.vk == VK_APPS || (k.vk == VK_F10 && k.mods == M_SHIFT)) {
        const auto c = sheet.caret(sheet.now.head);
        const Point p = c ? Point{std::clamp(c->x, 0.f, frame.w), std::clamp(c->y + c->h, 0.f, frame.h)} : Point{sheet.now.gutter, 0};
        post([me, p] { if (auto *n = static_cast<CodeNode *>(me.get())) n->menuAt(p, PRESS_SELECTED); });
        return true;
    }
    for (const Bound &b : bound) {
        const bool plain = k.is(b.chord);
        if (!plain && !(b.grows && shift && k.is("shift+" + b.chord))) continue;
        if (!may(b.does)) { leaving = b.does == DOES_SINGLE; continue; }
        const uint32_t does = b.does;
        const bool grows = !plain;
        if (!unhover()) return true;
        // The keys of the text hide the pointer, as typing does; copying does not.
        if (does != DOES_COPY && does != DOES_SELECT_ALL) text::hidePointer();
        run(does, grows);
        return true;
    }
    if (readOnly()) return false;
    if ((ctrl && !alt && k.vk == 'V') || (k.mods == M_SHIFT && k.vk == VK_INSERT)) { act(text::Act::Paste); return true; }
    if (k.vk == VK_RETURN && !ctrl && !alt && !(k.mods & M_WIN)) {
        text::hidePointer();
        if (unhover()) type("\n");
        return true;
    }
    return false;
}
bool CodeNode::message(UINT msg, WPARAM w, LPARAM, LRESULT &result) {
    std::wstring s;
    switch (msg) {
        case WM_CHAR: {
            const wchar_t c = wchar_t(w);
            if (readOnly()) return false;
            if (IS_HIGH_SURROGATE(c)) { high = c; return true; }
            if (IS_LOW_SURROGATE(c)) { if (!high) return true; s += high; }
            high = 0;
            // Return and the others below a space are keys.
            if ((c < ' ' && c != '\n') || c == 0x7F) return true;
            s += c;
            break;
        }
        case WM_UNICHAR:
            result = TRUE;
            if (w == UNICODE_NOCHAR) return true;
            if (readOnly()) return false;
            if (w >= 0x10000) { s += wchar_t(0xD7C0 + (w >> 10)); s += wchar_t(0xDC00 + (w & 0x3FF)); } else s += wchar_t(w);
            break;
        default:
            typing.message(msg);
            return false;
    }
    const Ref me(this);
    leaving = false;
    typing.finish();
    text::hidePointer();
    if (me.get() == this && unhover()) type(narrow(s));
    return true;
}

// ---- What an input method does

/// Blood counts in bytes, and has one range that is composed: what comes is told as the text that range has then.
void CodeNode::composed(const text::Composed &c) {
    if (ignores || readOnly()) return;
    const Ref me(this);
    struct Inside { Ref me; bool was; ~Inside() { if (auto *n = static_cast<CodeNode *>(me.get())) n->inType = was; } } inside{me, inType};
    inType = true;

    const Mirror &t = sheet.text;
    const bool words = c.length || !c.text.empty();
    const uint32_t all = t.units() - std::min(c.length, t.units()) + uint32_t(c.text.size());
    // The text as it will be, between two places in units.
    const std::wstring before = t.slice(t.place(c.at > 65536 ? c.at - 65536 : 0), t.place(c.at)), behind = t.slice(t.place(c.at + c.length), t.place(c.at + c.length + 65536));
    const uint32_t first = c.at - uint32_t(before.size());
    const std::wstring there = before + c.text + behind;
    const auto after = [&](uint32_t from, uint32_t to) {
        from = std::clamp(from, first, first + uint32_t(there.size())) - first;
        to = std::clamp(to, first + from, first + uint32_t(there.size())) - first;
        return there.substr(from, to - from);
    };
    const auto compose = [&](const std::wstring &s, uint32_t from, uint32_t to) {
        const uint32_t n = uint32_t(s.size()), a = std::clamp(std::min(c.from, c.to), c.start, c.start + n) - c.start, b = std::clamp(std::max(c.from, c.to), c.start, c.start + n) - c.start;
        Bytes d;
        d.u32(from); d.u32(to);
        d.u32(uint32_t(narrow(s.substr(0, a)).size())); d.u32(uint32_t(narrow(s.substr(a, b - a)).size()));
        d.str(narrow(s));
        return tell(TOLD_COMPOSED, 0, d);
    };
    const auto shown = in.shown(); // of a selection that is too long the input method knows a part
    // The bytes of a range of the text as it is, or of nowhere when that is what is selected.
    const auto put = [&](const std::wstring &s, uint32_t from, uint32_t to, bool marks) {
        uint32_t a = t.place(from), b = t.place(to);
        if ((a == sheet.now.from() && b == sheet.now.to()) || (from == shown.from && to == shown.to)) a = b = NOWHERE;
        if (marks) return compose(s, a, b);
        if (s.empty()) return a == NOWHERE ? sheet.now.anchor == sheet.now.head || run(DOES_DELETE) : type({}, a, b);
        return type(narrow(s), a, b);
    };

    bool was = sheet.now.composes();
    const uint32_t start = t.units(sheet.now.marked), end = t.units(sheet.now.markedTo);
    // It turns to another part of the text: what was composed is final.
    if (was && ((words && (c.at > end || c.at + c.length < start)) || (c.composing && c.count && c.start < start))) { if (!tell(TOLD_COMMIT)) return; was = false; }

    if (was) {
        const uint32_t to = std::max(start, uint32_t(int64_t(end) + (words ? int64_t(c.text.size()) - c.length : 0)));
        if (c.composing) {
            // What lies before the new range is final, as when a Korean syllable is complete and the next one begins.
            if (c.count && c.start > start) { if (!type(narrow(after(start, c.start)))) return; }
            const std::wstring now = after(c.start, c.start + c.count);
            const bool same = !words && c.start == start && c.start + c.count == end && t.units(sheet.now.from()) == std::min(c.from, c.to) && t.units(sheet.now.to()) == std::max(c.from, c.to);
            if (!same && !compose(now, NOWHERE, NOWHERE)) return;
        } else {
            const std::wstring done = after(start, to);
            if (done.empty()) { Bytes d; d.u32(NOWHERE); d.u32(NOWHERE); d.u32(0); d.u32(0); d.str({}); if (!tell(TOLD_COMPOSED, 0, d)) return; }
            else if (done == t.slice(sheet.now.marked, sheet.now.markedTo)) { if (!tell(TOLD_COMMIT)) return; }
            else if (!type(narrow(done))) return;
        }
    } else if (c.composing && c.count) {
        // The part of the change before the range is final, and what the range covered goes.
        const uint32_t had = uint32_t(std::max<int64_t>(int64_t(c.start) + c.count - (words ? int64_t(c.text.size()) - c.length : 0), c.start));
        if (words && c.at < c.start) {
            if (!put(after(c.at, c.start), c.at, c.at + c.length, false)) return;
            if (!compose(after(c.start, c.start + c.count), NOWHERE, NOWHERE)) return;
        } else if (!put(after(c.start, c.start + c.count), c.start, had, true)) return;
    } else if (words && !put(c.text, c.at, c.at + c.length, false)) return;

    if (busy()) return;
    if (!c.composing) {
        // Blood may have done more with it, such as closing a bracket: then the caret is where it says.
        const uint32_t a = t.place(c.from), b = t.place(c.to);
        if (t.units() == all && (std::min(a, b) != sheet.now.from() || std::max(a, b) != sheet.now.to())) select(a, b);
        return;
    }
    sheet.marks.clear();
    if (sheet.now.composes()) for (const text::Clause &k : c.clauses) sheet.marks.push_back({t.place(k.at), t.place(k.at + k.length), k});
    redraw();
}

// ---- The pointer

bool CodeNode::press(const Press &p) {
    const Ref me(this);
    switch (p.phase) {
        case P_HOVER: {
            pointed = me;
            const bool moved = p.at.x != pointer.x || p.at.y != pointer.y, over = overBar(p.at);
            pointer = p.at;
            if (over != overIt) { overIt = over; seen(); redraw(); }
            if (over) { unhover(); return true; }
            if (!moved) return true;
            if (p.mods & M_CTRL) { hovering = true; if (!hover(HOVER_MOVED)) return true; }
            vein::cancel(resting);
            resting = after(hovering ? 50 : 150, [me] {
                auto *n = static_cast<CodeNode *>(me.get());
                if (!n) return;
                n->resting = 0;
                if (n->held) return;
                n->hovering = true;
                n->hover(HOVER_REST);
            });
            return true;
        }
        case P_LEAVE:
            if (pointed.id == id) pointed = {};
            if (overIt) { overIt = false; seen(); redraw(); }
            unhover();
            return false;
        case P_WHEEL:
            return wheeled(p);
        case P_DOWN: {
            if (p.button > 1) return false;
            pointer = pressedAt = p.at;
            leaving = folding = false;
            if (p.button == 0 && p.hand != HAND_FINGER && pressBar(p.at)) { held = BARS; return true; }
            typing.finish();
            if (me.get() != this || !unhover()) return true;
            if (p.button == 1) { held = MENU; return true; }
            stopGliding();
            clicks = p.clicks;
            // What is selected may be on its way to elsewhere.
            if (active && p.clicks == 1 && !p.mods && sheet.place(p.at, true).part == ON_TEXT && overSelection(p.at)) { held = LIFTS; return true; }
            held = SELECTS;
            folding = sheet.place(p.at, true).part == ON_FOLDS;
            tellPress(PRESS_DOWN, p.at, p.clicks, p.mods);
            return true;
        }
        case P_MOVE: {
            pointer = p.at;
            if (held == BARS) { if (grabbed) dragBar(p.at); return true; }
            if (held == LIFTS) {
                if (std::abs(p.at.x - pressedAt.x) < 4 && std::abs(p.at.y - pressedAt.y) < 4) return true;
                held = NOT;
                carryOff();
                return true;
            }
            if (held != SELECTS) return true;
            const bool out = p.at.x < 0 || p.at.x > frame.w || p.at.y < 0 || p.at.y > frame.h;
            if (out && !pulling) pulling = every(40, [me] { if (auto *n = static_cast<CodeNode *>(me.get())) n->pull(); });
            else if (!out) { vein::cancel(pulling); pulling = 0; }
            tellPress(PRESS_MOVED, p.at, clicks, p.mods);
            return true;
        }
        case P_UP: case P_CANCEL: {
            const auto was = std::exchange(held, NOT);
            vein::cancel(pulling); pulling = 0;
            if (was == BARS) { grabbed = 0; seen(); redraw(); }
            if (was == SELECTS) tellPress(PRESS_UP, p.phase == P_UP ? p.at : pointer, clicks, p.mods);
            if (p.phase == P_CANCEL) return true;
            // It was only a click after all.
            if (was == LIFTS && tellPress(PRESS_DOWN, p.at, 1, p.mods)) tellPress(PRESS_UP, p.at, 1, p.mods);
            if (was == MENU) post([me, at = p.at] { if (auto *n = static_cast<CodeNode *>(me.get())) n->menuAt(at, PRESS_MENU); });
            return true;
        }
    }
    return false;
}

VEIN_LOAD {
    onNative("code", [] { return new CodeNode; });
    for (uint32_t id : {540, 541, 542, 543}) onFacet(id, [id](uint32_t, Node *n, Reader r) { if (auto *c = dynamic_cast<CodeNode *>(n)) c->facet(id, r); });
    hooks().message = [](Window &w, UINT msg, WPARAM key, LPARAM l, LRESULT &) {
        const bool down = msg == WM_KEYDOWN, up = msg == WM_KEYUP;
        if (key == VK_CONTROL && (up || (down && !(l & 0x40000000)))) if (auto *n = dynamic_cast<CodeNode *>(pointed.get()); n && n->window() == &w) post([me = Ref(n)] { if (auto *n = static_cast<CodeNode *>(me.get())) n->turned(); });
        return false;
    };
}
}
