// Fields and areas (`K_FIELD`, `K_AREA`): what is typed and what the app wants in step, how they look on Windows 11, and
// what facets 171, 172 and 173 ask of them. The editing itself is edit.cpp, input methods are input.cpp.
#include "field.h"
#include "input.h"
#include "sheet.h"
#include "spell.h"
#include "../access/access.h"
#include "../drop/drag.h"
#include <InputScope.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace vein::text {

enum { I_PLAIN = 1, I_SECURE = 2, I_READ_ONLY = 4, I_NO_CORRECTIONS = 8, I_SELECT_ALL = 16, I_NO_CARET = 32 };
enum { ENTER_AUTO, ENTER_SUBMIT, ENTER_LEAVE, ENTER_NEWLINE, ENTER_COMMAND };
enum { HEAR_CARET = 1, HEAR_PASTE = 2, HEAR_EDIT = 4, HEAR_COMPOSE = 8 };

/// The bytes of an `Input` (vein/input.blood), as far as the host needs them.
struct Asks {
    uint32_t flags = 0, keyboard = 0, returns = 0, capitals = 0, fill = 0, enter = 0, longest = 0, looks = 0;
    float l = 0, t = 0, r = 0, b = 0;
    VeinColor caret{}, selection{}, hint{};
    bool told = false;
};
static Asks readAsks(Reader r, bool line) {
    Asks a;
    a.l = a.r = 11; a.t = a.b = line ? 0.f : 6.f;
    if (!r.has() || r.at + 72 > r.end) return a;
    a.told = true;
    a.flags = r.u32(); a.keyboard = r.u32(); a.returns = r.u32(); a.capitals = r.u32();
    a.fill = r.u32(); a.enter = r.u32(); a.longest = r.u32(); a.looks = r.u32();
    const float l = r.f32(), t = r.f32(), e = r.f32(), b = r.f32();
    // A field with the system's look keeps the system's room, whatever is said.
    if (!line || a.flags & I_PLAIN) { a.l = l; a.t = t; a.r = e; a.b = b; }
    a.caret = r.color(); a.selection = r.color(); a.hint = r.color();
    return a;
}
static Point through(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }

class FieldNode final : public Node, public Acts, public Restyled, public access::Speaks {
    static constexpr float BAR = 12, THICK = 2, FAT = 6; // the room of the scroll bar, and its thumb at rest and under the pointer
public:
    explicit FieldNode(bool line) : ed(*this), in(*this), reads(*this), typing(in) {
        ed.line = line;
        asks = readAsks({}, line);
    }
    /// Once it has its slot.
    void takeDrops() {
        static struct : Standing<TakesCalls> {
            static FieldNode &of(Node *n) { return *static_cast<FieldNode *>(n); }
            uint32_t STDMETHODCALLTYPE over(Node *n, plain::Point at, board::Held *what, uint32_t allowed, uint32_t mods, Node *from) override { return of(n).dragged({at, *what, allowed, mods, from}); }
            void STDMETHODCALLTYPE left(Node *n) override { of(n).dropAt(-1); }
            uint32_t STDMETHODCALLTYPE dropped(Node *n, plain::Point at, board::Held *what, uint32_t allowed, uint32_t mods, Node *from) override { return of(n).dropped({at, *what, allowed, mods, from}); }
            void STDMETHODCALLTYPE carried(Node *n, uint32_t how) override { of(n).carriedOff(how); }
        } calls;
        VeinDropTakes(this, &calls);
    }
    ~FieldNode() override { stopBlinking(); vein::cancel(pulling); vein::cancel(checking); stopFrames(gliding); if (caretOf) DestroyCaret(); }

    // ---- What Blood says

    void setText(const VeinText &t) override {
        given = t;
        given.text = nullptr; given.data = nullptr; given.textLen = given.dataLen = 0;
        const std::wstring now = wide({reinterpret_cast<const char *>(t.data), t.data ? t.dataLen : 0});
        if (now != hint) { hint = now; hinted = {}; }
        restyled();
        give(wide({t.text, t.text ? t.textLen : 0}));
    }
    void setValue(uint32_t, bool disabled) override {
        if (off == disabled) return;
        off = disabled;
        allow();
        if (off) if (Window *w = window(); w && w->focused() == this) w->focus(nullptr);
    }
    void setFrame(Rect r, bool animate) override {
        const bool same = r.w == frame.w && r.h == frame.h;
        Node::setFrame(r, animate);
        if (same) return;
        hinted = {};
        if (entered) follow(false); else clampScroll();
    }
    void ask(Reader r) {
        const Asks was = asks;
        asks = readAsks(r, ed.line);
        ed.secret = asks.flags & I_SECURE;
        ed.longest = asks.longest;
        if ((was.flags ^ asks.flags) & I_SECURE) typing.finish();
        allow();
        restyled();
        check();
    }
    void choose(bool on, uint32_t a, uint32_t b) { wants = on; wantFrom = std::min(a, b); wantTo = std::max(a, b); pick(); }
    void hear(uint32_t what) { hears = what; toldCaret.clear(); movedCaret(); }
    void restyled() override { restyle = true; hinted = {}; redraw(); }

    // ---- What the core asks

    bool focusable() override { return !off; }
    bool types() override { return !ed.readOnly; }
    uint32_t cursor(Point p) override { return off ? 0 : overBar(p) ? 0 : 2; }
    void draw(Draw &d) override;
    void focus(bool on, Focused how) override;
    bool key(const Key &k) override;
    bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result) override;
    bool press(const Press &p) override;
    void gone() override { typing.focus(false); }

    // ---- Menus, drops and other parts

    bool can(Act a) override {
        const bool has = ed.selects();
        switch (a) {
            case Act::Undo: return ed.canUndo();
            case Act::Redo: return ed.canRedo();
            case Act::Cut: return has && !ed.readOnly && !ed.secret;
            case Act::Copy: return has && !ed.secret;
            case Act::Paste: return !ed.readOnly && (board::hasText() || (hears & HEAR_PASTE && (IsClipboardFormatAvailable(CF_HDROP) || IsClipboardFormatAvailable(CF_DIB))));
            case Act::Delete: return has && !ed.readOnly;
            case Act::SelectAll: return !ed.value().empty();
        }
        return false;
    }
    void act(Act a) override {
        typing.finish();
        switch (a) {
            case Act::Undo: ed.undo(); break;
            case Act::Redo: ed.redo(); break;
            case Act::Cut: ed.cut(); break;
            case Act::Copy: ed.copy(); break;
            case Act::Paste: ed.paste(); break;
            case Act::Delete: if (ed.selects() && ed.replace(ed.from(), ed.to(), {}, Editor::ERASING)) edited(); break;
            case Act::SelectAll: ed.selectAll(); chosen(false); break;
        }
    }
    bool insert(std::wstring_view s, const Point *at) override {
        if (ed.readOnly) return false;
        typing.finish();
        if (at) { bool up = false; const uint32_t place = sheet().hit(inText(*at), &up); ed.select(place, place, up); }
        const uint32_t from = ed.from();
        if (!ed.replace(from, ed.to(), s)) return false;
        if (at) ed.select(from, ed.caret());
        edited();
        return true;
    }

    // ---- For assistive technology

    void axAbout(uint32_t, access::About &a) override {
        a.role = asks.returns == 4 ? access::R_SEARCH : access::R_FIELD;
        a.disabled = off;
        if (!ed.secret) a.value = narrow(ed.value());
        // A field without a label is called by its hint, as elsewhere in Windows.
        if (a.name.empty()) a.name = narrow(hint); else a.hint = narrow(hint);
    }
    access::Words *axWords() override { return &reads; }

private:
    struct Ed final : Editor {
        FieldNode &n;
        explicit Ed(FieldNode &n) : n(n) {}
        uint32_t placeAt(Point p, bool &upper) override { return n.sheet().hit(p, &upper); }
        Rect caretAt(uint32_t at, bool upper) override { return n.sheet().caret(at, upper); }
        Line lineAt(uint32_t at, bool upper) override { auto [a, b] = n.sheet().line(at, upper); return {a, b}; }
        bool runsBack(uint32_t at) override { return n.sheet().runsBack(at); }
        float shows() override { return n.frame.h; }
        void edited() override { n.edited(); }
        void moved() override { n.chosen(true); }
        bool pasteOther() override { return n.pasteFiles(); }
    } ed;
    struct In final : Typed {
        FieldNode &n;
        explicit In(FieldNode &n) : n(n) {}
        Shown shown() override {
            const Editor &e = n.ed;
            Shown s{e.value(), 0, e.from(), e.to(), e.caret() < e.anchor()};
            if (e.secret) for (wchar_t &c : s.text) c = L'\u25CF';
            else if (s.text.size() > 65536) {
                // What is composed and what is selected lies in it: more is not looked at.
                const auto a = bounds::paragraph(s.text, e.from()), b = bounds::paragraph(s.text, e.to());
                s.base = a.first;
                s.text = s.text.substr(a.first, b.second - a.first);
            }
            return s;
        }
        void type(const Composed &c) override { n.composed(c); }
        Rect boxOf(uint32_t from, uint32_t to) override {
            const auto all = n.sheet().rects(from, to);
            Rect r = all.empty() ? n.sheet().caret(from) : all[0];
            for (const Rect &o : all) { const float x = std::max(r.x + r.w, o.x + o.w), y = std::max(r.y + r.h, o.y + o.h); r.x = std::min(r.x, o.x); r.y = std::min(r.y, o.y); r.w = x - r.x; r.h = y - r.y; }
            const Point o = n.origin();
            return n.inWindow({r.x + o.x, r.y + o.y, r.w, r.h});
        }
        Rect box() override { return n.inWindow({0, 0, n.frame.w, n.frame.h}); }
        uint32_t placeOf(Point p) override { return n.sheet().hit(n.inText(n.local(p))); }
        Window *shownIn() override { return n.window(); }
        Takes takes() override { return n.ed.readOnly ? Takes::Nothing : n.ed.secret ? Takes::Letters : Takes::All; }
        int scope() override { return n.scope(); }
    } in;
    struct Reads final : access::Words {
        FieldNode &n;
        explicit Reads(FieldNode &n) : n(n) {}
        uint32_t length() override { return uint32_t(n.ed.value().size()); }
        std::wstring slice(access::Range r) override { return n.ed.secret ? std::wstring(r.length, L'\u25CF') : n.ed.value().substr(std::min(r.at, length()), r.length); }
        std::vector<Rect> rects(access::Range r) override {
            const Point o = n.origin();
            std::vector<Rect> all;
            for (Rect q : n.sheet().rects(r.at, r.end(), -o.y, n.frame.h - o.y)) {
                const float x = std::max(q.x + o.x, 0.f), y = std::max(q.y + o.y, 0.f), x2 = std::min(q.x + o.x + q.w, n.frame.w), y2 = std::min(q.y + o.y + q.h, n.frame.h);
                if (x2 > x && y2 > y) all.push_back({x, y, x2 - x, y2 - y});
            }
            return all;
        }
        uint32_t at(Point p) override { return n.sheet().hit(n.inText(p)); }
        access::Range line(uint32_t at) override { const Page::Line l = n.sheet().lineBox(at); return {l.from, l.end - l.from}; }
        access::Range type(uint32_t at, access::Type &t) override {
            const Style s = styleOf(&n);
            const bool mono = n.given.mono || s.flags & T_MONO;
            t.size = (n.given.size > 0 ? n.given.size : 14) * s.scale;
            t.weight = n.given.weight; t.fg = n.ink(); t.italic = s.flags & T_ITALIC;
            t.family = family(s.family, mono, t.size).first;
            return {0, length()};
        }
        access::Range seen() override {
            const Point o = n.origin();
            const uint32_t a = n.sheet().hit({-o.x, -o.y}), b = n.sheet().hit({n.frame.w - o.x, n.frame.h - o.y - 1});
            return {a, b - std::min(a, b)};
        }
        void show(access::Range r) override { n.showPlace(r.end(), false); n.showPlace(r.at, false); }
        bool edits() override { return !n.ed.readOnly; }
        bool secret() override { return n.ed.secret; }
        bool selects() override { return true; }
        access::Range selection() override { return {n.ed.from(), n.ed.to() - n.ed.from()}; }
        uint32_t caret() override { return n.ed.caret(); }
        bool select(access::Range r) override { n.typing.finish(); n.ed.select(r.at, r.end()); n.chosen(false); return true; }
        bool write(access::Range r, std::wstring_view s) override {
            n.typing.finish();
            if (!n.ed.replace(r.at, r.end(), s)) return false;
            n.edited();
            return true;
        }
    } reads;
    Typing typing;

    // ---- What is typed, and what the app wants

    /// The press that may have brought the focus is over.
    void pressedOnce() {
        if (std::exchange(fresh, false) && !ed.selects() && !composing) { ed.selectAll(); chosen(false); }
    }
    void give(std::wstring v) { value = std::move(v); if (!waiting) settle(); }
    /// The app's value where it is another one, once nothing is being composed.
    void settle() {
        if (composing) return;
        if (ed.value() != value) {
            ed.write(value);
            known = value;
            rewritten();
            if (entered) follow(false); else rest();
            access::wordsChanged(this);
        }
        pick();
    }
    /// The selection the app asked for, once it can be made.
    void pick() {
        if (!wants || !entered || composing) return;
        wants = fresh = false;
        ed.select(unitsBefore(ed.value(), wantFrom), unitsBefore(ed.value(), wantTo));
        chosen(false);
    }
    void rewritten() { rewrite = true; wake(); redraw(); typing.changed(); check(); }
    /// The user changed the text.
    void edited() {
        const Ref me(this);
        if (!live()) return; // what was being composed was told before
        if (!composing) clip();
        rewritten();
        follow(true);
        access::wordsChanged(this);
        if (ed.value() != known) {
            known = ed.value();
            waiting = busy();
            event(EV_TEXT, slot, 0, 0, narrow(known));
            if (me.get() != this) return;
        }
        // The app has answered by now, unless the event had to wait for a batch to end.
        if (waiting) post([me] { if (auto *n = static_cast<FieldNode *>(me.get())) { n->waiting = false; n->settle(); } });
        else settle();
        movedCaret();
    }
    /// What an input method put in may be too long. The excess goes from in front of the caret.
    void clip() {
        const uint32_t has = asks.longest ? scalars(ed.value()) : 0;
        if (has <= asks.longest) return;
        const uint32_t stop = ed.to() ? ed.to() : uint32_t(ed.value().size()), over = has - asks.longest;
        uint32_t from = stop;
        while (from && scalars(std::wstring_view(ed.value()).substr(from, stop - from)) < over) from = bounds::prev(ed.value(), from);
        ed.replace(from, stop, {});
    }
    void composed(const Composed &c) {
        const Ref me(this);
        const bool was = composing, words = c.length || !c.text.empty();
        if (c.composing && !was) ed.begin();
        composing = c.composing;
        if (words) ed.replace(c.at, c.at + c.length, c.text);
        ed.select(c.from, c.to);
        markFrom = c.start; markTo = c.start + c.count;
        clauses = c.clauses;
        if (was && !composing) ed.end();
        if (was != composing && hears & HEAR_COMPOSE) { emit(slot, 2704, composing ? 1.f : 0.f); if (me.get() != this) return; }
        if (words || was != composing) edited(); else chosen(true);
        if (me.get() == this) redraw();
    }
    /// The caret or the selection moved without the text.
    void chosen(bool byUser) {
        wake();
        redraw();
        follow(byUser);
        typing.changed();
        access::selectionChanged(this);
        movedCaret();
    }
    void movedCaret() {
        if (!(hears & HEAR_CARET) || asked) return;
        asked = true;
        // Once, after the change that moved it has been told.
        post([me = Ref(this)] { if (auto *n = static_cast<FieldNode *>(me.get())) n->tellCaret(); });
    }
    void tellCaret() {
        asked = false;
        if (!entered || !(hears & HEAR_CARET)) return;
        const Rect c = sheet().caret(ed.caret(), ed.upper());
        const Point o = origin();
        Bytes b;
        b.u32(bytesBefore(ed.value(), ed.from())); b.u32(bytesBefore(ed.value(), ed.to()));
        b.f32(c.x + o.x); b.f32(c.y + o.y); b.f32(c.h); b.f32(frame.w);
        if (b.b == toldCaret) return;
        toldCaret = b.b;
        emit(slot, 2702, 0, b);
    }
    void allow() {
        const bool was = std::exchange(ed.readOnly, off || asks.flags & I_READ_ONLY);
        if (ed.readOnly) typing.finish();
        if (active && was != ed.readOnly) typing.focus(!ed.readOnly);
        typing.renewed();
        redraw();
    }
    int scope() const {
        if (ed.secret || asks.fill == 3 || asks.fill == 4) return IS_PASSWORD;
        switch (asks.keyboard) {
            case 1: return IS_EMAIL_SMTPEMAILADDRESS;
            case 2: return IS_URL;
            case 3: return IS_DIGITS;
            case 4: case 5: return IS_NUMBER;
            case 6: return IS_TELEPHONE_FULLTELEPHONENUMBER;
            case 7: return IS_ALPHANUMERIC_HALFWIDTH;
        }
        return asks.fill == 2 ? IS_LOGINNAME : asks.fill == 5 ? IS_DIGITS : asks.returns == 4 ? IS_SEARCH : asks.returns == 5 ? IS_CHAT : IS_DEFAULT;
    }
    bool pasteFiles() {
        if (!(hears & HEAR_PASTE)) return false;
        return tellFiles(pastedFiles());
    }
    bool tellFiles(const std::vector<std::string> &files) {
        const Ref me(this);
        for (auto &f : files) if (me) emit(slot, 2703, 0, f);
        return !files.empty();
    }
    void submit() { const Ref me(this); typing.finish(); if (me) event(EV_SUBMIT, slot); }

    // ---- Where the words are

    /// The room for the words, in the node's points.
    Rect room() const { return {asks.l, asks.t, std::max(frame.w - asks.l - asks.r, 1.f), std::max(frame.h - asks.t - asks.b, 1.f)}; }
    Sheet &sheet() {
        if (std::exchange(restyle, false)) {
            VeinText t = given;
            Words w = read(t, styleOf(this));
            laid.look(w, ed.secret);
        }
        laid.room(room().w, !ed.line);
        if (std::exchange(rewrite, false)) laid.write(ed.value());
        return laid;
    }
    /// The top left of the words, in the node's points.
    Point origin() {
        const Rect r = room();
        const Size s = sheet().size();
        // A line stands in the middle, whatever the height.
        return {r.x - scroll.x, (ed.line ? r.y + std::floor((r.h - s.h) / 2) : r.y) - scroll.y};
    }
    Point inText(Point p) { const Point o = origin(); return {p.x - o.x, p.y - o.y}; }
    Rect inWindow(Rect r) const {
        const Matrix m = toWindow();
        const Point a = through(m, {r.x, r.y}), b = through(m, {r.x + r.w, r.y + r.h});
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)};
    }
    float caretWidth() const {
        DWORD w = 1;
        SystemParametersInfoW(SPI_GETCARETWIDTH, 0, &w, 0);
        const Window *in = window();
        return float(std::max<DWORD>(w, 1)) / (in ? in->scale() : 1);
    }
    Point furthest() {
        const Rect r = room();
        const Size s = sheet().size();
        return ed.line ? Point{std::max(s.w + 1 - r.w, 0.f), 0} : Point{0, std::max(s.h + asks.t + asks.b - frame.h, 0.f)};
    }
    void clampScroll() { const Point m = furthest(); scroll = {std::clamp(scroll.x, 0.f, m.x), std::clamp(scroll.y, 0.f, m.y)}; }
    /// The beginning shows, wherever the text begins.
    void rest() { scroll = {ed.line && sheet().runsBack(0) ? furthest().x : 0, 0}; }
    /// Has the area or field show a place, and with `around` also the scroll views it lies in.
    void showPlace(uint32_t at, bool around, bool upper = false) {
        stopFrames(gliding); gliding = 0;
        Sheet &s = sheet();
        const Rect r = room(), c = s.caret(at, upper);
        const Point was = scroll;
        if (ed.line) {
            if (c.x < scroll.x) scroll.x = c.x;
            else if (c.x + caretWidth() > scroll.x + r.w) scroll.x = c.x + caretWidth() - r.w;
        } else {
            const Page::Line l = s.lineBox(at, upper);
            // With the room above the first line and below the last.
            const float top = l.top, low = l.top + l.height + asks.t + asks.b;
            if (low > scroll.y + frame.h) scroll.y = low - frame.h;
            if (top < scroll.y) scroll.y = top;
        }
        clampScroll();
        if (scroll.x != was.x || scroll.y != was.y) { redraw(); typing.placed(); seen(); }
        if (!around) return;
        const Point o = origin();
        showPart(this, {std::clamp(c.x + o.x, 0.f, frame.w), std::clamp(c.y + o.y, 0.f, frame.h), 1, c.h});
    }
    void follow(bool around) { showPlace(ed.caret(), around && active, ed.upper()); }

    // ---- The bar of an area

    bool scrolls() { return !ed.line && furthest().y > 0.5f; }
    Rect thumb() {
        const float most = furthest().y, way = frame.h - 4, h = std::max(way * frame.h / (frame.h + most), 24.f), w = overIt || grabbing ? FAT : THICK;
        return {frame.w - w - 3, 2 + (way - h) * (most > 0 ? scroll.y / most : 0), w, h};
    }
    bool overBar(Point p) { return p.x >= frame.w - BAR && p.x < frame.w && scrolls(); }
    /// The bar shows for a while.
    void seen() { barUntil = now() + 1200; vein::cancel(fading); fading = after(1250, [me = Ref(this)] { if (auto *n = static_cast<FieldNode *>(me.get())) { n->fading = 0; n->redraw(); } }); }
    uint32_t rolls() override { return scrolls() ? 2 : 0; }
    void rolled(float by, bool finger) {
        const float from = gliding ? goal : scroll.y;
        goal = std::clamp(from - by, 0.f, furthest().y);
        seen();
        if (finger || reduceMotion() || std::abs(by) < 12) { stopFrames(gliding); gliding = 0; scroll.y = goal; redraw(); typing.placed(); return; }
        if (gliding) return;
        gliding = frames([me = Ref(this), last = now()](double t) mutable {
            auto *n = static_cast<FieldNode *>(me.get());
            if (!n) return false;
            const float share = 1 - std::exp(-float(t - last) / 45);
            last = t;
            n->goal = std::min(n->goal, n->furthest().y);
            n->scroll.y += (n->goal - n->scroll.y) * share;
            const bool there = std::abs(n->goal - n->scroll.y) < 0.5f;
            if (there) { n->scroll.y = n->goal; n->gliding = 0; }
            n->redraw();
            n->typing.placed();
            return !there;
        });
    }

    // ---- The caret

    void stopBlinking() { vein::cancel(blinking); blinking = 0; }
    /// The caret shows, and begins to blink anew.
    void wake() {
        stopBlinking();
        lit = true;
        const UINT ms = GetCaretBlinkTime();
        if (!active || !ms || ms == INFINITE) return;
        DWORD ends = 5000;
        SystemParametersInfoW(SPI_GETCARETTIMEOUT, 0, &ends, 0);
        blinking = every(ms, [me = Ref(this), until = now() + ends] {
            auto *n = static_cast<FieldNode *>(me.get());
            if (!n) return;
            n->lit = !n->lit || now() > until; // it rests after a while, as Windows' own
            if (n->lit && now() > until) n->stopBlinking();
            n->redraw();
        });
    }
    /// A caret of Windows' own that nobody sees, for the magnifier and others that follow it.
    void mirrorCaret(Rect c) {
        Window *w = active ? window() : nullptr;
        const HWND h = w ? w->hwnd() : nullptr;
        if (!h || GetFocus() != h) return;
        const Rect r = inWindow(c);
        const RECT px{LONG(std::lround(r.x * w->scale())), LONG(std::lround(r.y * w->scale())), 0, std::max(LONG(std::lround(r.h * w->scale())), 1l)};
        if (caretOf != h || caretAt.bottom != px.bottom) { CreateCaret(h, nullptr, 1, int(px.bottom)); caretOf = h; caretAt = {-1, -1, 0, px.bottom}; }
        if (caretAt.left != px.left || caretAt.top != px.top) { SetCaretPos(int(px.left), int(px.top)); caretAt = px; }
    }

    // ---- Spelling, in areas that said something of themselves and nothing against it

    bool spells() const { return !ed.line && asks.told && !(asks.flags & (I_NO_CORRECTIONS | I_SECURE | I_READ_ONLY)) && !off; }
    void check() {
        vein::cancel(checking);
        checking = spells() ? after(400, [me = Ref(this)] { if (auto *n = static_cast<FieldNode *>(me.get())) { n->checking = 0; n->lookAt(); } }) : 0;
        if (!checking) wrong.clear();
    }
    void lookAt() {
        Sheet &s = sheet();
        std::unordered_map<std::wstring, std::vector<std::pair<uint32_t, uint32_t>>> now;
        for (size_t i = 0; i < s.parts().size(); i++) {
            const std::wstring text(s.textOf(i));
            if (text.empty() || text.size() > 20000 || now.count(text)) continue;
            if (auto had = wrong.find(text); had != wrong.end()) { now.insert(wrong.extract(had)); continue; }
            now[text];
            spell(text, [me = Ref(this), text](auto found) {
                auto *n = static_cast<FieldNode *>(me.get());
                if (!n || found.empty()) return;
                if (auto at = n->wrong.find(text); at != n->wrong.end()) { at->second = std::move(found); n->redraw(); }
            });
        }
        wrong = std::move(now);
        redraw();
    }
    /// Calls `each` with the misspelled words, by their places in the whole. The one being typed is not one yet.
    template <class F> void misspelled(float top, float bottom, F each) {
        if (wrong.empty()) return;
        Sheet &s = sheet();
        const auto &parts = s.parts();
        for (size_t i = 0; i < parts.size(); i++) {
            if (parts[i].top > bottom) break;
            if (i + 1 < parts.size() && parts[i + 1].top < top) continue;
            const auto found = wrong.find(std::wstring(s.textOf(i)));
            if (found == wrong.end()) continue;
            for (auto [at, n] : found->second) {
                const uint32_t from = parts[i].from + at, to = from + n;
                if (!(active && !ed.selects() && ed.caret() > from && ed.caret() <= to)) each(from, to);
            }
        }
    }

    // ---- The menu

    void menuAt(Point p, bool byKey) {
        std::vector<menu::Item> first;
        const uint32_t at = byKey ? ed.caret() : sheet().hit(inText(p));
        uint32_t from = 0, to = 0;
        if (wrong.size()) for (auto &part : sheet().parts()) if (at >= part.from && at <= part.from + part.length)
            if (auto found = wrong.find(ed.value().substr(part.from, part.length)); found != wrong.end())
                for (auto [a, n] : found->second) if (at >= part.from + a && at <= part.from + a + n) { from = part.from + a; to = from + n; }
        if (from < to && !ed.readOnly) {
            const std::wstring word = ed.value().substr(from, to - from);
            const Ref me(this);
            for (auto &c : corrections(word)) first.push_back(menu::item(narrow(c), {}, [=] {
                auto *n = static_cast<FieldNode *>(me.get());
                if (n && n->ed.value().compare(from, to - from, word) == 0 && n->ed.replace(from, to, c)) n->edited();
            }));
            if (!first.empty()) first.push_back(menu::line());
            static const char *const LEARN[] = {"Add to dictionary", "辞書に追加", "添加到词典", "新增至字典", "사전에 추가", "Zum Wörterbuch hinzufügen", "Ajouter au dictionnaire", "Agregar al diccionario", "Adicionar ao dicionário", "Добавить в словарь", "Aggiungi al dizionario"};
            first.push_back(menu::item(LEARN[speaks()], {}, [=] { learn(word); if (auto *n = static_cast<FieldNode *>(me.get())) { n->wrong.clear(); n->check(); } }));
        }
        actMenu(*this, *this, p, byKey, std::move(first));
    }

    // ---- Dragging text in and out

    void dropAt(int64_t place) { if (place != dropPlace) { dropPlace = place; redraw(); } }
    uint32_t dragged(const drag::Over &o) {
        const bool own = o.from == this;
        if (ed.readOnly || off) { dropAt(-1); return drag::NONE; }
        const bool files = hears & HEAR_PASTE && o.what.has("public.file-url");
        if (!files && !o.what.has("public.utf8-plain-text")) { dropAt(-1); return drag::NONE; }
        if (!files) dropAt(sheet().hit(inText(o.at)));
        const uint32_t wish = own && !(o.mods & M_CTRL) ? drag::MOVE : drag::COPY;
        return o.allowed & wish ? wish : o.allowed & drag::COPY ? drag::COPY : o.allowed & drag::MOVE;
    }
    uint32_t dropped(const drag::Over &o) {
        const uint32_t how = dragged(o);
        dropAt(-1);
        if (how == drag::NONE) return how;
        if (hears & HEAR_PASTE) if (auto files = o.what.files(); !files.empty()) {
            tellFiles(files);
            return drag::COPY;
        }
        auto s = o.what.text();
        if (!s) return drag::NONE;
        typing.finish();
        uint32_t at = sheet().hit(inText(o.at));
        std::wstring words = wide(*s);
        const Ref me(this);
        if (o.from == this && how == drag::MOVE) {
            carried = false; // moved here, and not by who carried it
            const uint32_t a = ed.from(), b = ed.to();
            if (at >= a && at <= b) return how;
            // One step of undo for both.
            ed.begin();
            ed.replace(a, b, {});
            if (at > b) at -= b - a;
            ed.replace(at, at, words);
            ed.end();
        } else if (!ed.replace(at, at, words)) return drag::NONE;
        ed.select(at, ed.caret());
        edited();
        if (me.get() == this) if (Window *w = window()) w->focus(this);
        return how;
    }
    void carryOff() {
        carried = true;
        const std::string words = narrow(ed.selected());
        VeinCarryText(this, words.data(), words.size(), ed.readOnly ? drag::COPY : drag::COPY | drag::MOVE);
    }
    void carriedOff(uint32_t how) { if (std::exchange(carried, false) && how == drag::MOVE && ed.replace(ed.from(), ed.to(), {})) edited(); }

    /// The color of its words.
    VeinColor ink() const {
        VeinColor fg = given.fg, looked;
        if (off) return {3, 3};
        if (tint(this, looked)) return looked;
        return fg.light || fg.dark ? fg : VeinColor{1, 1};
    }
    void drawBox(Draw &d);
    void drawMarks(Draw &d, Point o, float top, float bottom);

    Asks asks;
    VeinText given{};
    std::wstring value, known, hint; // the app's value, the last one either side told the other, and the placeholder
    Page hinted;
    Sheet laid;
    Point scroll;
    bool restyle = true, rewrite = true, off = false;
    // `entered`: it has the focus of its window. `active`: that window has the keyboard too.
    bool entered = false, active = false, fresh = false, waiting = false, composing = false, asked = false;
    bool wants = false;
    uint32_t wantFrom = 0, wantTo = 0, hears = 0;
    std::string toldCaret;
    uint32_t markFrom = 0, markTo = 0;
    std::vector<Clause> clauses;
    wchar_t high = 0; // the first half of a character that comes in two
    // The pointer
    enum { NOT, SELECTS, LIFTS, BARS, MENU } held = NOT;
    Point pointer, began;
    bool pointed = false; // the pointer is over it
    bool overIt = false, grabbing = false, carried = false;
    float grab = 0, goal = 0;
    double barUntil = 0;
    int64_t dropPlace = -1;
    Timer blinking = 0, pulling = 0, checking = 0, fading = 0;
    Ticket gliding = 0;
    bool lit = true;
    HWND caretOf = nullptr;
    RECT caretAt{};
    std::unordered_map<std::wstring, std::vector<std::pair<uint32_t, uint32_t>>> wrong; // of each paragraph
};

// ---- Drawing

/// The box of Windows 11's own fields: a thin border with a stronger line below, which takes the accent with the focus.
void FieldNode::drawBox(Draw &d) {
    const bool entered = this->entered && !d.paper;
    const D2D1_RECT_F all{0, 0, frame.w, frame.h};
    const float dot = 1 / d.scale, half = dot / 2;
    const bool night = dark();
    const VeinColor back = off ? VeinColor{8, 8} : entered ? night ? VeinColor{5, 5} : VeinColor{6, 6} : night ? VeinColor{8, 8} : VeinColor{6, 6};
    D2D1_COLOR_F fill = vein::color(back);
    if (!off && !entered && pointed) fill = night ? D2D1::ColorF(0xFFFFFF, 0.084f) : D2D1::ColorF(0xF9F9F9, 0.9f);
    d.dc->FillRoundedRectangle(D2D1::RoundedRect(all, 4, 4), brush(fill));
    d.dc->DrawRoundedRectangle(D2D1::RoundedRect({half, half, frame.w - half, frame.h - half}, 4, 4), brush(VeinColor{7, 7}), dot);
    if (off) return;
    const float line = entered ? 2.f : 1.f;
    d.dc->PushAxisAlignedClip({0, frame.h - line, frame.w, frame.h}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    d.dc->FillRoundedRectangle(D2D1::RoundedRect(all, 4, 4), brush(entered ? VeinColor{4, 4} : VeinColor{3, 3}));
    d.dc->PopAxisAlignedClip();
}
static void wave(ID2D1DeviceContext *dc, float x, float to, float y, float dot, ID2D1Brush *b) {
    const float step = 2;
    bool up = true;
    for (; x < to; x += step, up = !up) {
        const float end = std::min(x + step, to), rise = (end - x) * 0.9f;
        dc->DrawLine({x, up ? y + 1 : y - 0.8f}, {end, up ? y + 1 - rise : y - 0.8f + rise}, b, std::max(dot, 1.f));
    }
}
void FieldNode::drawMarks(Draw &d, Point o, float top, float bottom) {
    const float dot = 1 / d.scale;
    const auto under = [&](uint32_t from, uint32_t to, Clause::Line line, float thick, D2D1_COLOR_F c) {
        for (Rect r : sheet().rects(from, to, top, bottom)) {
            const float x = o.x + r.x + dot, end = o.x + r.x + r.w - dot, y = std::round((o.y + r.y + r.h - thick / 2 - dot) * d.scale) / d.scale;
            auto *b = brush(c);
            if (line == Clause::WAVY) { wave(d.dc, x, end, y - 1, dot, b); continue; }
            if (line == Clause::SOLID) { d.dc->FillRectangle({x, y - thick / 2, end, y + thick / 2}, b); continue; }
            const float on = line == Clause::DOTTED ? thick : 4 * thick, step = line == Clause::DOTTED ? 2 * thick : 6 * thick;
            for (float at = x; at < end; at += step) d.dc->FillRectangle({at, y - thick / 2, std::min(at + on, end), y + thick / 2}, b);
        }
    };
    if (!ed.readOnly) misspelled(top, bottom, [&](uint32_t a, uint32_t b) { under(a, b, Clause::WAVY, 1, vein::color(VeinColor{11, 11})); });
    if (!composing) return;
    const D2D1_COLOR_F fg = vein::color(ink());
    // Without a word from the input method, the whole of it has one line.
    if (clauses.empty()) { under(markFrom, markTo, Clause::DOTTED, std::max(dot, 1.f), fg); return; }
    for (const Clause &c : clauses) {
        if (c.back && c.ink) sheet().over(d, o, c.at, c.at + c.length, *c.back, *c.ink);
        if (c.line != Clause::NONE) under(c.at, c.at + c.length, c.line, c.bold ? 2.f : std::max(dot, 1.f), c.rule ? *c.rule : c.back && c.ink ? *c.ink : fg);
    }
}
void FieldNode::draw(Draw &d) {
    if (!(asks.flags & I_PLAIN)) drawBox(d);
    Sheet &s = sheet();
    const Rect r = room();
    const Point o = origin();
    const float top = -o.y, bottom = frame.h - o.y, w = caretWidth();
    // A caret at either end may stand out a little.
    const D2D1_RECT_F clip = ed.line ? D2D1_RECT_F{r.x - 1, 0, r.x + r.w + 1 + w, frame.h} : D2D1_RECT_F{0, asks.flags & I_PLAIN ? 0.f : 1.f, frame.w, frame.h - (asks.flags & I_PLAIN ? 0.f : 2.f)};
    d.dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (ed.value().empty() && !hint.empty()) {
        if (!hinted.layout) {
            Words t = read(given, styleOf(this));
            t.text = hint;
            t.lines = ed.line ? 1 : 0;
            hinted = set(t, r.w, ed.line ? -1 : std::max(r.h, 1.f));
        }
        hinted.draw(d, {r.x, ed.line ? r.y + std::floor((r.h - hinted.used().h) / 2) : r.y - scroll.y}, off ? VeinColor{3, 3} : clear(asks.hint) ? VeinColor{2, 2} : asks.hint);
    }
    const Page::Chosen c{ed.from(), ed.to(), asks.selection, false, active};
    s.draw(d, o, top, bottom, ink(), entered && ed.selects() && !composing && !d.paper ? &c : nullptr);
    if (!d.paper) drawMarks(d, o, top, bottom);
    const float dot = 1 / d.scale;
    auto bar = [&](Rect at, VeinColor color) {
        const float x = std::round((o.x + at.x) * d.scale) / d.scale;
        d.dc->FillRectangle({x, o.y + at.y, x + std::max(w, dot), o.y + at.y + at.h}, brush(color));
    };
    if (dropPlace >= 0) bar(s.caret(uint32_t(dropPlace)), {4, 4});
    if (active && !d.paper) {
        const Rect at = s.caret(ed.caret(), ed.upper());
        if (lit && dropPlace < 0 && !ed.selects() && !ed.readOnly && !(asks.flags & I_NO_CARET)) bar(at, clear(asks.caret) ? VeinColor{1, 1} : asks.caret);
        if (!d.picture) mirrorCaret({at.x + o.x, at.y + o.y, 0, at.h});
    }
    d.dc->PopAxisAlignedClip();
    if (!ed.line && !d.paper && (overIt || grabbing || now() < barUntil) && scrolls()) {
        const Rect t = thumb();
        d.dc->FillRoundedRectangle(D2D1::RoundedRect(t.d2d(), t.w / 2, t.w / 2), brush(VeinColor{3, 3}));
    }
}

// ---- The focus

void FieldNode::focus(bool on, Focused how) {
    const Ref me(this);
    Window *w = window();
    active = on;
    if (!on) {
        typing.focus(false);
        if (me.get() != this) return;
        stopBlinking();
        vein::cancel(pulling); pulling = 0;
        if (std::exchange(caretOf, nullptr)) DestroyCaret();
        redraw();
        // The window alone went to the back: it is still here that is typed in when it comes back.
        if (w && w->focused() == this) return;
        if (!std::exchange(entered, false)) return;
        fresh = false;
        ed.seal();
        if (ed.line) { rest(); }
        if (hears & HEAR_EDIT) emit(slot, 2701, 0);
        return;
    }
    const bool came = !std::exchange(entered, true);
    // Tab selects what is in a field, as in all of Windows.
    if ((how == Focused::Next || how == Focused::Previous) && ed.line) { ed.selectAll(); movedCaret(); }
    if (came) { toldCaret.clear(); fresh = asks.flags & I_SELECT_ALL; if (!held) pick(); }
    if (!ed.readOnly) typing.focus(true);
    wake();
    redraw();
    if (!came) return;
    if (how != Focused::Clicked) follow(false);
    post([me] {
        auto *n = static_cast<FieldNode *>(me.get());
        if (!n || !n->entered) return;
        n->pick();
        if (!n->held) n->pressedOnce();
        n->movedCaret();
    });
    if (hears & HEAR_EDIT) emit(slot, 2701, 1);
}

// ---- Keys and letters

bool FieldNode::key(const Key &k) {
    if (!k.down) return false;
    const bool ctrl = k.mods & M_CTRL, alt = k.mods & M_ALT, shift = k.mods & M_SHIFT;
    if (k.vk == VK_APPS || (k.vk == VK_F10 && k.mods == M_SHIFT)) {
        const Rect c = sheet().caret(ed.caret(), ed.upper());
        const Point o = origin();
        post([me = Ref(this), p = Point{std::clamp(c.x + o.x, 0.f, frame.w), std::clamp(c.y + o.y + c.h, 0.f, frame.h)}] { if (auto *n = static_cast<FieldNode *>(me.get())) n->menuAt(p, true); });
        return true;
    }
    if (k.vk == VK_RETURN) {
        if (k.mods & M_WIN || (ctrl && alt)) return false;
        const uint32_t how = asks.enter;
        if (ctrl) {
            if (how != ENTER_COMMAND) return false;
            submit();
            return true;
        }
        if (!ed.line && (shift || alt || how == ENTER_AUTO || how == ENTER_NEWLINE || how == ENTER_COMMAND)) {
            typing.finish();
            if (ed.type(L"\n")) edited();
            return !ed.readOnly;
        }
        if (how == ENTER_NEWLINE || how == ENTER_COMMAND) return true;
        const Ref me(this);
        submit();
        if (how == ENTER_LEAVE && me.get() == this) if (Window *w = window(); w && w->focused() == this) w->focus(nullptr);
        return true;
    }
    // A key that is the text's own ends what is being composed; an input method takes those it wants before.
    if (composing && (ctrl || k.vk == VK_BACK || k.vk == VK_DELETE || (k.vk >= VK_PRIOR && k.vk <= VK_DOWN))) typing.finish();
    return ed.key(k);
}
bool FieldNode::message(UINT msg, WPARAM w, LPARAM, LRESULT &result) {
    std::wstring s;
    switch (msg) {
        case WM_CHAR: {
            const wchar_t c = wchar_t(w);
            if (IS_HIGH_SURROGATE(c)) { high = c; return true; }
            if (IS_LOW_SURROGATE(c)) { if (!high) return true; s += high; }
            high = 0;
            // Return and the others below a space are keys. A line break of a paste by some tool comes as one of them too.
            if (c < ' ' && !(c == '\n' && !ed.line)) return true;
            if (c == 0x7F) return true;
            s += c;
            break;
        }
        case WM_UNICHAR:
            result = TRUE;
            if (w == UNICODE_NOCHAR) return true;
            if (w >= 0x10000) { s += wchar_t(0xD7C0 + (w >> 10)); s += wchar_t(0xDC00 + (w & 0x3FF)); } else s += wchar_t(w);
            break;
        default:
            typing.message(msg);
            return false;
    }
    typing.finish();
    hidePointer();
    if (ed.type(s)) edited();
    return true;
}

// ---- The pointer

bool FieldNode::press(const Press &p) {
    pointer = p.at;
    if (off) return false;
    switch (p.phase) {
        case P_HOVER: case P_LEAVE: {
            if (const bool in = p.phase == P_HOVER; in != pointed) { pointed = in; if (!(asks.flags & I_PLAIN)) redraw(); }
            const bool over = p.phase == P_HOVER && overBar(p.at);
            if (over != overIt) { overIt = over; if (!over) seen(); redraw(); }
            return p.phase == P_HOVER;
        }
        case P_WHEEL:
            if (!scrolls() || p.delta.y == 0) return false;
            rolled(p.delta.y, p.hand);
            return true;
        case P_DOWN: {
            if (p.button > 1) return false;
            if (p.button == 0 && overBar(p.at)) {
                const Rect t = thumb();
                grabbing = true;
                held = BARS;
                // Beside the thumb it jumps there.
                grab = p.at.y >= t.y && p.at.y < t.y + t.h ? p.at.y - t.y : t.h / 2;
                redraw();
                return press({P_MOVE, p.at, {}, 0, 0, 0}), true;
            }
            typing.finish();
            const Point q = inText(p.at);
            const auto chosenAt = sheet().rects(ed.from(), ed.to());
            const bool on = ed.selects() && entered && std::any_of(chosenAt.begin(), chosenAt.end(), [&](const Rect &r) { return r.contains(q); });
            began = p.at;
            if (p.button == 1) { held = MENU; if (!on) ed.press(q, 1, false); return true; }
            // What is selected may be on its way to elsewhere.
            if (on && p.clicks == 1 && !(p.mods & M_SHIFT) && !ed.secret) { held = LIFTS; return true; }
            held = SELECTS;
            ed.press(q, p.clicks, p.mods & M_SHIFT);
            return true;
        }
        case P_MOVE:
            if (held == BARS) {
                const Rect t = thumb();
                const float way = frame.h - 4 - t.h;
                scroll.y = way > 0 ? std::clamp((p.at.y - grab - 2) / way, 0.f, 1.f) * furthest().y : 0;
                redraw();
                typing.placed();
            } else if (held == LIFTS) {
                if (std::abs(p.at.x - began.x) < 4 && std::abs(p.at.y - began.y) < 4) return true;
                held = NOT;
                carryOff();
            } else if (held == SELECTS) {
                ed.drag(inText(p.at));
                // Outside it goes on while the pointer rests.
                const bool out = ed.line ? p.at.x < 0 || p.at.x > frame.w : p.at.y < 0 || p.at.y > frame.h;
                if (out && !pulling) pulling = every(30, [me = Ref(this)] { if (auto *n = static_cast<FieldNode *>(me.get()); n && n->held == SELECTS) n->ed.drag(n->inText(n->pointer)); });
                else if (!out) { vein::cancel(pulling); pulling = 0; }
            }
            return true;
        case P_UP: case P_CANCEL: {
            const auto was = std::exchange(held, NOT);
            vein::cancel(pulling); pulling = 0;
            if (was == BARS) { grabbing = false; seen(); redraw(); }
            if (p.phase == P_CANCEL) return true;
            if (was == LIFTS) ed.press(inText(p.at), 1, false);
            if (was == SELECTS || was == LIFTS) pressedOnce();
            if (was == MENU) post([me = Ref(this), at = p.at] { if (auto *n = static_cast<FieldNode *>(me.get())) n->menuAt(at, false); });
            return true;
        }
    }
    return false;
}

static FieldNode *fieldOf(Node *n) { return dynamic_cast<FieldNode *>(n); }

VEIN_LOAD {
    auto make = [](uint32_t slot, bool line) -> Node * { auto *n = new FieldNode(line); n->slot = slot; n->takeDrops(); return n; };
    onKind(K_FIELD, [=](uint32_t slot, uint32_t) { return make(slot, true); });
    onKind(K_AREA, [=](uint32_t slot, uint32_t) { return make(slot, false); });
    onFacet(171, [](uint32_t, Node *n, Reader r) { if (auto *f = fieldOf(n)) f->ask(r); });
    // The value of the same batch is there by the time the selection is made.
    onFacet(172, [](uint32_t, Node *n, Reader r) {
        if (!fieldOf(n)) return;
        const bool on = r.has();
        const uint32_t from = r.u32(), to = r.u32();
        afterCommit([=, me = Ref(n)] { if (auto *f = fieldOf(me.get())) f->choose(on, from, to); });
    });
    onFacet(173, [](uint32_t, Node *n, Reader r) { if (auto *f = fieldOf(n)) f->hear(r.u32()); });
}
}
