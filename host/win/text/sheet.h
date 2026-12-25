// The text of a field or an area as it is set: a `Page` for each paragraph, so that typing sets only the one it is in.
#pragma once
#include "edit.h"
#include "layout.h"

namespace vein::text {

class Sheet {
public:
    /// How the words look (their text does not count), and whether every letter shows as a dot.
    void look(const Words &w, bool hides);
    /// The room it has. Without `wraps` a paragraph is one line, as long as it is, and `w` is only what it is aligned in.
    void room(float w, bool wraps);
    void write(std::wstring_view s);

    /// As wide as its widest line, and as high as all of them.
    Size size() const { return {wide, high}; }
    uint32_t length() const { return units; }
    uint32_t hit(Point p, bool *upper = nullptr) const;
    Rect caret(uint32_t at, bool upper = false) const;
    /// The first place of the line and the last on it.
    std::pair<uint32_t, uint32_t> line(uint32_t at, bool upper = false) const;
    /// The same with the break at its end, and where it stands.
    Page::Line lineBox(uint32_t at, bool upper = false) const;
    bool runsBack(uint32_t at) const;
    /// A stretch as boxes, those between `top` and `bottom` only.
    std::vector<Rect> rects(uint32_t from, uint32_t to, float top = 0, float bottom = 1e9f) const;
    /// Draws what is between `top` and `bottom`, both from its own top; that is at `at`.
    void draw(Draw &d, Point at, float top, float bottom, VeinColor fg, const Page::Chosen *selected);
    /// A stretch again, on `back` with letters in `ink`: what an input method marks.
    void over(Draw &d, Point at, uint32_t from, uint32_t to, D2D1_COLOR_F back, D2D1_COLOR_F ink);
    /// The paragraphs, for who goes through them: where each begins, how long it is without its break, how long that is, and its top.
    struct Part { uint32_t from = 0, length = 0, apart = 0; float top = 0; };
    const std::vector<Part> &parts() const { return index; }
    std::wstring_view textOf(size_t part) const { return pages[part].text; }

private:
    struct Set { std::wstring text; Page page; float wide = 0, high = 0; };
    void lay(Set &s);
    void stack();
    size_t partOf(uint32_t at) const;
    size_t partAt(float y) const;
    Words words;
    bool hides = false, wraps = true;
    float width = 0, wide = 0, high = 0;
    uint32_t units = 0;
    mutable std::vector<Set> pages; // as many as `index`
    std::vector<Part> index;
};
}
