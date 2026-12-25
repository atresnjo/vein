// What the drawing files share: paths, pens, gradients, recordings and words, and the operations of a canvas. All of it is
// for the main thread, while something is drawn.
#pragma once
#include "../host.h"
#include <d2d1_3.h>
#include <algorithm>
#include <cmath>

namespace vein::art {

// ---- Numbers

const float PI_ = 3.14159265f;
inline Point put(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }
inline D2D1_POINT_2F at(Point p) { return {p.x, p.y}; }
/// First `a`, then `b`.
Matrix times(const Matrix &a, const Matrix &b);
/// Turns it around; false when it makes everything flat.
bool back(Matrix &m);
/// What a rectangle covers after `m`.
Rect boxed(const Matrix &m, Rect r);
/// How much longer `m` makes things.
float stretch(const Matrix &m);
const Matrix PLAIN = {{{1, 0, 0, 1, 0, 0}}};

/// How colors are read: as the app shows now, or as it would in the light or the dark.
struct Tone {
    int dark = -1; // 0 light, 1 dark
    VeinColor words{}, on{}; // a color that shows as another one (`Lit`)
    D2D1_COLOR_F of(VeinColor c) const;
};

// ---- Recordings

/// Has a context of its own draw what would be drawn with `d`, at the same place: an effect or a mask takes it from there.
/// It lies in the points of the window, and is drawn again with no transform.
class Recording {
public:
    /// `bare`: without the transform `d` has now.
    explicit Recording(const Draw &d, bool bare = false);
    ~Recording();
    Recording(const Recording &) = delete;
    ID2D1DeviceContext *dc() const { return with.Get(); }
    explicit operator bool() const { return bool(list); }
    /// What was drawn; null when that failed.
    Com<ID2D1CommandList> end();
private:
    Com<ID2D1DeviceContext> with;
    Com<ID2D1CommandList> list;
    uint32_t generation = 0;
};
/// Takes what a node draws from here on, for a Decor: `begin` in its `push`, `end` in its `pop`. In between `d.dc` is another.
class Taking {
public:
    bool begin(Draw &d);
    /// What was drawn, and `d` as it was; null when nothing was taken.
    Com<ID2D1Image> end(Draw &d);
    explicit operator bool() const { return bool(with); }
private:
    std::unique_ptr<Recording> with;
    ID2D1DeviceContext *before = nullptr;
    bool picture = false;
};
/// An effect of the shared device with its first input, or null.
Com<ID2D1Effect> effect(ID2D1DeviceContext *dc, REFCLSID id, ID2D1Image *input = nullptr);
/// `effect` with the output of another.
Com<ID2D1Effect> effect(ID2D1DeviceContext *dc, REFCLSID id, ID2D1Effect *input);
Com<ID2D1Image> outputOf(ID2D1Effect *e);
/// The bits of what lies below, where `part` of the window is (points), grown to whole pixels; and where its corner is. Null
/// where nothing can be read: in a picture, on a sheet above a video. What the layers of nodes around hold is not in it.
Com<ID2D1Bitmap1> below(Draw &d, Rect part, Point &corner);

/// Draws an image that lies in the window's points with one of `Blend` in vein/canvas.blood, 0 for normal: over what the
/// target or the innermost layer has.
void blendIn(ID2D1DeviceContext *dc, ID2D1Image *image, uint32_t mode);

// ---- Paths

class Trace {
public:
    enum Step : uint8_t { MOVE, LINE, CUBIC, CLOSE };
    std::vector<uint8_t> steps;
    std::vector<D2D1_POINT_2F> points; // one for a move or a line, three for a cubic
    Matrix by = PLAIN;                 // what is added goes through it

    bool empty() const { return steps.empty(); }
    void clear() { steps.clear(); points.clear(); }
    void move(float x, float y);
    void line(float x, float y);       // on an empty one it moves there, as the next two do before they draw
    void quad(float x1, float y1, float x, float y);
    void cubic(float x1, float y1, float x2, float y2, float x, float y);
    void close();
    /// Angles from the right, clockwise as y goes down, unless `backward`. A line leads to it from where the path is.
    void arc(float x, float y, float r, float from, float to, bool backward);
    /// On to the corner x1, y1 and around it toward x2, y2.
    void around(float x1, float y1, float x2, float y2, float r);
    void rect(float x, float y, float w, float h);
    /// Corners top left, top right, bottom right, bottom left, no larger than fit.
    void round(Rect r, const float corners[4]);
    void round(Rect r, float radius) { const float c[4] = {radius, radius, radius, radius}; round(r, c); }
    void ellipse(float x, float y, float rx, float ry);
    void add(const Trace &t);
    /// Made of the same steps, so that one can travel to the other.
    bool like(const Trace &t) const { return steps == t.steps; }

    Com<ID2D1PathGeometry> shape(bool evenly = false, const Matrix *through = nullptr) const;
private:
    Point last, first;                 // before `by`
};
Rect boundsOf(ID2D1Geometry *g);

/// How a line is drawn.
struct Line {
    float width = 1, miter = 10, phase = 0;
    uint32_t cap = 0, join = 0;        // butt, round, square; miter, round, bevel
    std::vector<float> dash;           // in points
};
/// Null for a plain one.
Com<ID2D1StrokeStyle> styleOf(const Line &l);

// ---- Gradients

struct Stop { D2D1_COLOR_F color; float at; };
Com<ID2D1Brush> linear(ID2D1DeviceContext *dc, const std::vector<Stop> &stops, Point from, Point to);
Com<ID2D1Brush> radial(ID2D1DeviceContext *dc, const std::vector<Stop> &stops, Point middle, float radius);
/// Around `middle`, clockwise from `start` radians from the right; it is good for `over`, at `scale` pixels a point.
Com<ID2D1Brush> conic(ID2D1DeviceContext *dc, const std::vector<Stop> &stops, Point middle, float start, Rect over, float scale);

/// A gradient of vein/facet.blood, as `put_gradient` writes it.
struct Ramp {
    uint32_t kind = 0; // 0 linear, 1 radial, 2 conic
    float a = 0, b = 0, c = 0;
    std::vector<std::pair<VeinColor, float>> stops;
    void read(Reader &r);
    /// A brush that fills a box of that size from 0, 0; null without stops.
    Com<ID2D1Brush> brush(ID2D1DeviceContext *dc, Size box, float scale, Tone tone = {}) const;
};

// ---- Words

/// One line of words, set as the texts around it are.
struct Said {
    Com<IDWriteTextLayout> layout;
    float width = 0, height = 0, base = 0, lead = 0; // `lead`: how far in its layout begins
};
/// With an ellipsis where it is wider than `most`, unless that is 0. Good until the next call.
const Said &say(std::string_view words, float size, uint32_t weight, bool mono, float most = 0);
void drawSaid(ID2D1DeviceContext *dc, const Said &s, Point at, D2D1_COLOR_F ink);

/// One glyph of a family with its origin at `p`: by its character, which the system's fonts help out with, or by the name it
/// has in the font. glyph.blood
extern "C" void VeinArtGlyph(ID2D1DeviceContext *dc, const char *family, uint64_t familyLength, const char *name, uint64_t nameLength, float size, float x, float y, D2D1_COLOR_F ink);
inline void drawGlyph(ID2D1DeviceContext *dc, std::string_view family, std::string_view name, float size, Point p, D2D1_COLOR_F ink) {
    VeinArtGlyph(dc, family.data(), family.size(), name.data(), name.size(), size, p.x, p.y, ink);
}

// ---- Canvases. canvas.cpp

/// Draws a picture by its name (a file's whole path, or one the app brings), or a symbol ("sf:gear"), stretched into `to`.
/// pictures.cpp
struct Pictures { virtual ~Pictures() = default; };
struct Kept;
void picture(Draw &d, std::string_view name, Rect to, D2D1_COLOR_F label, Kept *kept);

/// What a drawing keeps from one time to the next, as long as its operations stay the same: its shapes, in their order.
struct Kept {
    std::vector<Com<ID2D1Geometry>> shapes;
    std::unique_ptr<Pictures> pictures;
    std::function<void()> again; // runs when a picture in it has come
};
/// The operations of vein/canvas.blood, drawn from 0, 0 with the transform `d.dc` has.
void canvas(Draw &d, Reader ops, Size size, Tone tone, Kept *kept = nullptr);

}
