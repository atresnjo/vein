// Texts set with DirectWrite: what is measured is what is drawn. host/win/text/layout.blood does it all; this is what C++
// builds words with and calls while it is C++.
#pragma once
#include "../picture/picture.h"
#include "../blood.h"
#include "blood_layout.h"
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
/// What a node keeps of facet 10, as it came: for text, and for kinds that set words of their own with it.
struct Type : Extra { std::string bytes; };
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
    std::string says;    // the words a view stands for when it is copied
    std::string picture; // where a picture comes from, as Blood wrote it; empty for none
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

// How words, styles and pages cross to layout.blood and back: flat_layout.cpp.
std::string bytesOf(const Words &w);
Words wordsOf(Reader &r);
Style styleFrom(Reader &r);
void styleTo(Bytes &b, const Style &s);
/// UTF-16 units that came as bytes.
std::wstring unitsOf(std::string_view b);

extern "C" {
// host/win/text/layout.blood. Words and styles go as `bytesOf` writes them and come as `wordsOf` and `styleFrom` read them.
void VeinTextStyle(const uint8_t *bytes, uint64_t length, OutText *style);
void VeinTextRead(const VeinText *t, const uint8_t *style, uint64_t styleLength, OutText *words);
/// These two put UTF-16 units in `out`, as bytes.
void VeinTextCased(const wchar_t *text, uint64_t units, const uint8_t *style, uint64_t styleLength, OutText *out);
void VeinTextCopied(const uint8_t *words, uint64_t length, uint32_t from, uint32_t to, OutText *out);
uint32_t VeinTextCopiedLength(const uint8_t *words, uint64_t length, uint32_t at);
bool VeinTextRunsBack(const wchar_t *text, uint64_t units);
/// A page, for the caller to release. `seen` gets its layout, which the caller releases too, and what the cut did.
IUnknown *VeinTextSet(const uint8_t *words, uint64_t length, float width, float height, OutText *seen);
uint64_t VeinPageUsed(IUnknown *page);
float VeinPageBaseline(IUnknown *page);
uint64_t VeinPageView(IUnknown *page, uint32_t n);
float VeinPageLead(IUnknown *page);
/// `chosen` says whether there is a selection, from `from` to `to` in `light` and `dark`; `clip` whether letters stay in the room.
void VeinPageDraw(IUnknown *page, Draw *d, plain::Point at, uint32_t fgLight, uint32_t fgDark, bool chosen, uint32_t from, uint32_t to,
                  uint32_t light, uint32_t dark, bool on, bool active, bool clip);
void VeinPageOver(IUnknown *page, Draw *d, plain::Point at, uint32_t from, uint32_t to, bool on, const D2D1_COLOR_F *back, const D2D1_COLOR_F *ink);
/// The span whose link is at a point, -1 for none.
int32_t VeinPageLink(IUnknown *page, plain::Point p, float slop);
void VeinPageRects(IUnknown *page, uint32_t at, uint32_t length, OutRects *out);
/// Each line as six numbers of four bytes: from, to, end, top, height, base.
void VeinPageLines(IUnknown *page, OutText *out);
uint32_t VeinPageLineOf(IUnknown *page, uint32_t at, bool upper);
uint32_t VeinPageHit(IUnknown *page, plain::Point p, bool *upper);
void VeinPageCaret(IUnknown *page, uint32_t at, bool upper, plain::Rect *out);
void VeinPageChosen(IUnknown *page, uint32_t from, uint32_t to, uint32_t light, uint32_t dark, bool on, bool active, OutRects *out);
}

inline Style readStyle(Reader r) {
    std::string b;
    VeinTextStyle(r.at, r.has() && r.end > r.at ? uint64_t(r.end - r.at) : 0, out(b));
    Reader back{reinterpret_cast<const uint8_t *>(b.data()), reinterpret_cast<const uint8_t *>(b.data()) + b.size()};
    return styleFrom(back);
}
inline Style styleOf(const Node *n) {
    auto *t = n ? n->get<Type>() : nullptr;
    if (!t) return {};
    auto *p = reinterpret_cast<const uint8_t *>(t->bytes.data());
    return readStyle(Reader{p, p + t->bytes.size()});
}
inline Words read(const VeinText &t, const Style &style) {
    Bytes s;
    styleTo(s, style);
    std::string b;
    VeinTextRead(&t, reinterpret_cast<const uint8_t *>(s.b.data()), s.b.size(), out(b));
    Reader r{reinterpret_cast<const uint8_t *>(b.data()), reinterpret_cast<const uint8_t *>(b.data()) + b.size()};
    return wordsOf(r);
}
/// The letters as the style shows them: capitals, small ones, or a capital in front of each word.
inline std::wstring cased(std::wstring s, const Style &style) {
    if (!style.letters || s.empty()) return s;
    Bytes y;
    styleTo(y, style);
    std::string o;
    VeinTextCased(s.data(), s.size(), reinterpret_cast<const uint8_t *>(y.b.data()), y.b.size(), out(o));
    return unitsOf(o);
}
/// A stretch as it is copied: the words of the views in it, nothing for a picture. And how many units are copied of what
/// is in front of a place.
inline std::wstring copied(const Words &w, uint32_t from, uint32_t to) {
    const std::string b = bytesOf(w);
    std::string o;
    VeinTextCopied(reinterpret_cast<const uint8_t *>(b.data()), b.size(), from, to, out(o));
    return unitsOf(o);
}
inline uint32_t copiedLength(const Words &w, uint32_t at) { const std::string b = bytesOf(w); return VeinTextCopiedLength(reinterpret_cast<const uint8_t *>(b.data()), b.size(), at); }
/// Whether a text runs right to left: its first letter with a direction says so.
inline bool runsBack(std::wstring_view s) { return VeinTextRunsBack(s.data(), s.size()); }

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
    Size used() const { const uint64_t p = code ? VeinPageUsed(code.Get()) : 0; return {unpacked(p >> 32), unpacked(p)}; }
    /// The first line's baseline, from the top.
    float baseline() const { return code ? VeinPageBaseline(code.Get()) : words.size; }
    /// The upper left corner of view `n`, 0, 0 when it is cut away.
    Point view(uint32_t n) const { const uint64_t p = code ? VeinPageView(code.Get(), n) : 0; return {unpacked(p >> 32), unpacked(p)}; }
    /// How far down a text that became smaller starts.
    float lead() const { return code ? VeinPageLead(code.Get()) : 0; }
    void draw(Draw &d, Point at, VeinColor fg) { draw(d, at, fg, nullptr); }
    /// The span whose link is at `p`, or null.
    const Span *link(Point p, float slop = 0) const {
        const int32_t i = code ? VeinPageLink(code.Get(), plain::of(p), slop) : -1;
        return i >= 0 && size_t(i) < words.spans.size() ? &words.spans[size_t(i)] : nullptr;
    }
    /// A range as rectangles, one for each line it is on.
    std::vector<Rect> rects(uint32_t at, uint32_t length) const { std::vector<Rect> all; if (code) VeinPageRects(code.Get(), at, length, out(all)); return all; }

    // For selecting and typing. Places are in `words`, and all of it from the top of the first line, below `lead`.
    /// A line: its first place, the last on it, where the next begins, and where it stands.
    struct Line { uint32_t from, to, end; float top, height, base; };
    const std::vector<Line> &lines() const;
    /// The line a place is on. At a break the text made by itself it is the next one, with `upper` the one above.
    size_t lineOf(uint32_t at, bool upper = false) const { return code ? VeinPageLineOf(code.Get(), at, upper) : 0; }
    /// The place nearest to a point, and whether that is the end of a line that breaks there by itself.
    uint32_t hit(Point p, bool *upper = nullptr) const { bool up = false; const uint32_t at = code ? VeinPageHit(code.Get(), plain::of(p), &up) : 0; if (upper) *upper = up; return at; }
    /// The caret at a place: x, the top, 0, the height of the letters.
    Rect caret(uint32_t at, bool upper = false) const { plain::Rect r{0, 0, 0, words.size * 1.33f}; if (code) VeinPageCaret(code.Get(), at, upper, &r); return {r.x, r.y, r.w, r.h}; }
    /// What is selected. Without a color of its own it is the system's, letters included; `on` when the line break after
    /// the text is selected too; not `active` when the window is in the back.
    struct Chosen { uint32_t from = 0, to = 0; VeinColor color{}; bool on = false, active = true; };
    /// Its boxes, each as high as its line, the breaks a little wide.
    std::vector<Rect> chosen(const Chosen &c) const {
        std::vector<Rect> all;
        if (code) VeinPageChosen(code.Get(), c.from, c.to, c.color.light, c.color.dark, c.on, c.active, out(all));
        return all;
    }
    void draw(Draw &d, Point at, VeinColor fg, const Chosen *c) {
        if (!code) return;
        const Chosen none;
        const Chosen &s = c ? *c : none;
        VeinPageDraw(code.Get(), &d, plain::of(at), fg.light, fg.dark, c != nullptr, s.from, s.to, s.color.light, s.color.dark, s.on, s.active, words.style.cut >= 3);
    }
    /// A stretch again over what is drawn already, on `back` with letters in `ink`.
    void over(Draw &d, Point at, const Chosen &c, D2D1_COLOR_F back, D2D1_COLOR_F ink) { if (code) VeinPageOver(code.Get(), &d, plain::of(at), c.from, c.to, c.on, &back, &ink); }
    /// A place in the text as it was given, and back: `end` is for the end of a stretch, which takes the ellipsis in.
    uint32_t given(uint32_t at) const { return at <= gone ? at : at - gone - dots + goneTo; }
    uint32_t laid(uint32_t at, bool end = false) const { return at <= gone ? at : at >= goneTo ? at - goneTo + gone + dots : gone + (end ? dots : 0); }
    uint32_t gone = 0, goneTo = 0, dots = 0; // what a cut took, in the given text, and how long the ellipsis is

    /// layout.blood's page, and what it said of it when it was set.
    Com<IUnknown> code;
    void take(const std::string &seen);
private:
    static float unpacked(uint64_t half) { const uint32_t b = uint32_t(half); float f; memcpy(&f, &b, 4); return f; }
    mutable std::vector<Line> known;
    mutable bool knows = false;
};
/// Sets the words in a room; a height below 0 is no limit.
inline Page set(const Words &w, float width, float height) {
    Page p;
    p.words = w;
    p.width = width; p.height = height;
    const std::string b = bytesOf(w);
    std::string seen;
    p.code.Attach(VeinTextSet(reinterpret_cast<const uint8_t *>(b.data()), b.size(), width, height, out(seen)));
    p.take(seen);
    return p;
}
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
