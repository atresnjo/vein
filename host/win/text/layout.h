// Texts set with DirectWrite: what is measured is what is drawn.
#pragma once
#include "../picture/picture.h"
#include "../blood.h"
#include <dwrite_3.h>
#include <unordered_map>
#include <utility>

namespace vein::text {

/// The bytes of facet 10, a `Type` of vein/text.blood.
struct Style {
    uint32_t flags = 0;
    float scale = 1, lineHeight = 0, spacing = 0, shrink = 1;
    uint32_t under = 0, through = 0;
    VeinColor rule{};
    uint32_t letters = 0, cut = 0, reading = 0;
    VeinColor selection{}, shadow{};
    float x = 0, y = 0, blur = 0;
    std::string family;
    float underWidth = 0, underGap = 0;
    bool given = false;
};
enum { T_ITALIC = 1, T_TABULAR = 2, T_OLD_DIGITS = 4, T_SMALL_CAPS = 8, T_JUSTIFY = 16, T_SELECTABLE = 32, T_RUNS = 64, T_MONO = 128, T_RISE = 256, T_PICTURE = 512, T_RULED = 1024, T_VIEW = 2048 };
Style readStyle(Reader r);
/// What a node keeps of facet 10, as it came: for text, and for kinds that set words of their own with it.
struct Type : Extra { std::string bytes; };
Style styleOf(const Node *n);
/// A node that is one of these hears that its facet 10 or 616 changed.
struct Restyled { virtual void restyled() = 0; protected: ~Restyled() = default; };

/// A stretch of a text that differs from the rest. Places are UTF-16 units in the text as it is set.
struct Span {
    uint32_t at = 0, length = 0;
    VeinColor fg{}, bg{};
    float radius = 0, size = 0, spacing = 0, rise = 0;
    uint32_t weight = 0, flags = 0, under = 0, through = 0;
    VeinColor rule{};
    float underWidth = 0, underGap = 0;
    std::string family, link;
    // A view or a picture among the words
    bool holds = false;
    uint32_t sits = 0;
    float width = 0, height = 0, base = -1;
    std::string says; // the words a view stands for when it is copied
    pics::PicRef picture; // null while it loads
};

/// A text with everything about it that does not depend on how much room there is.
struct Words {
    std::wstring text;
    std::vector<Span> spans;
    Style style;
    float size = 14;
    uint32_t weight = 400, align = 0, lines = 0;
    bool mono = false;
    VeinColor fg{};
    std::vector<uint32_t> views; // where the views stand, in their order
};
Words read(const VeinText &t, const Style &style);
/// The letters as the style shows them: capitals, small ones, or a capital in front of each word.
std::wstring cased(std::wstring s, const Style &style);
/// A stretch as it is copied: the words of the views in it, nothing for a picture. And how many units are copied of what
/// is in front of a place.
std::wstring copied(const Words &w, uint32_t from, uint32_t to);
uint32_t copiedLength(const Words &w, uint32_t at);
/// Whether a text runs right to left: its first letter with a direction says so.
bool runsBack(std::wstring_view s);

/// A text in its room.
class Page {
public:
    Words words;                       // as set: with an ellipsis where it was cut
    Com<IDWriteTextLayout> layout;
    float shrunk = 1;
    bool cut = false;
    float width = 0, height = 0;       // of the room
    std::vector<bool> hidden;          // the views a cut took away

    /// What the words take: a point more than they are wide, so that they fit again.
    Size used() const;
    /// The first line's baseline, from the top.
    float baseline() const;
    /// The upper left corner of view `n`, 0, 0 when it is cut away.
    Point view(uint32_t n) const;
    /// How far down a text that became smaller starts.
    float lead() const;
    void draw(Draw &d, Point at, VeinColor fg);
    /// The span whose link is at `p`, or null.
    const Span *link(Point p, float slop = 0) const;
    /// A range as rectangles, one for each line it is on.
    std::vector<Rect> rects(uint32_t at, uint32_t length) const;

    // For selecting and typing. Places are in `words`, and all of it from the top of the first line, below `lead`.
    /// A line: its first place, the last on it, where the next begins, and where it stands.
    struct Line { uint32_t from, to, end; float top, height, base; };
    const std::vector<Line> &lines() const;
    /// The line a place is on. At a break the text made by itself it is the next one, with `upper` the one above.
    size_t lineOf(uint32_t at, bool upper = false) const;
    /// The place nearest to a point, and whether that is the end of a line that breaks there by itself.
    uint32_t hit(Point p, bool *upper = nullptr) const;
    /// The caret at a place: x, the top, 0, the height of the letters.
    Rect caret(uint32_t at, bool upper = false) const;
    /// What is selected. Without a color of its own it is the system's, letters included; `on` when the line break after
    /// the text is selected too; not `active` when the window is in the back.
    struct Chosen { uint32_t from = 0, to = 0; VeinColor color{}; bool on = false, active = true; };
    /// Its boxes, each as high as its line, the breaks a little wide.
    std::vector<Rect> chosen(const Chosen &c) const;
    void draw(Draw &d, Point at, VeinColor fg, const Chosen *selected);
    /// A stretch again over what is drawn already, on `back` with letters in `ink`.
    void over(Draw &d, Point at, const Chosen &c, D2D1_COLOR_F back, D2D1_COLOR_F ink);
    /// A place in the text as it was given, and back: `end` is for the end of a stretch, which takes the ellipsis in.
    uint32_t given(uint32_t at) const { return at <= gone ? at : at - gone - dots + goneTo; }
    uint32_t laid(uint32_t at, bool end = false) const { return at <= gone ? at : at >= goneTo ? at - goneTo + gone + dots : gone + (end ? dots : 0); }
    uint32_t gone = 0, goneTo = 0, dots = 0; // what a cut took, in the given text, and how long the ellipsis is
private:
    uint32_t inkGeneration = 0;
    std::vector<uint32_t> inks;
    mutable std::vector<Line> known;
    mutable float up = -1, down = 0; // of the letters around the baseline, whatever the lines' height
    void color(ID2D1DeviceContext *dc);
    /// Underlines and lines through; with `all` every one in that color, as on letters of a selection.
    void drawRules(Draw &d, Point at, VeinColor fg, const D2D1_COLOR_F *all = nullptr);
};
/// Sets the words in a room; a height below 0 is no limit.
Page set(const Words &w, float width, float height);
/// How the system shows a selection where nothing else is said: its color, and that of the letters on it.
inline constexpr VeinColor SELECTED{9, 9}, ON_SELECTED{10, 10};

// Fonts: fonts.blood.
extern "C" {
void VeinTextSetFamily(const char *families, uint64_t length);
/// Puts the family's name in `name`, and gives the collection it is in, which the caller releases; null for the system's.
IDWriteFontCollection *VeinTextFamily(const char *families, uint64_t length, bool mono, float size, OutWide *name);
void VeinTextPaintEmoji(IDWriteTextLayout *layout, const wchar_t *text, uint64_t units);
void VeinTextAddFont(const uint8_t *file, uint64_t size, OutText *family);
}
/// The families that text without its own is set in; "" is the system's.
inline void setFamily(std::string_view families) { VeinTextSetFamily(families.data(), families.size()); }
/// The first of `families` there is, and the collection it is in (null for the system's).
inline std::pair<std::wstring, Com<IDWriteFontCollection>> family(std::string_view families, bool mono, float size) {
    std::pair<std::wstring, Com<IDWriteFontCollection>> f;
    f.second.Attach(VeinTextFamily(families.data(), families.size(), mono, size, out(f.first)));
    return f;
}
/// Gives every emoji of `s` that is asked for as a picture the font with the pictures.
inline void paintEmoji(IDWriteTextLayout *l, std::wstring_view s) { if (s.find(wchar_t(0xFE0F)) != s.npos) VeinTextPaintEmoji(l, s.data(), s.size()); }
/// Adds a font from its file's bytes; its family, or "" when it is none.
inline std::string addFont(std::string_view file) { std::string family; VeinTextAddFont(reinterpret_cast<const uint8_t *>(file.data()), file.size(), out(family)); return family; }
}
