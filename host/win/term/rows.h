// What a terminal shows, row by row: the bytes of base/term_view.blood, where the columns are in them, and how a row is drawn.
#pragma once
#include "../host.h"
#include <memory>
#include <optional>

namespace vein::term {

/// Cells that look the same. A color is 0 for the terminal's own, or has a number or red, green and blue.
struct Cells { uint32_t at, count, fg, bg, style; };
enum { BOLD = 1, DIM = 2, ITALIC = 4, UNDER = 8, INVERSE = 16, HIDDEN = 32, STRIKE = 64 };
/// The places in a terminal's colors; from ANSI on the 16 that have numbers.
enum { TEXT, BACK, CURSOR, SELECTION, ANSI };

/// The font of a terminal, in its four faces, and its cells: as wide as an "M", in whole pixels.
struct Faces {
    std::string families;
    float size = 0, scale = 0;        // in points, and the pixels in one
    float cell = 0, ascent = 0, descent = 0, middle = 0; // the middle of its small letters, above the baseline
    Com<IDWriteFontFace> faces[4];    // plain, bold, italic, both
    Com<IDWriteTextFormat> formats[4];
    Com<IDWriteTypography> plain;     // without ligatures, which would leave their cells
    uint16_t glyphs[4][95] = {};      // of ASCII from the blank on
    std::wstring name;
    uint32_t made = 0;                // another number each time
    /// False when there is no such font at all.
    bool make(std::string_view families, float size, float scale);
    explicit operator bool() const { return faces[0] != nullptr; }
};

/// Letters of one stretch, ready to be drawn from the left end of the row on its baseline.
struct Ink {
    uint32_t run = 0;
    Com<IDWriteFontFace> face;
    float size = 0;
    std::vector<uint16_t> glyphs;
    std::vector<float> steps;
    std::vector<DWRITE_GLYPH_OFFSET> moved;
    float x = 0;
    // Or a picture of a letter, an emoji's
    Com<IDWriteTextLayout> layout;
    float up = 0;                     // from its top to its baseline
};

class Row {
public:
    explicit Row(std::string body);
    const std::string body;           // all that makes it look as it does
    std::vector<Cells> runs;
    std::wstring text;                // without the blanks at its end
    /// For each cell with text how many units it has, doubled, and 1 more for a wide one. Empty when each is one letter.
    std::vector<uint8_t> units;

    /// How many units are before a column, and the column that a unit is in.
    uint32_t unitsAt(uint32_t col) const;
    uint32_t colAt(uint32_t unit) const;
    /// How many cells the letter at a column has.
    uint32_t wideAt(uint32_t col) const;
    const std::vector<Ink> &inks(const Faces &f);
private:
    void ascii(const Faces &f, uint32_t run);
    void letters(const Faces &f, uint32_t run);
    std::vector<Ink> drawn;
    uint32_t drawnFor = 0;
};

/// A color of a row as it shows; none when it is clear. `own` is what stands for 0.
std::optional<D2D1_COLOR_F> shade(uint32_t packed, uint32_t own, const VeinColor (&colors)[20]);
/// The same for who asks how the text looks.
VeinColor named(uint32_t packed, uint32_t own, const VeinColor (&colors)[20]);
void draw(Draw &d, const Ink &i, Point at, ID2D1Brush *b);
/// A line of text in the plain face, for what is being composed.
Com<IDWriteTextLayout> line(const Faces &f, const std::wstring &s, uint32_t face = 0);

}
