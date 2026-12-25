// Acrylic within a window: what is drawn behind a node, blurred and tinted. Behind a panel Windows draws it itself.
#include "overlay.h"
#include <algorithm>
#include <d2d1effects.h>
#pragma comment(lib, "dxguid.lib")

namespace vein::over {

struct Frost : Decor {
    static constexpr float SOFT = 30; // points
    Com<ID2D1Bitmap1> behind;
    Com<ID2D1Effect> blur;
    uint32_t generation = 0;
    D2D1_POINT_2F corner{};           // of `behind` in the window, in points

    float reads(Node &) override { return 2 * SOFT; }
    void push(Draw &d, Node &n) override {
        behind.Reset();
        // In a panel nothing is behind it, and neither is on a sheet above a video.
        if (d.picture || !d.window || d.window->panel() || d.sheet > 0 || !translucent()) return;
        // Here nothing of the node itself is drawn yet, its shadow neither.
        Com<ID2D1Image> target;
        Com<ID2D1Bitmap1> from;
        d.dc->GetTarget(&target);
        if (!target || FAILED(target.As(&from))) return;
        const D2D1_SIZE_U all = from->GetPixelSize();
        const Point c[4] = {{0, 0}, {n.drawn.w, 0}, {0, n.drawn.h}, {n.drawn.w, n.drawn.h}};
        float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
        for (Point p : c) {
            const float x = p.x * d.at._11 + p.y * d.at._21 + d.at._31, y = p.x * d.at._12 + p.y * d.at._22 + d.at._32;
            l = std::min(l, x); t = std::min(t, y); r = std::max(r, x); b = std::max(b, y);
        }
        const float more = 2 * SOFT;
        auto pixel = [&](float v, uint32_t top) { return uint32_t(std::clamp(std::floor(v * d.scale), 0.f, float(top))); };
        const D2D1_RECT_U part{pixel(l - more, all.width), pixel(t - more, all.height), pixel(r + more + 1, all.width), pixel(b + more + 1, all.height)};
        if (part.right <= part.left || part.bottom <= part.top) return;
        const auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, from->GetPixelFormat(), 96 * d.scale, 96 * d.scale);
        // A copy of the bitmap that is drawn into: what was drawn so far has to be in it.
        if (FAILED(d.dc->Flush()) || FAILED(d.dc->CreateBitmap({part.right - part.left, part.bottom - part.top}, nullptr, 0, p, &behind))) { behind.Reset(); return; }
        if (FAILED(behind->CopyFromBitmap(nullptr, from.Get(), &part))) { behind.Reset(); return; }
        corner = {part.left / d.scale, part.top / d.scale};
        if (!blur || generation != gfx().generation) {
            blur.Reset();
            generation = gfx().generation;
            if (FAILED(d.dc->CreateEffect(CLSID_D2D1GaussianBlur, &blur))) { behind.Reset(); return; }
            blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, SOFT);
            blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
            blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED);
        }
        blur->SetInput(0, behind.Get());
    }
    bool fill(Draw &d, Node &n) override {
        if (d.window && d.window->frosted() && !d.picture) return false;
        auto shape = n.outline();
        if (!shape) return false;
        if (behind) {
            // The blur lies in the window's own points; the shape cuts it where the node is.
            Com<ID2D1TransformedGeometry> there;
            if (SUCCEEDED(gfx().d2dFactory->CreateTransformedGeometry(shape.Get(), d.at, &there))) {
                d.dc->SetTransform(D2D1::IdentityMatrix());
                d.dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), there.Get()), nullptr);
                d.dc->DrawImage(blur.Get(), corner);
                d.dc->PopLayer();
                d.dc->SetTransform(d.at);
                d.dc->FillGeometry(shape.Get(), brush(color({0xD9FCFCFC, 0xF52C2C2C})));
            }
            // Recorded for a filter, it is drawn after this, with the effect as it is then.
            if (!d.picture) blur->SetInput(0, nullptr);
            behind.Reset();
        } else d.dc->FillGeometry(shape.Get(), brush(color({0xFFF9F9F9, 0xFF2C2C2C})));
        return false; // its own background tints it
    }
};
void frost(Node &n, bool on) {
    if (on == (n.get<Frost>() != nullptr)) return;
    if (on) n.decorate(&n.ensure<Frost>()); else n.drop<Frost>();
    n.redraw();
}
}
