// The text of the rich text editor: what the document says of it, set paragraph by paragraph, so that a change sets only
// the paragraphs it is in, and where everything in it is. What base/rich_view.blood writes is read here, by its rules.
// Places are UTF-16 units; points are from the top left of the text, below and beside the editor's insets.
#pragma once
#include "../text/edit.h"
#include "../text/layout.h"
#include <memory>

namespace vein::rich {

/// Of the editor.
enum : uint32_t {
    READ_ONLY = 1, SCROLLS = 2, MINE = 4, WANTS = 8, UNCORRECTED = 16, TAKES_BACK = 32, LISTS = 64, TABS = 128, UNDOES = 256, REDOES = 512,
    GRIPS = 1024, OPENS = 2048, CELL = 4096, BLANK = 8192, ESCAPES = 16384, DELETES = 32768, LEAVES = 65536, FROM_RIGHT = 131072
};
/// Of a paragraph.
enum : uint32_t { L_CODE = 1, L_RULE = 2, L_SOLID = 4, L_TASK = 8, L_CHECKED = 16, L_JUSTIFIED = 32, L_HEADING = 64 };
/// Of a stretch of letters.
enum : uint32_t { ITALIC = 1, MONO = 2, UNDER = 4, STRUCK = 8, SUB = 16, SUPER = 32, LINK = 64, FAMILY = 128, WORDS = 256, VIEW = 512 };

/// Stands in the text for an atom, a table or a rule.
inline constexpr wchar_t HELD = 0xFFFC;
/// It ends a paragraph, or is a thing of its own: only the document takes it out or puts it in.
inline bool joint(wchar_t c) { return c == L'\n' || c == HELD; }
inline bool joined(std::wstring_view s) { for (wchar_t c : s) if (joint(c)) return true; return false; }

/// How a stretch of letters looks, and the atom it is.
struct Run {
    uint32_t flags = 0, weight = 400, atom = 0;
    float size = 14;
    VeinColor fg{}, bg{};
    std::string link, title, family, words;
    bool operator==(const Run &o) const;
    /// Of its letters: small ones are smaller, and stand higher or lower by `rise`.
    float points() const { return flags & (SUB | SUPER) ? size * 0.72f : size; }
    float rise() const { return flags & SUPER ? size * 0.35f : flags & SUB ? size * -0.15f : 0; }
    VeinColor ink() const { return clear(fg) ? VeinColor{1, 1} : fg; }
    /// An atom that a view of the app's stands for, or one with words.
    bool view() const { return flags & VIEW || (flags & WORDS && words.empty()); }
    bool says() const { return flags & WORDS && !words.empty(); }
};
using RunRef = std::shared_ptr<const Run>;
/// How far its letters reach above and below the line, and its capitals.
struct Face { float up = 0, down = 0, cap = 0; };
Face faceOf(const Run &r);
struct Piece { uint32_t length = 0; RunRef run; };

/// A box around paragraphs, as one of them has it: whether it begins and ends there, and its room above and below.
struct Box {
    uint32_t number = 0;
    bool first = false, last = false;
    float place = 0, end = 0, over = 0, under = 0;
    VeinColor back{}, bar{};
    bool operator==(const Box &o) const;
};
/// How a paragraph is dressed beyond its letters.
struct Dress {
    uint32_t flags = 0, level = 0, align = 0, depth = 0;
    float inset = 0, tail = 0, above = 0, below = 0, spacing = 0;
    VeinColor marker{}, bar{}, back{};
    std::wstring mark;
    std::vector<float> bars;
    std::vector<Box> boxes; // from the outside in
    Run base;
    bool first = true, last = true; // of a block of code, whose lines are paragraphs
    bool operator==(const Dress &o) const;
};
using DressRef = std::shared_ptr<const Dress>;

/// An atom in a line: the words it is, or room for its view.
struct Atom { uint32_t at = 0; RunRef run; Size size; text::Page words; };

struct Para {
    std::wstring text; // without its line break
    std::vector<Piece> pieces; // all of the text
    DressRef dress;
    uint32_t from = 0;
    // As it is set
    bool set = false, rtl = false;
    text::Page page, mark;
    std::vector<text::Page::Line> lines;
    std::vector<Atom> atoms;
    float x = 0, width = 0, high = 0, markWide = 0;
    float outer = 0, top = 0, bottom = 0; // with the room around it, and its first line
    std::vector<uint32_t> inks; // the colors its layout has now
    uint32_t inked = 0;

    uint32_t to() const { return from + uint32_t(text.size()); }
    bool is(uint32_t flag) const { return dress->flags & flag; }
    /// The run a place is in, that of the letter before it for a caret.
    const Run &run(uint32_t at) const;
};
/// Where the letters of a paragraph are, from the top of the first line's to the bottom of the last one's.
struct Row { float top = 0, bottom = 0, base = 0; };
struct Line { uint32_t from = 0, to = 0, end = 0; float top = 0, height = 0; };
/// What a change did to the places in the text.
struct Moves {
    struct One { uint32_t at, length, put; };
    std::vector<One> all;
    uint32_t of(uint32_t at) const;
};

/// What is drawn over the plain text: the selection, in a color of the app's or as the system shows it.
struct Marks { uint32_t from = 0, to = 0; VeinColor color{}; bool active = true; };

Run readRun(Reader &r, uint32_t *length = nullptr);

class Story {
public:
    Story();
    /// How large the view of an atom is now.
    std::function<Size(uint32_t atom)> sizeOf;
    bool fromRight = false; // what has no letter runs as the view does

    // ---- The text

    const std::vector<Para> &paras() const { return all; }
    uint32_t length() const { return all.back().to(); }
    std::wstring text() const;
    std::wstring slice(uint32_t from, uint32_t to) const;
    /// An edit of the user's: `with` for a stretch, looking like `run`.
    void edit(uint32_t at, uint32_t length, std::wstring_view with, const RunRef &run);
    /// The blocks that follow in `r` for the text from `from` up to the last `left` units; `more`: paragraphs follow. False
    /// when that does not fit the text there is.
    bool patch(Reader &r, uint32_t from, uint32_t left, bool more, uint32_t count, Moves &moves);
    size_t paraOf(uint32_t at) const;
    const Para &para(uint32_t at) const { return all[paraOf(at)]; }
    /// The run of a letter, or null at the end of a paragraph.
    const Run *letter(uint32_t at) const;
    /// The link around a letter, as far as it goes on, or an empty stretch.
    std::pair<uint32_t, uint32_t> linkAt(uint32_t at) const;

    // ---- Where it is

    void room(float w);
    float width() const { return wide; }
    /// The views of these atoms have another size.
    void resized();
    /// As high as all of it, and as wide as its widest line.
    Size size();
    /// How wide it would be without wrapping, but for the views that are blocks of their own; and how wide the widest
    /// view in a line needs it to be.
    float natural();
    float widest();
    uint32_t hit(Point p, bool *upper = nullptr);
    /// The letter at a point, or -1.
    int64_t letterAt(Point p);
    /// x, the top, 0, and the height of the letters there.
    Rect caret(uint32_t at, bool upper = false);
    Line line(uint32_t at, bool upper = false);
    std::vector<Rect> rects(uint32_t from, uint32_t to, float top = -1e9f, float bottom = 1e9f);
    /// The box of a stretch, or of the caret in its line, as high as the lines are.
    Rect box(uint32_t from, uint32_t to);
    Row row(size_t para);
    size_t paraAt(float y);
    /// The box of a task, before its first line.
    Rect taskBox(size_t para);
    /// Where a block dragged to a height goes: the start of the paragraph it goes before (-1 for the end), and the height
    /// of that place.
    struct Gap { int64_t at = -1; float y = 0; };
    Gap gapAt(float y);
    /// Calls `each` with every atom that is a view: its number and its top left.
    void views(const std::function<void(uint32_t atom, Point at)> &each);

    // ---- Drawing

    /// What of it is between `top` and `bottom`, with its own top left at `at`.
    void draw(Draw &d, Point at, float top, float bottom, const Marks *selected);
    /// A stretch again, on `back` with letters in `ink`: what an input method marks.
    void over(Draw &d, Point at, uint32_t from, uint32_t to, D2D1_COLOR_F back, D2D1_COLOR_F ink);

private:
    void number();
    void ready();
    void lay(Para &p);
    void drawBoxes(Draw &d, Point at, size_t i, std::vector<uint32_t> &drawn);
    void drawBehind(Draw &d, Point at, size_t i);
    void drawLead(Draw &d, Point at, size_t i);
    std::vector<Rect> chosen(size_t i, uint32_t from, uint32_t to) const;
    std::vector<Para> all; // never empty
    float wide = 0, high = 0, widestLine = 0;
    bool placed = false;
};
}
