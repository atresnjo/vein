// Gradients for base's color pickers: over a solid color, over a checkerboard, inside rounded corners. It takes no pointer.
// host/shared/color.blood does the same on Apple.
#include "draw.h"

namespace vein::art {
namespace {
D2D1_COLOR_F solid(uint32_t argb) { return D2D1::ColorF(argb & 0xFFFFFF, float(argb >> 24) / 255); }

class Shade final : public Node {
public:
    bool hits(Point) override { return false; }
    void args(Reader r) override {
        radius = r.f32();
        checker = r.u32();
        square = std::max(r.f32(), 1.f);
        base = r.u32();
        layers.clear();
        for (uint32_t n = std::min(r.u32(), 4u); n > 0 && r.at < r.end; n--) {
            Layer l;
            l.axis = std::min(r.u32(), 3u);
            const uint32_t count = std::min(r.u32(), 64u);
            for (uint32_t i = 0; i < count; i++) l.stops.push_back({solid(r.u32()), count > 1 ? float(i) / (count - 1) : 0});
            if (count > 1) layers.push_back(std::move(l)); // one color alone is no gradient
        }
        redraw();
    }
    void draw(Draw &d) override {
        const float w = drawn.w, h = drawn.h, round = std::clamp(radius, 0.f, std::max(std::min(w, h) / 2, 0.f));
        if (!(w > 0) || !(h > 0)) return;
        const D2D1_ROUNDED_RECT all{{0, 0, w, h}, round, round};
        auto fill = [&](ID2D1Brush *b) { if (b) { if (round > 0) d.dc->FillRoundedRectangle(all, b); else d.dc->FillRectangle(all.rect, b); } };
        if (checker) fill(squares(d).Get());
        if (base) fill(brush(solid(base)));
        for (const Layer &l : layers) {
            const Point ends[4][2] = {{{0, 0}, {w, 0}}, {{w, 0}, {0, 0}}, {{0, 0}, {0, h}}, {{0, h}, {0, 0}}};
            fill(linear(d.dc, l.stops, ends[l.axis][0], ends[l.axis][1]).Get());
        }
    }
private:
    struct Layer { uint32_t axis; std::vector<Stop> stops; };
    float radius = 0, square = 1;
    uint32_t checker = 0, base = 0;
    std::vector<Layer> layers;

    /// White and colored squares, two by two, over and over.
    Com<ID2D1Brush> squares(Draw &d) const {
        const uint32_t a = checker >> 24;
        // On white, premultiplied and without alpha.
        auto on = [&](int s) { return ((checker >> s & 255) * a + 255 * (255 - a) + 127) / 255 << s; };
        const uint32_t dark = 0xFF000000 | on(16) | on(8) | on(0), light = 0xFFFFFFFF, bits[] = {dark, light, light, dark};
        Com<ID2D1Bitmap> b;
        Com<ID2D1BitmapBrush1> out;
        if (FAILED(d.dc->CreateBitmap({2, 2}, bits, 8, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &b))) return nullptr;
        const auto how = D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        if (FAILED(d.dc->CreateBitmapBrush(b.Get(), how, D2D1::BrushProperties(1, D2D1::Matrix3x2F::Scale(square, square)), &out))) return nullptr;
        return out;
    }
};
}

VEIN_LOAD { onNative("color.shade", [] { return new Shade; }); }
}
