// The view of the rich text editor, `rich`. The document is the app's: it hears what was typed and pressed, and says what the
// text is and how it looks. What is typed within a paragraph shows at once; all else waits for the document's answer.
// editor.cpp keeps the two in step, hands.cpp has keys and the pointer, board.cpp the clipboard, reads.cpp what assistive
// technology learns.
#pragma once
#include "story.h"
#include "../access/access.h"
#include "../drop/drag.h"
#include "../text/field.h"
#include "../text/input.h"
#include <map>
#include <unordered_map>

namespace vein::rich {

/// The type of what is copied for another editor of this kind.
inline constexpr const char *TYPE = "io.github.atresnjo.vein.rich";

/// What is pasted or dropped, read while the clipboard is open.
struct Taken {
    std::string own, html, text;
    std::vector<std::string> files;
    std::function<std::optional<board::Picture>()> picture; // where there is nothing else
    bool any() const { return !own.empty() || !html.empty() || !text.empty() || !files.empty(); }
};
Taken takeFrom(board::Held &from, bool plain);
/// Whether there is anything an editor takes.
bool takesAny(board::Held &from);
/// Writes the picture into a file of its own on another thread; `then` hears its path on the main thread, or nothing.
void keepPicture(std::function<std::optional<board::Picture>()> make, std::function<void(std::string)> then);
/// A stretch as HTML, for what is dragged out.
std::string htmlOf(const Story &s, uint32_t from, uint32_t to);

class RichEditor;
/// What Blood's children of the editor are in: as large as all of the text, and moved when it scrolls.
struct Over final : Node {
    RichEditor *editor = nullptr;
    bool hits(Point) override { return false; }
};
/// Something of the editor's own over the text, which draws again without the text being another: the caret, a grip.
struct Sign final : Node {
    std::function<void(Draw &)> paint;
    bool hits(Point) override { return false; }
    void draw(Draw &d) override { if (paint) paint(d); }
    void put(const Rect &r) { setFrame(r, false); }
    void show(bool on) { if (hidden != on) return; if (on) { hidden = false; redraw(); } else { redraw(); hidden = true; } }
};

class RichEditor final : public Node, public text::Acts, public access::Speaks {
    static constexpr float BAR = 12, THICK = 2, FAT = 6; // the room of the scroll bar, and its thumb at rest and under the pointer
public:
    RichEditor();
    ~RichEditor() override;
    /// What it shows is somewhere else, or of another size: all of it is looked at once more, after the batch.
    void later();

    // ---- What Blood and the core ask
    void args(Reader r) override;
    void setFrame(Rect r, bool animate) override;
    Node *inside() override { return &content; }
    bool focusable() override { return true; }
    bool types() override { return !ed.readOnly; }
    void draw(Draw &d) override;
    void focus(bool on, Focused how) override;
    bool key(const Key &k) override;
    bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result) override;
    bool press(const Press &p) override;
    bool covers(Point p) override { return overBar(p) || overGrip(p); }
    uint32_t cursor(Point p) override;
    uint32_t rolls() override { return scrolls() ? 2 : 0; }
    uint32_t drags(Point p) override { return overGrip(p) ? 3 : 0; }
    void gone() override { left = true; typing.focus(false); }

    // ---- Menus and other parts
    bool can(text::Act a) override;
    void act(text::Act a) override;
    bool insert(std::wstring_view s, const Point *at) override;

    // ---- For assistive technology
    void axAbout(uint32_t part, access::About &a) override;
    std::vector<access::Piece> axPieces(uint32_t part) override;
    Rect axPlace(uint32_t part) override;
    bool axPress(uint32_t part) override;
    access::Words *axWords() override { return &reads; }

private:
    struct Ed final : text::Editor {
        RichEditor &n;
        explicit Ed(RichEditor &n) : n(n) {}
        uint32_t placeAt(Point p, bool &upper) override { return n.story.hit(p, &upper); }
        Rect caretAt(uint32_t at, bool upper) override { return n.story.caret(at, upper); }
        Line lineAt(uint32_t at, bool upper) override { const rich::Line l = n.story.line(at, upper); return {l.from, l.to}; }
        bool runsBack(uint32_t at) override { return n.story.para(at).rtl; }
        float shows() override;
        void moved() override { n.stirred(); }
    } ed;
    struct In final : text::Typed {
        RichEditor &n;
        explicit In(RichEditor &n) : n(n) {}
        Shown shown() override;
        void type(const text::Composed &c) override { n.composed(c); }
        Rect boxOf(uint32_t from, uint32_t to) override { return n.inWindow(n.onView(n.story.box(from, to))); }
        Rect box() override { return n.inWindow({0, 0, n.frame.w, n.frame.h}); }
        uint32_t placeOf(Point p) override { return n.story.hit(n.inText(n.local(p))); }
        Window *shownIn() override { return n.window(); }
        Takes takes() override { return n.ed.readOnly ? Takes::Nothing : Takes::All; }
        int scope() override;
    } in;
    struct Reads final : access::Words {
        RichEditor &n;
        explicit Reads(RichEditor &n) : n(n) {}
        uint32_t length() override { return n.story.length(); }
        std::wstring slice(access::Range r) override { return n.story.slice(r.at, r.end()); }
        std::vector<Rect> rects(access::Range r) override;
        uint32_t at(Point p) override { return n.story.hit(n.inText(p)); }
        access::Range line(uint32_t at) override { const rich::Line l = n.story.line(at); return {l.from, l.end - l.from}; }
        access::Range type(uint32_t at, access::Type &t) override;
        access::Range seen() override;
        void show(access::Range r) override;
        bool edits() override { return !n.ed.readOnly; }
        bool selects() override { return true; }
        access::Range selection() override { return {n.ed.from(), n.ed.to() - n.ed.from()}; }
        uint32_t caret() override { return n.ed.caret(); }
        bool select(access::Range r) override;
        access::Range pieceAt(const access::Piece &p) override;
        bool write(access::Range r, std::wstring_view s) override;
    } reads;
    text::Typing typing;

    // ---- Telling the document. editor.cpp

    /// While one lives, what is told waits until the caller is done with the node: the app may take the editor away for it.
    struct Quiet { RichEditor &n; explicit Quiet(RichEditor &n) : n(n) { n.quiet++; } ~Quiet() { n.quiet--; } Quiet(const Quiet &) = delete; };
    bool has(uint32_t flag) const { return look.flags & flag; }
    void say(uint32_t code, float b, std::string_view body);
    /// What most reports begin with, and that with the selection.
    Bytes head() const;
    Bytes headWithSelection() const;
    void tellEdit(uint32_t at, uint32_t length, std::wstring_view with, bool own);
    void tellKey(std::string_view name);
    void tellPlace(uint32_t code, uint32_t at);
    void tellSelection();
    void tellPaste(bool plain, const Taken &t);
    void tellCopy(bool cut);
    void tellMove(uint32_t from, uint32_t to, uint32_t at, bool again);
    void tellShift(uint32_t at, int64_t to);
    void tellClick(uint32_t at, uint32_t clicks, uint32_t mods);
    void tellReach(Point p);
    /// What was typed and not told yet.
    void flush();
    /// The selection, where it is another than the document knows of.
    void movedNow();
    void movedSoon();

    // ---- The text

    void set(Reader r);
    void sync(const Moves &moves);
    void settle();
    void measure(Size all);
    /// Whether the text may change so without the document, and an edit of the user's: done, or asked of the document.
    bool native(uint32_t at, uint32_t length, std::wstring_view with) const;
    void put(uint32_t from, uint32_t to, std::wstring_view with, text::Editor::Kind kind = text::Editor::OTHER);
    void write(uint32_t from, uint32_t to, std::wstring_view with, text::Editor::Kind kind);
    void composed(text::Composed c);
    /// The words are other ones, or only the caret and the selection.
    void texted();
    void stirred();
    /// The input method is told of the text as it is, but not of what is only half done.
    void retyped() { if (!clearing) typing.changed(); }

    // ---- Where it is

    Point origin() const { return {look.l, look.t - scroll.y}; }
    Point inText(Point p) const { return {p.x - look.l, p.y - look.t + scroll.y}; }
    Rect onView(Rect r) const { return {r.x + look.l, r.y + look.t - scroll.y, r.w, r.h}; }
    Rect inWindow(Rect r) const;
    /// The press at `p` is for the text, and not for a picture or a table in it.
    bool direct(Point p) const;
    float caretWidth() const;
    float furthest() const { return has(SCROLLS) ? std::max(content.frame.h - frame.h, 0.f) : 0; }
    bool scrolls() const { return furthest() > 0.5f; }
    Rect thumb() const;
    bool overBar(Point p) const { return p.x >= frame.w - BAR && p.x < frame.w && p.y >= 0 && p.y < frame.h && scrolls(); }
    void rollTo(float y);
    void rolled(float by, bool finger);
    void seen();
    /// The caret shows in what scrolls around it, after what is going on.
    void reveal();
    void showPlace(uint32_t at, bool upper, bool around);
    /// The editor around that of a cell, where that scrolls itself; and has it show what is so high in its content.
    RichEditor *scroller() const;
    void showHigh(float y, float h);
    /// The caret, the bar and the grip are put where they belong now.
    void placeSigns();
    void wake();
    void mirrorCaret();
    void drawMarks(Draw &d, Point o, float top, float bottom);

    // ---- Spelling
    void check();
    void lookAt();
    std::pair<uint32_t, uint32_t> misspelledAt(uint32_t at) const;
    template <class F> void misspelled(size_t para, F each) const;

    // ---- Keys and the pointer. hands.cpp
    bool joins(bool forward) const;
    void erase(bool forward, bool word);
    /// Whether the arrow named has nowhere to go in the text, and the arrow as the document knows it.
    bool goesOut(std::string_view arrow);
    std::string onward(std::string_view arrow) const;
    void paste(bool plain);
    void take(Taken t, bool plain);
    void menuAt(Point p, bool byKey);
    void carryOff();
    uint32_t dragged(const drag::Over &o);
    uint32_t dropped(const drag::Over &o);
    void dropAt(int64_t place) { if (place != dropPlace) { dropPlace = place; placeSigns(); } }
    int64_t taskAt(Point p);
    std::string linkAt(Point p, uint32_t *at = nullptr);
    void hovered(const Press &p);
    void gripFor(float y);
    bool overGrip(Point p) const { return !grip->hidden && Rect{grip->frame.x, grip->frame.y - scroll.y, grip->frame.w, grip->frame.h}.contains(p); }
    void gripMoved(Point p);
    /// Goes on while the pointer rests outside of what shows.
    void pull(Point p);
    void stopPulling() { vein::cancel(pulling); pulling = 0; }

    // ---- Parts for assistive technology. reads.cpp
    enum PartKind { P_GRIP_, P_LINK, P_TASK, P_ATOM, P_VIEW };
    struct Part { PartKind kind; uint32_t from = 0, to = 0, number = 0; };
    const std::vector<Part> &parts();
    const Part *part(uint32_t number);

    struct Look {
        uint32_t flags = 0, keyboard = 0;
        float l = 0, t = 0, r = 0, b = 0;
        VeinColor caret{}, selection{}, hint{};
    } look;
    std::string hint, label;
    Over &content;
    Sign *caretSign, *grip, *gap, *bar;
    Story story;
    RunRef typed;                // how what is typed next looks
    std::wstring known;          // the text as the document has it
    uint32_t sum = 0, rev = 0, sent = 0, placedCount = 0;
    std::string held;            // what came while something was being composed
    std::pair<uint32_t, uint32_t> told{~0u, ~0u}; // the anchor and the caret
    Rect toldBox;
    Size size;                   // as told last
    float natural = 0, widest = 0;
    int quiet = 0, saying = 0;
    bool dressed = false, dirty = false, composing = false, clearing = false, left = false;
    bool waiting = false, batched = false, movedAsked = false, revealing = false;
    // `entered`: it has the focus of its window. `active`: that window has the keyboard too.
    bool entered = false, active = false, lit = true;
    uint32_t markFrom = 0, markTo = 0;
    std::vector<text::Clause> clauses;
    wchar_t high = 0;            // the first half of a character that comes in two
    Point scroll;
    // The pointer
    enum { NOT, SELECTS, LIFTS, BARS, MENU, GRIPPED, DONE_ } hold = NOT;
    Point began, pointer;        // of the node; and of the window
    bool overIt = false, carried = false, gripped = false;
    float grab = 0, goal = 0;
    double barUntil = 0;
    int64_t dropPlace = -1, gapPlace = -1;
    uint32_t gripAt = 0, linkDown = ~0u;
    Timer blinking = 0, pulling = 0, checking = 0, fading = 0;
    Ticket gliding = 0;
    HWND caretOf = nullptr;
    RECT caretAt{};
    std::unordered_map<std::wstring, std::vector<std::pair<uint32_t, uint32_t>>> wrong; // of each paragraph
    std::vector<Part> pieces;
    std::map<std::string, uint32_t> numbers;
    bool piecesOld = true;
};

/// A point through a matrix.
inline Point through(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }

template <class F> void RichEditor::misspelled(size_t i, F each) const {
    const Para &p = story.paras()[i];
    if (wrong.empty() || ed.readOnly || p.dress->flags & (L_CODE | L_RULE | L_SOLID)) return;
    const auto found = wrong.find(p.text);
    if (found == wrong.end()) return;
    for (auto [at, n] : found->second) {
        const uint32_t from = p.from + at, to = from + n;
        // The one being typed is not one yet, and code is not written in words.
        if (active && !ed.selects() && ed.caret() > from && ed.caret() <= to) continue;
        if (const Run *r = story.letter(from); r && r->flags & (MONO | WORDS | VIEW)) continue;
        each(from, to);
    }
}
}
