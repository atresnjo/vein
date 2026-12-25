// The parts of the SVG reader, for svg_*.cpp alone.
#pragma once
#include "inside.h"
#include <d2d1_1helper.h>
#include <deque>
#include <map>
#include <set>

namespace vein::pics::svg {

const size_t MOST_NODES = 200000, MOST_RULES = 4000, MOST_VISITS = 400000;
const int MOST_DEEP = 120;
const double MOST_LAYERS = 48 << 20; // pixels of all that is drawn aside at a time
const double PI = 3.14159265358979323846;

using Text = std::string_view;
/// Without the spaces around it.
Text trim(Text t);
bool blank(char c);
inline bool starts(Text t, Text with) { return t.substr(0, with.size()) == with; }

// ---- Numbers. svg_path.cpp

struct Scan {
    Text t;
    size_t at = 0;
    bool end() const { return at >= t.size(); }
    char now() const { return at < t.size() ? t[at] : 0; }
    void skip();
    bool number(double &out);
    bool flag(bool &out);
};
std::vector<double> numbers(Text t, size_t most);
/// A length in points: `whole` is what a percentage is of, `em` the size of the font.
double length(Text t, double whole, double em, double none);
/// A share: `0.5` or `50%`.
double share(Text t, double none);

// ---- Geometry. svg_path.cpp

struct P { double x = 0, y = 0; };
struct Box {
    double x = INFINITY, y = INFINITY, w = 0, h = 0;
    bool null() const { return x == INFINITY; }
    double right() const { return x + w; }
    double bottom() const { return y + h; }
    void add(P p);
    void cover(const Box &b) { if (!b.null()) { add({b.x, b.y}); add({b.right(), b.bottom()}); } }
};
Box shared(const Box &a, const Box &b); // null when they do not meet
/// x' = a x + c y + e, y' = b x + d y + f
struct M {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    P operator()(P p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
    Box box(const Box &r) const;
    double area() const { return std::abs(a * d - b * c); }
    double sx() const { return std::hypot(a, b); }
    double sy() const { return std::hypot(c, d); }
    bool level() const { return (std::abs(b) < 1e-9 && std::abs(c) < 1e-9) || (std::abs(a) < 1e-9 && std::abs(d) < 1e-9); }
    M inverse() const;
    Matrix d2d() const { return D2D1::Matrix3x2F(float(a), float(b), float(c), float(d), float(e), float(f)); }
};
/// First `one`, then `two`.
M then(const M &one, const M &two);
inline M moved(double x, double y) { return {1, 0, 0, 1, x, y}; }
inline M sized(double x, double y) { return {x, 0, 0, y, 0, 0}; }
M turned(double angle);
/// Of a unit square into `b`.
inline M into(const Box &b) { return {b.w, 0, 0, b.h, b.x, b.y}; }
/// The attribute `transform`.
M transformOf(Text t);

struct Path {
    enum : uint8_t { MOVE, LINE, CURVE, CLOSE };
    std::vector<uint8_t> steps;
    std::vector<P> points; // one, one, three, none
    bool empty() const { return steps.empty(); }
    void move(P p) { steps.push_back(MOVE); points.push_back(p); }
    void line(P p) { steps.push_back(LINE); points.push_back(p); }
    void curve(P a, P b, P c) { steps.push_back(CURVE); points.insert(points.end(), {a, b, c}); }
    void quad(P from, P by, P to) { curve({from.x + (by.x - from.x) * 2 / 3, from.y + (by.y - from.y) * 2 / 3}, {to.x + (by.x - to.x) * 2 / 3, to.y + (by.y - to.y) * 2 / 3}, to); }
    void close() { steps.push_back(CLOSE); }
    void rect(const Box &r, double rx = 0, double ry = 0);
    void ellipse(P center, double rx, double ry);
    void add(const Path &p) { steps.insert(steps.end(), p.steps.begin(), p.steps.end()); points.insert(points.end(), p.points.begin(), p.points.end()); }
    Path through(const M &m) const;
    Box bounds() const;
    Com<ID2D1PathGeometry> geometry(ID2D1Factory *f, bool evenOdd) const;
};
/// A path's `d`. One that goes wrong is drawn up to there.
Path pathOf(Text d);

/// Where a path bends, and which way it goes in and out there, for markers.
struct Bend { P at, in, out; };
std::vector<Bend> bends(const Path &p);

// ---- Colors. svg_read.cpp

struct Ink { double r = 0, g = 0, b = 0, a = 1; };
std::optional<Ink> ink(Text t);
bool sameWord(Text a, Text b); // in any case

// ---- The file. svg_read.cpp

/// Its `tag` is empty for a piece of text. Over its attributes lies what style sheets and `style` say.
struct Node {
    std::string tag, text;
    std::vector<std::pair<std::string, std::string>> at;
    std::vector<Node *> kids;
    Node *up = nullptr;
    PixelsRef drawn; // an SVG in this one, read with it
    bool is(Text t) const { return tag == t; }
    const std::string *find(Text name) const { for (auto &a : at) if (a.first == name) return &a.second; return nullptr; }
    bool has(Text name) const { return find(name); }
    Text operator[](Text name) const { auto *s = find(name); return s ? Text(*s) : Text(); }
    void set(Text name, Text value);
};
struct File {
    std::deque<Node> all;
    Node *root = nullptr;
    std::map<std::string, Node *, std::less<>> ids;
    bool blends = false; // something in it says how it mixes with what is behind it
    Node *id(Text name) const { auto it = ids.find(name); return it == ids.end() ? nullptr : it->second; }
};
/// Null for what has no `svg` at its root.
std::unique_ptr<File> parse(std::string_view xml);
/// `#id` out of `#id`, `url(#id)` and `url("#id")`.
Text named(Text t);

// ---- Styles. svg_read.cpp

enum : uint8_t { NONE, FLAT, CURRENT, REF };
struct Paint { uint8_t kind = NONE; Ink ink{0, 0, 0, 0}; Text ref; };
/// What a node hands down to those in it. The texts are the file's. `marks`: the paints of the line a marker stands on.
struct Look {
    Paint fill{FLAT, {}, {}}, stroke, markFill, markStroke;
    Ink color, markColor;
    double fillOpacity = 1, strokeOpacity = 1, width = 1, miter = 4, dashAt = 0, size = 16, spacing = 0;
    D2D1_CAP_STYLE cap = D2D1_CAP_STYLE_FLAT;
    D2D1_LINE_JOIN join = D2D1_LINE_JOIN_MITER_OR_BEVEL;
    bool evenOdd = false, clipEvenOdd = false, hidden = false, strokeFirst = false, italic = false, keepSpace = false, linear = true, marks = false;
    int anchor = 0, weight = 400, line = 0;
    Text family, dashes, markerStart, markerMid, markerEnd;
};
Look inside(const Look &up, const Node &n);
/// A node's own style by where it stands in the file, for what is drawn from elsewhere.
Look natural(const Node *n);

// ---- Text. svg_text.cpp

/// Words set in one style: their outline from 0, 0 on the line, and the glyphs that bring colors of their own.
struct Set {
    struct Layer { Path path; Ink ink; bool plain; }; // `plain`: in the color of the text
    Path path;
    std::vector<Layer> colored;
    double advance = 0;
};
struct Font {
    Com<IDWriteTextFormat> format;
    double up = 0, down = 0, x = 0; // of its letters: over the line, under it, and an x
};
Font fontOf(const Look &s);
Set setWords(const std::wstring &words, const Look &s, const Font &f);

}
