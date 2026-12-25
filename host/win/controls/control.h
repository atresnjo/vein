// Controls drawn after Windows 11: its colors for light, dark and contrast themes, plates, words, glyphs and the focus ring,
// and `Control`, a node that knows which part of it is hovered, pressed or off. The controls of native/ are made with it, and
// so is what looks like them elsewhere (navigation, flyouts). All of it is for the main thread.
//
//     class Bell final : public Control {
//         void args(Reader r) override { label.set(r.str()); off = r.flag(); redraw(); }
//         void draw(Draw &d) override {
//             const Look l = look(STANDARD, how());
//             plate(d, all(), 4, l, fade(0, l.fill));
//             label.draw(d, all(), l.ink, MIDDLE);
//         }
//         void act(int, uint32_t) override { emit(slot, 4200, 1); }
//     };
//
// What a control shows is what the app said last. When the user asks for something else it tells the app, and goes on
// showing the old until the app answers. Telling it can take the node away: `emit` comes last in a function, and never
// from `down`, which has `later` for that.
#pragma once
#include "../access/access.h"
#include "../motion/motion.h"
#include "../text/layout.h"

namespace vein::controls {

// ---- Colors, 0xAARRGGBB, not premultiplied

using Argb = uint32_t;
inline D2D1_COLOR_F ink(Argb c) { return {(c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f, (c >> 24) / 255.f}; }
/// The same for what takes a color of Blood's.
VeinColor same(Argb c);
/// With a share of its opacity.
inline Argb faint(Argb c, float share) { return (c & 0xFFFFFF) | uint32_t(float(c >> 24) * share + 0.5f) << 24; }
Argb between(Argb a, Argb b, float t);
/// Black or white, whichever reads better on it.
Argb readsOn(Argb c);

enum State { REST, HOVER, PRESSED, OFF };
/// Windows' own colors, as they are now. Those with four are one for each state.
struct Palette {
    bool dark, plain;                          // `plain`: a contrast theme, in which nothing is see-through
    Argb text, second, third, off;             // words
    Argb accent, accentOff, accentText;        // fills, and words in the accent
    Argb onAccent, onAccentDim, onAccentOff;   // words on it, pressed, off
    Argb fill[4], subtle[4], alt[4], field[4]; // a button's; one that shows only when used; of an empty box or switch; a field's
    Argb rail, railOff, knob;                  // a slider's track and its thumb
    Argb edge, edgeStrong;                     // around a button, and where the light comes from
    Argb onEdge, onEdgeStrong;                 // the same on the accent
    Argb line, lineOff;                        // around an empty box
    Argb rule, card, cardEdge, page;           // lines between, groups and what is behind them
    Argb flyout, flyoutEdge;
    Argb ringOut, ringIn;                      // of the focus
    Argb good, caution, bad;
};
const Palette &palette();
/// A tint of the app's, or the accent when it has none.
Argb accentOr(VeinColor tint);

enum Kind {
    STANDARD,    // a button
    ACCENT,      // the one that counts, and what is on
    SUBTLE,      // no more than its words, until it is used
    LINK,        // the same in the accent
    TINTED       // a little of the tint
};
struct Look { Argb fill, ink, edge, edgeStrong; bool above = false; }; // `above`: the strong edge is the upper one
/// `tint` of 0 is the accent.
Look look(Kind kind, State state, Argb tint = 0, bool danger = false);

// ---- Shapes, in the node's points

Rect inset(Rect r, float by);
void fill(Draw &d, Rect r, float radius, Argb c);
/// A line of this width inside of `r`.
void stroke(Draw &d, Rect r, float radius, Argb c, float width = 1);
void segment(Draw &d, Point a, Point b, Argb c, float width = 1);
void circle(Draw &d, Point middle, float radius, Argb c);
/// A button's body with its edge. `filled` is the fill, on its way from another state.
void plate(Draw &d, Rect r, float radius, const Look &l, Argb filled);
inline void plate(Draw &d, Rect r, float radius, const Look &l) { plate(d, r, radius, l, l.fill); }
/// The ring of what has the focus by the keyboard, 3 points around `r`.
void ring(Draw &d, Rect r, float radius);
/// The mark of a checkbox in a box, `share` of it drawn, and the dash of one that is mixed.
void check(Draw &d, Rect box, Argb c, float share = 1);
void mixedMark(Draw &d, Rect box, Argb c);
/// A part of a ring in a box, clockwise from the top, in degrees.
void arc(Draw &d, Rect box, float from, float sweep, Argb c, float width);
/// A turning ring for work that goes on, `ms` into it; it has to be drawn again each frame.
void spin(Draw &d, Rect box, Argb c, double ms);

// ---- Words and glyphs

enum Side { START, MIDDLE, END }; // as the control runs
struct Type { float size = 14; uint32_t weight = 400; bool digits = false; std::string family; uint32_t lines = 1; };
/// A short text that is drawn often: set once and again when it or its room changed. Sizes grow with the user's text size.
class Label {
public:
    Label() = default;
    explicit Label(std::string_view s, Type t = {}) { set(s, std::move(t)); }
    void set(std::string_view s, Type t = {});
    const std::string &text() const { return words; }
    bool empty() const { return words.empty(); }
    /// What it takes, at most `width`.
    Size size(float width = 100000);
    /// In the middle of `box` from top to bottom, cut off with an ellipsis when it is too long.
    void draw(Draw &d, Rect box, Argb c, Side side = START, bool rtl = false);
private:
    void lay();
    text::Page &within(float width, uint32_t align);
    std::string words;
    Type type;
    text::Page whole, narrow; // as wide as it is, and in less room
    Size takes;
    float width = -1, scale = 0;
    uint32_t align = 0;
};
/// Of Windows' own symbol font.
namespace glyphs {
enum : wchar_t {
    DOWN = 0xE70D, UP = 0xE70E, LEFT = 0xE76B, RIGHT = 0xE76C, CLOSE = 0xE711, SEARCH = 0xE721, MORE = 0xE712, CHECK = 0xE73E,
    STAR = 0xE735, STAR_EMPTY = 0xE734, CALENDAR = 0xE787, CLOCK = 0xE823, HELP = 0xE897, SHARE = 0xE72D, PLUS = 0xE710, MINUS = 0xE738,
    BACK = 0xE72B, MENU = 0xE700, FONT = 0xE8D2, COLOR = 0xE790, CARET_LEFT = 0xEDD9, CARET_RIGHT = 0xEDDA, CARET_UP = 0xEDDB,
    CARET_DOWN = 0xEDDC, FOLDER = 0xE8B7
};
}
/// In the middle of `box`, turned by `degrees`.
void glyph(Draw &d, wchar_t which, Rect box, float size, Argb c, float degrees = 0);
/// Points on where what runs right to left goes on.
inline wchar_t forth(bool rtl) { return rtl ? glyphs::LEFT : glyphs::RIGHT; }

/// "Title", "symbol|Title", or "symbol#Label|" for a symbol alone, whose label is only said.
struct Title {
    std::string symbol, text, label;
    const std::string &name() const { return text.empty() ? label : text; }
};
Title titleOf(std::string_view s);
/// A symbol and words side by side.
class Caption {
public:
    void set(std::string_view title, Type t = {}, float icon = 16);
    void set(Title title, Type t = {}, float icon = 16);
    const Title &title() const { return said; }
    bool empty() const { return said.symbol.empty() && said.text.empty(); }
    Size size(float width = 100000);
    /// With a turning ring in the symbol's place when `busy` is not below 0: how long it has been turning.
    void draw(Draw &d, Rect box, Argb c, Side side, bool rtl, double busy = -1);
    float icon = 16, gap = 6;
private:
    Title said;
    Type type;
    Label words;
};

/// Measures of `Size` in native/native.blood: 0 mini, 1 small, 2 regular, 3 large, 4 extra large.
struct Metrics { float height, font, pad, icon; };
/// The height grows with the user's text size; `font` and `icon` are for `Type` and `Caption`, which grow by themselves.
Metrics metrics(uint32_t size);

// ---- A control

class Control : public Node, public access::Speaks {
public:
    Control();
    bool off = false;

    /// Which part of it a point is on, -1 for none. A plain control is all part 0.
    virtual int partAt(Point p) { return all().contains(p) ? 0 : -1; }
    /// The user pressed a part and let go on it, or used a key or assistive technology.
    virtual void act(int part, uint32_t mods) {}
    /// Acts at once and again while it is held.
    virtual bool repeats(int part) { return false; }
    /// The part that Space and Return press, and whether Return does.
    virtual int chosen() { return 0; }
    virtual bool takesReturn() { return true; }
    /// Where the focus shows, and how round that is.
    virtual Rect ringed() { return all(); }
    virtual float round() { return 4; }
    /// False for one that only shows something.
    virtual bool takesKeys() { return true; }
    /// Whether something in it moves by itself at `ms`: `run` has it drawn until this answers false.
    virtual bool moves(double ms) { return false; }

    /// How a part looks now.
    State how(int part = 0) const;
    Rect all() const { return {0, 0, drawn.w, drawn.h}; }
    bool rtl() const { return rightToLeft(this); }
    /// A place counted from its start, for the way it runs.
    Rect turned(Rect r) const { return rtl() ? Rect{drawn.w - r.x - r.w, r.y, r.w, r.h} : r; }
    /// The color of something in it on its way to `to`, over a few frames. `which` tells one from another.
    Argb fade(int which, Argb to);
    void run();
    /// A flyout of its own came or went: it looks pressed while there is one.
    void opened(bool on) { if (open != on) { open = on; redraw(); access::changed(this); } }
    /// Runs `fn` after what is going on, if the node is still there.
    void later(std::function<void()> fn);

    int over = -1, held = -1; // the part under the pointer, and the one pressed
    bool viaKey = false;      // a key or assistive technology has it act now: a menu opens with its first item highlighted
    /// What a small label beside it says when the pointer rests on it, or the keyboard has come to it. For what shows a symbol
    /// alone.
    std::string tip;
    /// The part of it that stands beside.
    virtual Rect tipped() { return all(); }

    void draw(Draw &) override {}
    void setPaint(const VeinPaint &p) override;
    bool focusable() override { return !off && takesKeys(); }
    bool hits(Point p) override { return !off && Node::hits(p); }
    bool press(const Press &p) override;
    bool key(const Key &k) override;
    void focus(bool on, Focused how) override;
    void gone() override;
    bool axPress(uint32_t part) override;
protected:
    /// For controls that follow the pointer themselves: where a press began, went and ended. `down` answers whether it is its own.
    virtual bool down(const Press &p) { return false; }
    virtual void moved(const Press &p) {}
    virtual void up(const Press &p, bool cancelled) {}
    bool open = false;
private:
    struct Fade { int which; Argb from, to; double began; };
    std::vector<Fade> fades;
    Ticket ticket = 0;
    Timer timer = 0;
    double shown = 0;     // when it was drawn last
    bool follows = false;
    UINT keyed = 0;       // the key that holds it down
    void repeat(uint32_t ms);
    void letGo();
    void tell(int part, uint32_t mods, bool key);
    bool stirs(double ms);
    friend struct Halo;
};

/// Sends a number of a control's on its way to where it belongs now, or there at once: when it is new, when the user wants less
/// motion.
void glide(Control &c, motion::Number &n, double to, double ms = 167, bool at_once = false);

/// What a part of a node covers, in pixels of the screen, for what opens beside it.
RECT screenOf(const Node &n, Rect part);

/// Shows the small label of a control after a while, and takes it away.
void showTip(Control &c);
void hideTip(const Control *c = nullptr);

/// Has a button take Return (or Escape) when nothing that has the focus does.
void answersReturn(Control &c, bool on);
void answersEscape(Control &c, bool on);
/// Whether one there takes Escape now.
bool escapes(Window &w);

/// A list of texts, as `put_strs` wrote it.
std::vector<std::string> strings(Reader &r);

/// What native/native.blood calls its events.
enum { ON_PRESS = 4200, ON_CHOOSE, ON_VALUE, ON_TEXT, ON_SUBMIT, ON_TOKENS, ON_REFRESH, ON_SLIDE = 1100 };

}
