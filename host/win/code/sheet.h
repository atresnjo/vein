// What a code editor shows: a copy of its text, the rows Blood sent of it and how they are set and drawn. The bytes are
// described in base/code_view.blood. Places in the text are bytes of UTF-8, as Blood counts them; points are the node's.
#pragma once
#include "../host.h"
#include "../text/input.h"
#include <algorithm>
#include <memory>
#include <unordered_map>

namespace vein::code {

/// Of a frame's `flags`.
enum : uint32_t { READ_ONLY = 1, HAS_MORE = 2, TELLS_SCROLL = 4, WANTS_ESCAPE = 8, SHOWS_BLANKS = 16, IS_FRESH = 32, SYSTEM_MENU = 64, HAS_FOLDS = 128, CAN_UNDO = 256, CAN_REDO = 512 };
/// The parts of the editor a press can be on.
enum : uint32_t { ON_TEXT = 0, ON_NUMBERS = 1, ON_FOLDS = 2 };
static constexpr uint32_t NOWHERE = 0xFFFFFFFF;

/// The text, as Blood has it, and the UTF-16 units in which Windows counts.
class Mirror {
public:
    const std::string &all() const { return bytes; }
    uint32_t size() const { return uint32_t(bytes.size()); }
    void put(std::string s) { bytes = std::move(s); blocks.assign(1, 0); }
    void replace(uint32_t at, uint32_t gone, std::string_view with);
    /// Units in front of a place, and back; a place in the middle of a character is after it.
    uint32_t units(uint32_t place) const;
    uint32_t place(uint32_t units) const;
    uint32_t units() const { return units(size()); }
    std::wstring slice(uint32_t from, uint32_t to) const { return wide(cut(from, to)); }
    std::string_view cut(uint32_t from, uint32_t to) const;
    /// The line a place is on, from 0, and its ends without the break.
    uint32_t line(uint32_t place) const;
    uint32_t start(uint32_t place) const;
    uint32_t stop(uint32_t place) const;
private:
    static constexpr uint32_t BLOCK = 4096;
    void count(uint32_t block, uint32_t most) const;
    std::string bytes;
    mutable std::vector<uint32_t> blocks{0}; // the units in front of each block, as far as they were counted
};

/// A font in one size: the editor's, or one that marks ask for.
struct Face {
    std::wstring name;
    Com<IDWriteFontCollection> from;
    Com<IDWriteTextFormat> format;
    float size = 13, ascent = 0, descent = 0;
    float advances[97] = {}; // of the characters 32 to 126, of an e with an accent and of a Chinese one
    float even[4] = {};      // by bold | italic: the advance of all of ASCII, 0 when that is not one
    float space() const { return advances[0]; }
};
Face faceOf(std::string_view families, float size);
using Faces = std::shared_ptr<const std::vector<Face>>;

struct Insert { uint32_t at, length, place, stands, kind, bg; };
struct Run { uint32_t at, length, colors, flags; };
struct Box { uint32_t at, to, kind; };

/// The letters of a row. Rows that say the same share one, and what is wide enough to be off the side is set only once it shows.
class Laid {
public:
    /// `stops` is how wide a tab is, `x` where the row starts among the stops.
    Laid(std::string_view shown, const std::vector<Run> &runs, Faces faces, float stops, float x);
    float ascent = 0, descent = 0, end = 0;
    uint32_t bytes = 0; // that are shown
    struct Look { uint32_t from, to, colors, flags; };
    std::vector<Look> looks;
    std::wstring text;

    uint32_t unit(uint32_t byte) const { return map.empty() ? std::min(byte, bytes) : map[std::min(byte, bytes)]; }
    uint32_t byte(uint32_t unit) const;
    float x(uint32_t unit);
    uint32_t hit(float x);
    /// Draws the letters between two points of the row, its top left at `o`, its letters standing at `base`. `ink` gives the brush of
    /// a color; those of an older `epoch` are not kept. With `all`, every letter has that one.
    void draw(ID2D1DeviceContext *dc, Point o, float base, float from, float to, const std::function<ID2D1Brush *(uint32_t)> &ink, uint32_t epoch, ID2D1Brush *all = nullptr);
    const Face &face(const Look &l) const { return (*faces)[std::min<size_t>(l.flags >> 8, faces->size() - 1)]; }
private:
    /// Between tabs, and no longer than a few screens; a tab is one of its own.
    struct Piece { uint32_t from, to; float x, width, even; bool tab; Com<IDWriteTextLayout> layout; uint32_t inked = 0; };
    size_t pieceOf(uint32_t unit) const;
    IDWriteTextLayout *set(Piece &p);
    template <class F> void within(const Piece &p, F each) const;
    std::vector<Piece> pieces;
    std::vector<uint32_t> map; // for each byte its unit; empty when they are the same
    bool sorted = true;
    Faces faces;
};

struct Row {
    uint32_t row = 0, line = 0, at = 0, number = 0, flags = 0, guides = 0, behind = 0, length = 0;
    float x = 0, high = 0, base = 0;
    double y = 0;
    std::vector<uint32_t> bars;
    std::vector<Insert> inserts;
    std::vector<Box> boxes;
    std::shared_ptr<Laid> laid;
    /// Where a place of the row is among the bytes shown, past labels and before a ghost at it, and back.
    uint32_t shown(uint32_t place) const;
    uint32_t place(uint32_t shown) const;
    float xOf(uint32_t place) const { return laid->x(laid->unit(shown(place))); }
};

/// What the node's arguments begin with.
struct Frame {
    uint32_t flags = 0, rev = 0;
    float width = 0, height = 0, gutter = 0, row = 0, tab = 0, pad = 0, around = 0;
    uint32_t anchor = 0, head = 0, marked = 0, markedTo = 0, turn = 0;
    float x = 0, y = 0, tall = 0;
    uint32_t how = 0;
    float left = 0, top = 0, right = 0, bottom = 0;
    uint32_t from() const { return std::min(anchor, head); }
    uint32_t to() const { return std::max(anchor, head); }
    bool composes() const { return markedTo > marked; }
};
/// A place in what scrolls. A long file is further down than a float can tell.
struct Far { double x = 0, y = 0; };
/// The place nearest to a point, whether that is on a letter, and the part of the editor.
struct Placed { uint32_t at = 0; bool over = false; uint32_t part = ON_TEXT; };
/// What an input method wants a stretch to look like.
struct Mark { uint32_t at, to; text::Clause look; };

class Sheet {
public:
    Frame now;
    Mirror text;
    std::vector<uint32_t> carets;
    Far scroll;
    Size view;                 // what shows of it
    bool active = false;       // the editor has the keyboard
    bool lit = true;           // the caret is not in the dark part of its blinking
    std::optional<uint32_t> drop; // where something held over it would go
    std::vector<Mark> marks;   // of what is composed; without any it has one line
    // For Blood: the whole text came; a change was missed; the font is another; fonts of marks were measured; it was asked to go on
    bool got = false, lost = false, sized = false, measured = false, asked = false;
    std::optional<Rect> told;  // what Blood knows to show
    double from = 0, to = 0;   // the rows it sent, without the room above them

    void take(Reader args);
    void mirror(Reader r);     // facet 540
    void look(Reader r);       // facet 541
    void more(Reader r);       // facet 542
    /// Shows what came with the last batch. Whether the text or the selection is another one.
    bool settle();
    bool waits() const { return pending || !faces; }
    const Face *face() const { return faces ? &faces->front() : nullptr; }
    const std::vector<Face> &fonts() const { return *faces; }
    uint32_t turn() const;     // of the fonts of marks
    uint32_t version() const { return rev; }

    Size size() const { return {std::max(now.width, view.w), std::max(now.height, view.h)}; }
    Far held(Far p) const { const Size s = size(); return {now.width > 0 ? std::clamp(p.x, 0., double(s.w - view.w)) : 0, std::clamp(p.y, 0., double(s.h - view.h))}; }
    /// Where the app wants to scroll to since this was asked last.
    std::optional<Far> wants();

    /// The caret at a place, `boxes` of a stretch: only on rows that are there.
    std::optional<Rect> caret(uint32_t at);
    std::vector<Rect> boxes(uint32_t at, uint32_t to);
    /// `parts`: the numbers and folds count too, not only the text.
    Placed place(Point p, bool parts);
    const Row *rowOf(uint32_t place) const;
    /// A color by its number, as it shows now, and as the app gave it.
    uint32_t tint(uint32_t n) const;
    VeinColor raw(uint32_t n) const;
    /// The words an empty editor shows.
    const std::wstring &asks() const { return hint; }
    float textLeft() const { return float(now.gutter + now.pad - scroll.x); }

    void draw(Draw &d, Size room);
    /// The width of a caret in points.
    static float caretWidth(float scale);

private:
    struct Strip { float y, h; uint32_t lane, tint; };
    struct Ink { uint32_t argb = 0; Com<ID2D1SolidColorBrush> brush; };
    void make();
    void build();
    float topOf(const Row &r) const { return float(now.pad + r.y - scroll.y); }
    float leftOf(const Row &r) const { return textLeft() + r.x; }
    std::optional<Rect> dots(const Row &r) const;
    void resolve(ID2D1DeviceContext *dc);
    ID2D1SolidColorBrush *ink(uint32_t n);
    IDWriteTextLayout *numberOf(uint32_t n, float &width);
    void drawRow(Draw &d, Row &r, float top, float bottom, Size room);
    void drawSide(Draw &d, const Row &r, float top, float bottom);
    void drawNote(Draw &d, const std::wstring &s, float y, bool rest);
    void drawMarks(Draw &d, Row &r, float base, float bottom);
    void again(Draw &d, Row &r, float x, float to, float top, float bottom, float base, D2D1_COLOR_F back, D2D1_COLOR_F letters);

    std::string args, named, font;
    float fontSize = 0, tab = 0, rowHigh = 0, under = 0;
    bool pending = false, stale = true, stirred = false;
    uint32_t rev = 0, turned = 0;
    std::vector<Row> rows;
    std::unordered_map<std::string, std::shared_ptr<Laid>> laid; // by all that makes the letters look as they do
    Faces faces;
    VeinColor colors[31]{};
    std::vector<VeinColor> own;
    std::vector<float> rulers;
    std::vector<Strip> strip;
    std::wstring hint, rest;
    // The brushes, and what they were made for
    std::vector<Ink> inks;
    uint32_t epoch = 0, generation = 0;
    bool plain = false;        // the user has a contrast theme on
    struct Said { Com<IDWriteTextLayout> layout; float width; };
    std::unordered_map<uint32_t, Said> numbers;
    Com<IDWriteTextLayout> notes[2];
};
}
