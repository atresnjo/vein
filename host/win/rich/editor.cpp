// The editor: what the document says and what is told to it, by the rules of base/rich_view.blood; where the views in the
// text go; the caret; and drawing. Letters typed within a paragraph go in at once and are told with a number, and until the
// document has counted that number, what it says of the text is not looked at.
#include "editor.h"
#include "../text/spell.h"
#include <algorithm>
#include <cmath>

namespace vein::rich {

static const uint32_t NOWHERE = 0xffffffff;
/// Of all editors, so that one that comes back does not count again.
static uint32_t edits;

// ---- The nodes around it

/// The view of an atom, `rich_node`: its size is Blood's, its place that of the atom in the text.
struct Room final : Node {
    uint32_t number = 0;
    Point place;
    RichEditor *editor() const { auto *o = dynamic_cast<Over *>(parent); return o ? o->editor : nullptr; }
    bool hits(Point) override { return false; }
    void args(Reader r) override { number = r.u32(); if (auto *e = editor()) e->later(); }
    void setFrame(Rect r, bool) override {
        const bool sized = r.w != frame.w || r.h != frame.h;
        Node::setFrame({place.x, place.y, r.w, r.h}, false);
        if (sized) if (auto *e = editor()) e->later();
    }
    void move(Point p) { place = p; Node::setFrame({p.x, p.y, frame.w, frame.h}, false); }
    void show(bool on) { if (hidden != on) return; if (on) { hidden = false; redraw(); } else { redraw(); hidden = true; } }
};
/// Something of the app's over the text, `rich_spot`: at a place of it, or where Blood puts it.
struct Beside final : Node {
    int64_t at = -1;
    bool line = false;
    Point place;
    RichEditor *editor() const { auto *o = dynamic_cast<Over *>(parent); return o ? o->editor : nullptr; }
    bool hits(Point) override { return false; }
    void args(Reader r) override {
        at = -1;
        if (r.has() && r.at + 8 <= r.end) { at = r.u32(); line = r.flag(); }
        if (auto *e = editor()) e->later();
    }
    void setFrame(Rect r, bool animate) override { if (at < 0) Node::setFrame(r, animate); else Node::setFrame({place.x, place.y, r.w, r.h}, false); }
    void move(Point p) { place = p; Node::setFrame({p.x, p.y, frame.w, frame.h}, false); }
};

RichEditor::RichEditor() : ed(*this), in(*this), reads(*this), typing(in), content(*new Over), caretSign(new Sign), grip(new Sign), gap(new Sign), bar(new Sign) {
    content.parent = this;
    content.editor = this;
    for (Sign *s : {gap, caretSign, grip, bar}) { s->hidden = true; putIn(s, &content); }
    caretSign->paint = [this](Draw &d) {
        if (d.paper) return;
        d.dc->FillRectangle({0, 0, caretSign->drawn.w, caretSign->drawn.h}, brush(dropPlace >= 0 ? VeinColor{4, 4} : clear(look.caret) ? VeinColor{1, 1} : look.caret));
    };
    gap->paint = [this](Draw &d) { if (!d.paper) d.dc->FillRectangle({0, 0, gap->drawn.w, gap->drawn.h}, brush(VeinColor{4, 4})); };
    grip->paint = [this](Draw &d) {
        if (d.paper) return;
        const Point c{grip->drawn.w / 2 - 3.5f, grip->drawn.h / 2 - 6};
        for (int x = 0; x < 2; x++) for (int y = 0; y < 3; y++) d.dc->FillEllipse({{c.x + float(x) * 5 + 1.25f, c.y + float(y) * 5 + 1.25f}, 1.25f, 1.25f}, brush(VeinColor{3, 3}));
    };
    bar->paint = [this](Draw &d) {
        if (d.paper || !scrolls() || !(overIt || hold == BARS || now() < barUntil)) return;
        const Rect t = thumb();
        d.dc->FillRoundedRectangle(D2D1::RoundedRect({t.x - (frame.w - BAR), t.y, t.x - (frame.w - BAR) + t.w, t.y + t.h}, t.w / 2, t.w / 2), brush(VeinColor{3, 3}));
    };
    story.sizeOf = [this](uint32_t number) {
        for (Node *c : content.children) if (auto *r = dynamic_cast<Room *>(c); r && r->number == number) return Size{r->frame.w, r->frame.h};
        return Size{};
    };
}
RichEditor::~RichEditor() {
    vein::cancel(blinking); vein::cancel(pulling); vein::cancel(checking); vein::cancel(fading);
    stopFrames(gliding);
    if (caretOf) DestroyCaret();
}

// ---- Telling the document

void RichEditor::say(uint32_t code, float b, std::string_view body) {
    if (left) return;
    // In the order they were said, also when only the first had to wait.
    if (!quiet && !saying) { emit(slot, code, b, body); return; }
    saying++;
    post([me = Ref(this), code, b, body = std::string(body)] {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n) return;
        n->saying--;
        if (!n->left) emit(n->slot, code, b, body);
    });
}
Bytes RichEditor::head() const { Bytes b; b.u32(rev); b.u32(sent); return b; }
Bytes RichEditor::headWithSelection() const { Bytes b = head(); b.u32(ed.anchor()); b.u32(ed.caret()); return b; }
void RichEditor::tellEdit(uint32_t at, uint32_t length, std::wstring_view with, bool own) {
    sent = ++edits;
    Bytes b = head();
    b.u32(at); b.u32(length);
    b.u32(own ? ed.anchor() : NOWHERE); b.u32(own ? ed.caret() : NOWHERE);
    b.str(narrow(with));
    say(6500, 0, b);
}
void RichEditor::tellKey(std::string_view name) {
    const Ref me(this);
    flush();
    if (me.get() != this) return;
    Bytes b = headWithSelection();
    b.str(name);
    say(6501, 0, b);
}
void RichEditor::tellPlace(uint32_t code, uint32_t at) {
    const Ref me(this);
    flush();
    if (me.get() != this) return;
    Bytes b = head();
    b.u32(at);
    say(code, 0, b);
}
void RichEditor::tellSelection() {
    told = {ed.anchor(), ed.caret()};
    const Rect r = story.box(ed.from(), ed.to());
    // In the points of what the views over the text are in.
    toldBox = {r.x + look.l, r.y + look.t, r.w, r.h};
    Bytes b = headWithSelection();
    b.f32(toldBox.x); b.f32(toldBox.y); b.f32(toldBox.w); b.f32(toldBox.h);
    say(6502, 0, b);
}
void RichEditor::tellPaste(bool plain, const Taken &t) {
    const Ref me(this);
    flush();
    if (me.get() != this) return;
    Bytes b = headWithSelection();
    b.u32(plain); b.str(t.own); b.str(t.html); b.str(t.text);
    b.u32(uint32_t(t.files.size()));
    for (auto &f : t.files) b.str(f);
    say(6503, 0, b);
}
void RichEditor::tellCopy(bool cut) {
    const Ref me(this);
    flush();
    if (me.get() == this) say(6507, cut && !ed.readOnly ? 1.f : 0.f, headWithSelection());
}
void RichEditor::tellMove(uint32_t from, uint32_t to, uint32_t at, bool again) {
    const Ref me(this);
    flush();
    if (me.get() != this) return;
    Bytes b = head();
    b.u32(from); b.u32(to); b.u32(at); b.u32(again);
    say(6510, 0, b);
}
void RichEditor::tellShift(uint32_t at, int64_t to) {
    const Ref me(this);
    flush();
    if (me.get() != this) return;
    Bytes b = head();
    b.u32(at); b.u32(to < 0 ? NOWHERE : uint32_t(to));
    say(6511, 0, b);
}
void RichEditor::tellClick(uint32_t at, uint32_t clicks, uint32_t mods) {
    const Ref me(this);
    flush();
    if (me.get() != this) return;
    Bytes b = head();
    b.u32(at); b.u32(std::max(clicks, 1u));
    b.u32((mods & M_CTRL ? 1u : 0u) | (mods & M_SHIFT ? 2u : 0u) | (mods & M_ALT ? 4u : 0u));
    say(7600, 0, b);
}
void RichEditor::tellReach(Point p) {
    const Point q = inText(p);
    Bytes b;
    b.f32(q.x); b.f32(q.y);
    say(6513, 0, b);
}
void RichEditor::flush() {
    if (!dirty || composing) return;
    dirty = false;
    const std::wstring &now = ed.value();
    const size_t behind = now.size() - std::min<size_t>(ed.to(), now.size());
    const text::Change c = text::difference(known, now, uint32_t(known.size() - std::min(behind, known.size())));
    known = now;
    if (!c.length && c.with.empty()) { movedNow(); return; }
    told = {ed.anchor(), ed.caret()};
    tellEdit(c.at, c.length, c.with, true);
}
void RichEditor::movedNow() {
    if (!entered || dirty || composing || told == std::pair(ed.anchor(), ed.caret())) return;
    tellSelection();
}
void RichEditor::movedSoon() {
    if (std::exchange(movedAsked, true)) return;
    post([me = Ref(this)] { if (auto *n = static_cast<RichEditor *>(me.get())) { n->movedAsked = false; n->movedNow(); } });
}

// ---- What the document says

void RichEditor::args(Reader r) {
    if (!std::exchange(dressed, true)) {
        drag::takes(this, {[](Node &n, const drag::Over &o) { return static_cast<RichEditor &>(n).dragged(o); },
                           [](Node &n) { static_cast<RichEditor &>(n).dropAt(-1); },
                           [](Node &n, const drag::Over &o) { return static_cast<RichEditor &>(n).dropped(o); }});
    }
    set(r);
}
void RichEditor::set(Reader r) {
    const uint8_t *start = r.at;
    Look now;
    now.flags = r.u32(); now.keyboard = r.u32();
    r.u32(); r.u32(); // the look and the capitals of a touch keyboard, which Windows' own does not let an app choose
    now.l = r.f32(); now.t = r.f32(); now.r = r.f32(); now.b = r.f32();
    now.caret = r.color(); now.selection = r.color(); now.hint = r.color();
    const std::string words(r.str()), name(r.str());
    r.str(); // its chords, which the node has as those of any other (`View.keys`)
    const uint32_t turned = now.flags ^ look.flags;
    if (words != hint || name != label) access::changed(this);
    if (now.l != look.l || now.t != look.t || now.r != look.r || now.b != look.b || turned || words != hint || memcmp(&now.caret, &look.caret, 3 * sizeof(VeinColor))) redraw();
    const bool scope = now.keyboard != look.keyboard;
    look = now; hint = words; label = name;
    if (turned & SCROLLS) clip = has(SCROLLS) ? 1 : -1;
    story.fromRight = has(FROM_RIGHT);
    if (has(READ_ONLY) != ed.readOnly) {
        ed.readOnly = has(READ_ONLY);
        if (ed.readOnly) typing.finish();
        if (active) typing.focus(!ed.readOnly);
        typing.renewed();
        cursorChanged(this);
    } else if (scope) typing.renewed();
    if (!has(GRIPS) || ed.readOnly) grip->show(false);
    if (turned & (UNCORRECTED | READ_ONLY)) check();
    later();

    const uint32_t newSum = r.u32(), newRev = r.u32(), base = r.u32(), heard = r.u32(), put = r.u32(), anchor = r.u32(), caret = r.u32();
    // A document older than what is shown, as one put back from a copy, has neither the changes since nor the edits sent:
    // all of it again, and no answer to wait for.
    if (base && newRev < rev) { sent = heard; say(6506, 0, {}); return; }
    if (base && sent > heard) return; // the answer to the last edit is still to come
    if (composing) { held.assign(reinterpret_cast<const char *>(start), size_t(r.end - start)); return; }
    held.clear();
    if (dirty) {
        // Typed but not told yet: the document hears of it first, and answers.
        const Ref me(this);
        const uint32_t was = sent;
        flush();
        if (me.get() != this || sent != was) return;
    }
    if (base && (newSum != sum || rev < base)) { say(6506, 0, {}); return; }
    typed = std::make_shared<const Run>(readRun(r));
    const uint32_t stretches = r.u32();
    // Told from a revision older than the one shown: the old lengths of the stretches are not this text's.
    if (base && base < rev && newRev != rev && stretches) { say(6506, float(rev), {}); return; }
    if (!base || newRev != rev) {
        Moves moves;
        bool fits = true;
        for (uint32_t i = 0; i < stretches && fits && r.at < r.end; i++) {
            uint32_t from = r.u32();
            const uint32_t was = r.u32();
            const bool more = r.flag();
            const uint32_t count = r.u32(), length = story.length();
            uint32_t behind = 0;
            if (was == NOWHERE) from = 0;
            else if (from > length || was > length - from) { fits = false; break; }
            else behind = length - from - was;
            fits = story.patch(r, from, behind, more, count, moves);
        }
        sync(moves);
        if (!fits) { if (base) say(6506, 0, {}); return; }
        rev = newRev; sum = newSum;
        // A long text is not sent again with every frame until something is typed.
        if (!base && story.length() > 200) say(6506, float(rev), {});
    }
    if (has(MINE) && put != placedCount) {
        const uint32_t n = story.length();
        ed.select(std::min(anchor, n), std::min(caret, n));
        told = {ed.anchor(), ed.caret()};
        stirred();
        if (active) reveal();
    }
    // Where another editor's selection was put is not for this one, not even once it has the selection.
    placedCount = put;
}
/// What is typed in is brought in step with the text the document gave.
void RichEditor::sync(const Moves &moves) {
    const std::wstring now = story.text();
    piecesOld = true;
    if (now != ed.value()) {
        const uint32_t n = uint32_t(now.size()), a = std::min(moves.of(ed.anchor()), n), b = std::min(moves.of(ed.caret()), n);
        ed.write(now);
        ed.select(a, b);
        told = {ed.anchor(), ed.caret()};
        retyped();
        access::wordsChanged(this);
    }
    known = now;
    dirty = false;
    check();
    redraw();
}

// ---- After a change

void RichEditor::later() {
    if (busy()) {
        // Once the frames of the views in it are set.
        if (std::exchange(batched, true)) return;
        afterCommit([me = Ref(this)] { if (auto *n = static_cast<RichEditor *>(me.get()); n && n->batched) n->settle(); });
    } else if (!std::exchange(waiting, true)) post([me = Ref(this)] { if (auto *n = static_cast<RichEditor *>(me.get()); n && n->waiting) n->settle(); });
}
void RichEditor::setFrame(Rect r, bool animate) {
    const bool same = r.w == frame.w && r.h == frame.h;
    Node::setFrame(r, animate);
    if (!same) later();
}
void RichEditor::settle() {
    waiting = batched = false;
    if (left || frame.w <= 0) return;
    const Ref me(this);
    story.room(std::max(frame.w - look.l - look.r, 1.f));
    story.resized();
    const Size all = story.size();
    const float high = std::max(std::ceil(all.h) + look.t + look.b, frame.h);
    scroll.y = has(SCROLLS) ? std::min(scroll.y, high - frame.h) : 0;
    content.setFrame({0, -scroll.y, frame.w, high}, false);

    std::map<uint32_t, Room *> rooms;
    std::vector<Beside *> besides;
    for (Node *c : content.children) {
        if (auto *r = dynamic_cast<Room *>(c)) rooms.emplace(r->number, r);
        else if (auto *b = dynamic_cast<Beside *>(c)) besides.push_back(b);
    }
    if (!rooms.empty()) story.views([&](uint32_t number, Point at) {
        auto i = rooms.find(number);
        if (i == rooms.end()) return;
        i->second->move({std::round(look.l + at.x), std::round(look.t + at.y)});
        i->second->show(true);
        rooms.erase(i);
    });
    // Its atom is gone; the next frame has no view for it.
    for (auto &[number, room] : rooms) room->show(false);
    for (Beside *b : besides) if (b->at >= 0) {
        const uint32_t at = uint32_t(std::min<int64_t>(b->at, story.length()));
        b->move({b->line ? look.l : look.l + story.caret(at).x, look.t + story.line(at).top});
    }
    placeSigns();
    typing.placed();
    redraw();
    measure(all);
    if (me.get() != this) return;

    if (has(WANTS)) {
        if (entered) { say(6505, 1, {}); if (me.get() != this) return; }
        // Another editor of the document may have it by then.
        else post([me] { if (auto *n = static_cast<RichEditor *>(me.get()); n && n->has(WANTS) && !n->entered) if (Window *w = n->window()) w->focus(n); });
    } else if (has(LEAVES) && entered) post([me] {
        auto *n = static_cast<RichEditor *>(me.get());
        if (n && n->has(LEAVES) && n->entered) if (Window *w = n->window(); w && w->focused() == n) w->focus(nullptr);
    });
    if (entered && !composing && !dirty && (has(LISTS) || ed.selects())) {
        const Rect r = story.box(ed.from(), ed.to());
        if (r.x + look.l != toldBox.x || r.y + look.t != toldBox.y || r.w != toldBox.w || r.h != toldBox.h) tellSelection();
    }
}
void RichEditor::measure(Size all) {
    const float width = std::floor(story.width());
    if (width <= 0) return;
    const Size now{width, std::ceil(all.h) + look.t + look.b};
    // A cell's column fits what the cell would be without wrapping.
    const bool cell = has(CELL);
    const float wide = cell ? story.widest() : 0, bare = !cell ? all.w : story.length() ? story.natural() : 0;
    const bool same = now.w == size.w && now.h == size.h;
    if (same && (!cell || (std::abs(bare - natural) < 0.5f && wide == widest))) return;
    size = now; natural = bare; widest = wide;
    Bytes b;
    b.f32(now.h); b.f32(bare); b.f32(width); b.f32(wide);
    say(6504, 0, b);
}

// ---- What the user types

bool RichEditor::native(uint32_t at, uint32_t length, std::wstring_view with) const {
    const uint32_t n = uint32_t(ed.value().size());
    if (ed.readOnly || at > n || length > n - at) return false;
    return !(story.para(at).dress->flags & (L_SOLID | L_RULE)) && !joined(std::wstring_view(ed.value()).substr(at, length)) && !joined(with);
}
/// Lines end as the document has them.
static std::wstring plainEnds(std::wstring_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == L'\r') { out += L'\n'; if (i + 1 < s.size() && s[i + 1] == L'\n') i++; } else if (s[i]) out += s[i];
    }
    return out;
}
void RichEditor::put(uint32_t from, uint32_t to, std::wstring_view with, text::Editor::Kind kind) {
    if (from > to) std::swap(from, to);
    const uint32_t n = uint32_t(ed.value().size());
    from = text::bounds::whole(ed.value(), std::min(from, n));
    to = std::min(to, n);
    const std::wstring words = plainEnds(with);
    if (ed.readOnly || (from == to && words.empty())) return;
    const Ref me(this);
    if (native(from, to - from, words)) {
        write(from, to, words, kind);
        flush();
    } else {
        flush();
        if (me.get() != this) return;
        tellEdit(from, to - from, words, false);
    }
    if (me.get() == this) reveal();
}
/// An edit within a paragraph, not told yet.
void RichEditor::write(uint32_t from, uint32_t to, std::wstring_view with, text::Editor::Kind kind) {
    from = text::bounds::whole(ed.value(), from);
    to = std::clamp(to, from, uint32_t(ed.value().size()));
    if (!ed.replace(from, to, with, kind)) return;
    story.edit(from, to - from, std::wstring_view(ed.value()).substr(from, ed.caret() - from), typed);
    dirty = true;
    texted();
}
void RichEditor::composed(text::Composed c) {
    const Ref me(this);
    const bool was = composing, words = c.length || !c.text.empty();
    if (ed.readOnly) { retyped(); return; }
    if (words && !was && !native(c.at, c.length, c.text)) {
        if (!c.composing) { put(c.at, c.at + c.length, c.text); if (me.get() == this) retyped(); return; }
        // The document takes out what the text cannot lose by itself, before something is composed in its place.
        ed.select(c.at, c.at + c.length);
        clearing = true;
        if (c.length) tellKey("delete");
        if (me.get() != this) return;
        clearing = false;
        const uint32_t at = ed.from(), n = c.length ? 0 : ed.to() - at;
        if (!native(at, n, c.text)) { post([me] { if (auto *e = static_cast<RichEditor *>(me.get())) { e->retyped(); e->typing.finish(); } }); return; }
        auto moved = [&](uint32_t &x) { x = x - std::min(c.at, x) + at; };
        moved(c.from); moved(c.to); moved(c.start);
        for (text::Clause &one : c.clauses) moved(one.at);
        c.at = at; c.length = n;
    }
    // A paragraph does not end within what is composed.
    if (was) for (wchar_t &one : c.text) if (joint(one)) one = L' ';
    // The input method is in the middle of it.
    Quiet q(*this);
    composing = c.composing;
    if (words) write(c.at, c.at + c.length, c.text, text::Editor::TYPING);
    ed.select(c.from, c.to);
    markFrom = c.start; markTo = c.start + c.count;
    clauses = std::move(c.clauses);
    if (was != composing) say(6512, composing ? 1.f : 0.f, {});
    stirred();
    redraw();
    if (!composing) {
        flush();
        if (!held.empty()) {
            const std::string bytes = std::exchange(held, {});
            const auto *at = reinterpret_cast<const uint8_t *>(bytes.data());
            set({at, at + bytes.size()});
        }
        movedNow();
    }
    reveal();
}
void RichEditor::texted() {
    piecesOld = true;
    wake();
    redraw();
    placeSigns();
    retyped();
    access::wordsChanged(this);
    check();
    later();
}
void RichEditor::stirred() {
    wake();
    redraw();
    placeSigns();
    retyped();
    access::selectionChanged(this);
}
text::Typed::Shown RichEditor::In::shown() {
    const text::Editor &e = n.ed;
    Shown s{e.value(), 0, e.from(), e.to(), e.caret() < e.anchor()};
    if (s.text.size() > 65536) {
        // What is composed and what is selected lies in it: more is not looked at.
        const auto a = text::bounds::paragraph(s.text, e.from()), b = text::bounds::paragraph(s.text, e.to());
        s.base = a.first;
        s.text = s.text.substr(a.first, b.second - a.first);
    }
    return s;
}

// ---- Where it is

Rect RichEditor::inWindow(Rect r) const {
    const Matrix m = toWindow();
    const Point a = through(m, {r.x, r.y}), b = through(m, {r.x + r.w, r.y + r.h});
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)};
}
bool RichEditor::direct(Point p) const {
    Window *w = window();
    return w && vein::under(*w, through(toWindow(), p)) == this;
}
float RichEditor::caretWidth() const {
    DWORD w = 1;
    SystemParametersInfoW(SPI_GETCARETWIDTH, 0, &w, 0);
    const Window *over = window();
    return float(std::max<DWORD>(w, 1)) / (over ? over->scale() : 1);
}
float RichEditor::Ed::shows() {
    if (n.has(SCROLLS)) return n.frame.h;
    const Rect s = seenOf(n), all = n.inWindow({0, 0, n.frame.w, n.frame.h});
    return all.h > 0 ? n.frame.h * s.h / all.h : n.frame.h;
}
Rect RichEditor::thumb() const {
    const float most = furthest(), way = frame.h - 4, h = std::max(way * frame.h / (frame.h + most), 24.f), w = overIt || hold == BARS ? FAT : THICK;
    return {frame.w - w - 3, 2 + (way - h) * (most > 0 ? scroll.y / most : 0), w, h};
}
void RichEditor::rollTo(float y) {
    y = std::clamp(y, 0.f, furthest());
    if (y == scroll.y) return;
    scroll.y = y;
    content.setFrame({0, -y, content.frame.w, content.frame.h}, false);
    placeSigns();
    redraw();
    typing.placed();
}
/// The bar shows for a while.
void RichEditor::seen() {
    barUntil = now() + 1200;
    bar->redraw();
    vein::cancel(fading);
    fading = after(1250, [me = Ref(this)] { if (auto *n = static_cast<RichEditor *>(me.get())) { n->fading = 0; n->bar->redraw(); } });
}
void RichEditor::rolled(float by, bool finger) {
    goal = std::clamp((gliding ? goal : scroll.y) - by, 0.f, furthest());
    seen();
    if (finger || reduceMotion() || std::abs(by) < 12) { stopFrames(gliding); gliding = 0; rollTo(goal); return; }
    if (gliding) return;
    gliding = frames([me = Ref(this), last = now()](double t) mutable {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n) return false;
        const float share = 1 - std::exp(-float(t - last) / 45);
        last = t;
        n->goal = std::min(n->goal, n->furthest());
        const bool there = std::abs(n->goal - n->scroll.y) < 0.5f;
        if (there) n->gliding = 0;
        n->rollTo(there ? n->goal : n->scroll.y + (n->goal - n->scroll.y) * share);
        return !there;
    });
}
void RichEditor::showPlace(uint32_t at, bool upper, bool around) {
    const Rect c = story.caret(at, upper);
    if (scrolls()) {
        stopFrames(gliding); gliding = 0;
        const rich::Line l = story.line(at, upper);
        // With the room above the first line and below the last.
        const float top = l.from ? look.t + l.top - 4 : 0, low = l.to >= story.length() ? content.frame.h : look.t + l.top + l.height + 4;
        float y = scroll.y;
        if (low > y + frame.h) y = low - frame.h;
        if (top < y) y = top;
        if (y != scroll.y) { rollTo(y); seen(); }
    }
    if (!around) return;
    const Rect r = onView(c);
    const float top = std::clamp(r.y - 8, 0.f, frame.h), bottom = std::clamp(r.y + r.h + 8, 0.f, frame.h);
    const Rect part{std::clamp(r.x, 0.f, frame.w), top, 1, bottom - top};
    if (RichEditor *e = scroller()) {
        float y = part.y;
        for (const Node *n = this; n && n != &e->content; n = n->parent) y += n->frame.y;
        e->showHigh(y, part.h);
    }
    showPart(this, part);
}
RichEditor *RichEditor::scroller() const {
    for (const Node *n = parent; n; n = n->parent) if (auto *o = dynamic_cast<const Over *>(n); o && o->editor->scrolls()) return o->editor;
    return nullptr;
}
void RichEditor::showHigh(float y, float h) {
    if (y + h > scroll.y + frame.h) rollTo(y + h - frame.h);
    if (y < scroll.y) rollTo(y);
}
void RichEditor::reveal() {
    if (std::exchange(revealing, true)) return;
    // Once the document has answered, and the views are where they belong.
    post([me = Ref(this)] {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n) return;
        n->revealing = false;
        if (n->waiting) n->settle();
        if (me.get() != n || !n->active || n->hold != NOT) return;
        n->showPlace(n->ed.caret(), n->ed.upper(), true);
    });
}

// ---- The caret and other signs

void RichEditor::placeSigns() {
    const bool drops = dropPlace >= 0;
    const uint32_t n = story.length();
    const Rect c = story.caret(std::min(drops ? uint32_t(dropPlace) : ed.caret(), n), !drops && ed.upper());
    const Window *w = window();
    const float dots = w ? w->scale() : 1;
    caretSign->put({std::round((look.l + c.x) * dots) / dots, look.t + c.y, std::max(caretWidth(), 1 / dots), c.h});
    caretSign->show(drops || (active && lit && !ed.selects() && !ed.readOnly && !has(TAKES_BACK)));
    bar->put({frame.w - BAR, scroll.y, BAR, frame.h});
    bar->show(scrolls());
    mirrorCaret();
}
/// The caret shows, and begins to blink anew.
void RichEditor::wake() {
    vein::cancel(blinking);
    blinking = 0;
    lit = true;
    const UINT ms = GetCaretBlinkTime();
    if (!active || !ms || ms == INFINITE) return;
    DWORD ends = 5000;
    SystemParametersInfoW(SPI_GETCARETTIMEOUT, 0, &ends, 0);
    blinking = every(ms, [me = Ref(this), until = now() + ends] {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n) return;
        n->lit = !n->lit || now() > until; // it rests after a while, as Windows' own
        if (n->lit && now() > until) { vein::cancel(n->blinking); n->blinking = 0; }
        n->placeSigns();
    });
}
/// A caret of Windows' own that nobody sees, for the magnifier and others that follow it.
void RichEditor::mirrorCaret() {
    Window *w = active ? window() : nullptr;
    const HWND h = w ? w->hwnd() : nullptr;
    if (!h || GetFocus() != h) return;
    const Rect r = inWindow(onView(story.caret(ed.caret(), ed.upper())));
    const RECT px{LONG(std::lround(r.x * w->scale())), LONG(std::lround(r.y * w->scale())), 0, std::max(LONG(std::lround(r.h * w->scale())), 1l)};
    if (caretOf != h || caretAt.bottom != px.bottom) { CreateCaret(h, nullptr, 1, int(px.bottom)); caretOf = h; caretAt = {-1, -1, 0, px.bottom}; }
    if (caretAt.left != px.left || caretAt.top != px.top) { SetCaretPos(int(px.left), int(px.top)); caretAt = px; }
}

// ---- The focus

void RichEditor::focus(bool on, Focused how) {
    // The core is not done with the node, and the document hears of one editor losing it before another gets it.
    Quiet q(*this);
    Window *w = window();
    active = on;
    if (!on) {
        typing.focus(false);
        vein::cancel(blinking); blinking = 0;
        stopPulling();
        if (std::exchange(caretOf, nullptr)) DestroyCaret();
        placeSigns();
        redraw();
        // The window alone went to the back: it is still here that is typed in when it comes back.
        if (w && w->focused() == this) return;
        if (!std::exchange(entered, false)) return;
        ed.seal();
        flush();
        told = {NOWHERE, NOWHERE};
        say(6505, 0, {});
        return;
    }
    const bool came = !std::exchange(entered, true);
    if (!ed.readOnly) typing.focus(true);
    wake();
    placeSigns();
    redraw();
    if (!came) return;
    told = {NOWHERE, NOWHERE};
    say(6505, 1, {});
    // The press that gave it the focus places the caret first.
    movedSoon();
    if (how != Focused::Clicked) reveal();
}

// ---- Spelling

void RichEditor::check() {
    vein::cancel(checking);
    checking = !has(UNCORRECTED) && !ed.readOnly ? after(400, [me = Ref(this)] { if (auto *n = static_cast<RichEditor *>(me.get())) { n->checking = 0; n->lookAt(); } }) : 0;
    if (!checking) wrong.clear();
}
void RichEditor::lookAt() {
    std::unordered_map<std::wstring, std::vector<std::pair<uint32_t, uint32_t>>> now;
    for (const Para &p : story.paras()) {
        std::wstring words = p.text;
        if (words.empty() || words.size() > 20000 || p.dress->flags & (L_CODE | L_RULE | L_SOLID) || now.count(words)) continue;
        if (auto had = wrong.find(words); had != wrong.end()) { now.insert(wrong.extract(had)); continue; }
        now[words];
        text::spell(words, [me = Ref(this), words](auto found) {
            auto *n = static_cast<RichEditor *>(me.get());
            if (!n || found.empty()) return;
            if (auto at = n->wrong.find(words); at != n->wrong.end()) { at->second = std::move(found); n->redraw(); }
        });
    }
    wrong = std::move(now);
    redraw();
}
std::pair<uint32_t, uint32_t> RichEditor::misspelledAt(uint32_t at) const {
    const Para &p = story.para(at);
    if (ed.readOnly || p.dress->flags & (L_CODE | L_RULE | L_SOLID)) return {0, 0};
    const auto found = wrong.find(p.text);
    if (found != wrong.end()) for (auto [a, n] : found->second) if (at >= p.from + a && at <= p.from + a + n) return {p.from + a, p.from + a + n};
    return {0, 0};
}

// ---- Drawing

static void wave(ID2D1DeviceContext *dc, float x, float to, float y, float dot, ID2D1Brush *b) {
    for (bool up = true; x < to; x += 2, up = !up) {
        const float end = std::min(x + 2, to), rise = (end - x) * 0.9f;
        dc->DrawLine({x, up ? y + 1 : y - 0.8f}, {end, up ? y + 1 - rise : y - 0.8f + rise}, b, std::max(dot, 1.f));
    }
}
/// Lines under misspelled words, and what an input method marks.
void RichEditor::drawMarks(Draw &d, Point o, float top, float bottom) {
    const float dot = 1 / d.scale;
    const auto under = [&](uint32_t from, uint32_t to, text::Clause::Line line, float thick, D2D1_COLOR_F c) {
        for (uint32_t at = from; at < to;) {
            const rich::Line l = story.line(at);
            const uint32_t end = std::min(to, std::max(l.end, at + 1));
            // Below the letters, wherever they stand in their line.
            const Rect caret = story.caret(at);
            for (const Rect &r : story.rects(at, std::min(end, l.to))) {
                const float x = o.x + r.x + dot, stop = o.x + r.x + r.w - dot, y = std::round((o.y + caret.y + caret.h - thick / 2 - dot) * d.scale) / d.scale;
                auto *b = brush(c);
                if (line == text::Clause::WAVY) { wave(d.dc, x, stop, y - 1, dot, b); continue; }
                if (line == text::Clause::SOLID) { d.dc->FillRectangle({x, y - thick / 2, stop, y + thick / 2}, b); continue; }
                const float on = line == text::Clause::DOTTED ? thick : 4 * thick, step = line == text::Clause::DOTTED ? 2 * thick : 6 * thick;
                for (float k = x; k < stop; k += step) d.dc->FillRectangle({k, y - thick / 2, std::min(k + on, stop), y + thick / 2}, b);
            }
            at = end;
        }
    };
    if (!wrong.empty()) for (size_t i = story.paraAt(top), n = story.paras().size(); i < n && story.paras()[i].outer <= bottom; i++)
        misspelled(i, [&](uint32_t a, uint32_t b) { under(a, b, text::Clause::WAVY, 1, vein::color(VeinColor{11, 11})); });
    if (!composing) return;
    const Run *r = markFrom < markTo ? story.letter(markFrom) : nullptr;
    const D2D1_COLOR_F ink = vein::color(r ? r->ink() : VeinColor{1, 1});
    // Without a word from the input method, the whole of it has one line.
    if (clauses.empty()) { under(markFrom, markTo, text::Clause::DOTTED, std::max(dot, 1.f), ink); return; }
    for (const text::Clause &c : clauses) {
        if (c.back && c.ink) story.over(d, o, c.at, c.at + c.length, *c.back, *c.ink);
        if (c.line != text::Clause::NONE) under(c.at, c.at + c.length, c.line, c.bold ? 2.f : std::max(dot, 1.f), c.rule ? *c.rule : c.back && c.ink ? *c.ink : ink);
    }
}
void RichEditor::draw(Draw &d) {
    const Point o = origin();
    float top = -o.y, bottom = drawn.h - o.y;
    // Of an editor as tall as its text only a little is in the window.
    if (!d.picture && !d.paper && d.window && d.at._12 == 0 && d.at._21 == 0 && d.at._22 > 0) {
        top = std::max(top, -d.at._32 / d.at._22 - o.y);
        bottom = std::min(bottom, (d.window->size().h - d.at._32) / d.at._22 - o.y);
    }
    if (bottom <= top) return;
    const Marks c{ed.from(), ed.to(), look.selection, active};
    story.draw(d, o, top, bottom, ed.selects() && !composing && !d.paper && (entered || has(MINE)) ? &c : nullptr);
    if (has(BLANK) && !hint.empty() && !story.length() && !composing) {
        const Para &p = story.paras()[0];
        const Run &r = p.dress->base;
        text::Words w;
        w.text = wide(hint);
        w.size = r.points(); w.weight = r.weight ? r.weight : 400;
        w.style.family = r.family;
        w.style.flags = (r.flags & ITALIC ? uint32_t(text::T_ITALIC) : 0u) | (r.flags & MONO ? uint32_t(text::T_MONO) : 0u);
        w.style.reading = p.rtl ? 2 : 1;
        text::Page page = text::set(w, std::max(p.width, 1.f), -1);
        page.draw(d, {o.x + p.x, o.y + story.row(0).base - page.baseline()}, clear(look.hint) ? VeinColor{3, 3} : look.hint);
    }
    if (!d.paper) drawMarks(d, o, top, bottom);
}

VEIN_LOAD {
    onNative("rich", []() -> Node * { return new RichEditor; });
    onNative("rich_node", []() -> Node * { return new Room; });
    onNative("rich_spot", []() -> Node * { return new Beside; });
}
}
