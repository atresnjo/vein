// What the drawing files that are C++ still share. Behind it is Blood: art.blood, and canvas.blood for the operations of a
// canvas. All of it is for the main thread, while something is drawn. It goes when looks, filter, effect and shader do.
#pragma once
#include "../blood.h"
#include <d2d1_3.h>
#include <algorithm>
#include <cmath>

namespace vein {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
// What comes back is the caller's to release, and null where it could not be made.
/// A context that keeps what is drawn with it, at `scale` pixels a point and with that transform; and the end of that, which takes
/// the context back and gives what was drawn.
ID2D1DeviceContext *VeinArtRecord(float scale, const D2D1_MATRIX_3X2_F *at);
ID2D1CommandList *VeinArtRecorded(ID2D1DeviceContext *with);
ID2D1Bitmap1 *VeinArtBelow(Draw *d, plain::Rect part, plain::Point *corner);
void VeinArtBlend(ID2D1DeviceContext *dc, ID2D1Image *image, uint32_t mode);
/// `stops` are five floats each: red, green, blue, alpha, and where it lies from 0 to 1.
ID2D1Brush *VeinArtLinear(ID2D1DeviceContext *dc, const float *stops, uint64_t count, plain::Point from, plain::Point to);
/// A gradient of vein/facet.blood, as `put_gradient` writes it: a brush that fills a box of that size from 0, 0, and whether nothing
/// shows through its colors.
ID2D1Brush *VeinArtRamp(ID2D1DeviceContext *dc, const char *bytes, uint64_t length, plain::Size box, float scale);
bool VeinArtRampCovers(const char *bytes, uint64_t length);
/// What a drawing on a node keeps from one time to the next, as long as it stays the same.
IUnknown *VeinArtKept(Node *n);
/// The operations of vein/canvas.blood, drawn from 0, 0 with the transform `d->dc` has. Its colors are those of the light (0), of the
/// dark (1), or as the app shows now (-1). `kept` may be null.
void VeinArtCanvas(Draw *d, const char *ops, uint64_t length, plain::Size size, int32_t dark, IUnknown *kept);
/// A picture by its name (a file's whole path, or one the app brings), or a symbol ("sf:gear"), stretched into `to`.
void VeinArtPictured(Draw *d, const char *name, uint64_t length, plain::Rect to, const D2D1_COLOR_F *label, IUnknown *kept);
}
#pragma clang diagnostic pop
}

namespace vein::art {

// ---- Numbers

const float PI_ = 3.14159265f;
inline Point put(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }
inline D2D1_POINT_2F at(Point p) { return {p.x, p.y}; }
/// First `a`, then `b`.
inline Matrix times(const Matrix &a, const Matrix &b) { return *D2D1::Matrix3x2F::ReinterpretBaseType(&a) * *D2D1::Matrix3x2F::ReinterpretBaseType(&b); }
/// Turns it around; false when it makes everything flat.
inline bool back(Matrix &m) { return D2D1::Matrix3x2F::ReinterpretBaseType(&m)->Invert(); }
/// What a rectangle covers after `m`.
inline Rect boxed(const Matrix &m, Rect r) {
    const Point a = put(m, {r.x, r.y}), b = put(m, {r.x + r.w, r.y}), c = put(m, {r.x, r.y + r.h}), e = put(m, {r.x + r.w, r.y + r.h});
    const float x = std::min({a.x, b.x, c.x, e.x}), y = std::min({a.y, b.y, c.y, e.y});
    return {x, y, std::max({a.x, b.x, c.x, e.x}) - x, std::max({a.y, b.y, c.y, e.y}) - y};
}
/// How much longer `m` makes things.
inline float stretch(const Matrix &m) { return std::sqrt(std::abs(m._11 * m._22 - m._12 * m._21)); }
const Matrix PLAIN = {{{1, 0, 0, 1, 0, 0}}};

// ---- Recordings

/// Has a context of its own draw what would be drawn with `d`, at the same place: an effect or a mask takes it from there.
/// It lies in the points of the window, and is drawn again with no transform.
class Recording {
public:
    /// `bare`: without the transform `d` has now.
    explicit Recording(const Draw &d, bool bare = false) {
        Matrix m = PLAIN;
        if (!bare) d.dc->GetTransform(&m);
        with.Attach(VeinArtRecord(d.scale, &m));
    }
    ~Recording() { end(); }
    Recording(const Recording &) = delete;
    ID2D1DeviceContext *dc() const { return with.Get(); }
    explicit operator bool() const { return bool(with); }
    /// What was drawn; null when that failed. `dc` is none after it.
    Com<ID2D1CommandList> end() {
        Com<ID2D1CommandList> list;
        if (with) list.Attach(VeinArtRecorded(with.Detach()));
        return list;
    }
private:
    Com<ID2D1DeviceContext> with;
};
/// Takes what a node draws from here on, for a Decor: `begin` in its `push`, `end` in its `pop`. In between `d.dc` is another.
class Taking {
public:
    bool begin(Draw &d) {
        with = std::make_unique<Recording>(d);
        if (!*with) { with.reset(); return false; }
        before = std::exchange(d.dc, with->dc());
        picture = std::exchange(d.picture, true);
        return true;
    }
    /// What was drawn, and `d` as it was; null when nothing was taken.
    Com<ID2D1Image> end(Draw &d) {
        if (!with) return nullptr;
        auto list = with->end();
        with.reset();
        d.dc = before;
        d.picture = picture;
        return list;
    }
    explicit operator bool() const { return bool(with); }
private:
    std::unique_ptr<Recording> with;
    ID2D1DeviceContext *before = nullptr;
    bool picture = false;
};
/// An effect of the shared device with its first input, or null.
inline Com<ID2D1Effect> effect(ID2D1DeviceContext *dc, REFCLSID id, ID2D1Image *input = nullptr) {
    Com<ID2D1Effect> e;
    if (FAILED(dc->CreateEffect(id, &e))) return nullptr;
    if (input) e->SetInput(0, input);
    return e;
}
/// `effect` with the output of another.
inline Com<ID2D1Effect> effect(ID2D1DeviceContext *dc, REFCLSID id, ID2D1Effect *input) {
    auto e = effect(dc, id);
    if (e && input) e->SetInputEffect(0, input);
    return e;
}
inline Com<ID2D1Image> outputOf(ID2D1Effect *e) { Com<ID2D1Image> o; if (e) e->GetOutput(&o); return o; }
/// The bits of what lies below, where `part` of the window is (points), grown to whole pixels; and where its corner is. Null
/// where nothing can be read: in a picture, on a sheet above a video. What the layers of nodes around hold is not in it.
inline Com<ID2D1Bitmap1> below(Draw &d, Rect part, Point &corner) {
    plain::Point at{};
    Com<ID2D1Bitmap1> found;
    found.Attach(VeinArtBelow(&d, plain::of(part), &at));
    if (found) corner = at;
    return found;
}
/// Draws an image that lies in the window's points with one of `Blend` in vein/canvas.blood, 0 for normal: over what the
/// target or the innermost layer has.
inline void blendIn(ID2D1DeviceContext *dc, ID2D1Image *image, uint32_t mode) { VeinArtBlend(dc, image, mode); }

// ---- Gradients

struct Stop { D2D1_COLOR_F color; float at; };
static_assert(sizeof(Stop) == 5 * sizeof(float));
inline Com<ID2D1Brush> linear(ID2D1DeviceContext *dc, const std::vector<Stop> &stops, Point from, Point to) {
    Com<ID2D1Brush> b;
    b.Attach(VeinArtLinear(dc, reinterpret_cast<const float *>(stops.data()), stops.size(), plain::of(from), plain::of(to)));
    return b;
}
/// A gradient of vein/facet.blood, as `put_gradient` writes it.
struct Ramp {
    std::string bytes;
    void read(Reader r) { bytes.clear(); if (r.at < r.end) bytes.assign(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at)); }
    /// A brush that fills a box of that size from 0, 0; null without stops.
    Com<ID2D1Brush> brush(ID2D1DeviceContext *dc, Size box, float scale) const {
        Com<ID2D1Brush> b;
        b.Attach(VeinArtRamp(dc, bytes.data(), bytes.size(), plain::of(box), scale));
        return b;
    }
    /// Whether nothing shows through its colors, as they are now.
    bool covers() const { return VeinArtRampCovers(bytes.data(), bytes.size()); }
};

// ---- Canvases

/// What a drawing on a node keeps, as long as it stays the same.
class Kept {
public:
    IUnknown *of(Node &n) { if (!it) it.Attach(VeinArtKept(&n)); return it.Get(); }
private:
    Com<IUnknown> it;
};
inline void picture(Draw &d, std::string_view name, Rect to, D2D1_COLOR_F label, IUnknown *kept) { VeinArtPictured(&d, name.data(), name.size(), plain::of(to), &label, kept); }
inline void canvas(Draw &d, std::string_view ops, Size size, IUnknown *kept) { VeinArtCanvas(&d, ops.data(), ops.size(), plain::of(size), -1, kept); }

}
