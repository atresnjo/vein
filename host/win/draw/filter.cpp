// What nodes are seen through: filters and blends, and the materials behind them.
#include "looks.h"
#include <d2d1effects.h>
#pragma comment(lib, "advapi32.lib")

namespace vein::art {

// ---- Filters

/// Four numbers for each of what goes in (red, green, blue, alpha, one), as Direct2D has them.
using Mix = D2D1_MATRIX_5X4_F;
static Mix then(const Mix &a, const Mix &b) {
    Mix out;
    for (int i = 0; i < 5; i++) for (int k = 0; k < 4; k++) {
        float n = i == 4 ? b.m[4][k] : 0;
        for (int j = 0; j < 4; j++) n += a.m[i][j] * b.m[j][k];
        out.m[i][k] = n;
    }
    return out;
}
/// `rows` say what red, green and blue become, each from the three; `more` is added to all.
static Mix mixing(const float rows[3][3], float more = 0) {
    Mix m{};
    for (int to = 0; to < 3; to++) { for (int from = 0; from < 3; from++) m.m[from][to] = rows[to][from]; m.m[4][to] = more; }
    m.m[3][3] = 1;
    return m;
}
static Mix evenly(float k, float more) {
    const float rows[3][3] = {{k, 0, 0}, {0, k, 0}, {0, 0, k}};
    return mixing(rows, more);
}
/// Between a color and the gray as bright as it is.
static Mix saturated(float s) {
    const float r = 0.2126f * (1 - s), g = 0.7152f * (1 - s), b = 0.0722f * (1 - s);
    const float rows[3][3] = {{r + s, g, b}, {r, g + s, b}, {r, g, b + s}};
    return mixing(rows);
}
static Mix browned(float k) {
    static const float ALL[3][3] = {{0.393f, 0.769f, 0.189f}, {0.349f, 0.686f, 0.168f}, {0.272f, 0.534f, 0.131f}};
    float rows[3][3];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) rows[i][j] = (i == j ? 1 - k : 0) + ALL[i][j] * k;
    return mixing(rows);
}
static Mix turned(float degrees) {
    const float c = std::cos(degrees * PI_ / 180), s = std::sin(degrees * PI_ / 180);
    const float rows[3][3] = {
        {0.213f + c * 0.787f - s * 0.213f, 0.715f - c * 0.715f - s * 0.715f, 0.072f - c * 0.072f + s * 0.928f},
        {0.213f - c * 0.213f + s * 0.143f, 0.715f + c * 0.285f + s * 0.140f, 0.072f - c * 0.072f - s * 0.283f},
        {0.213f - c * 0.213f - s * 0.787f, 0.715f - c * 0.715f + s * 0.715f, 0.072f + c * 0.928f + s * 0.072f}};
    return mixing(rows);
}

Com<ID2D1Image> Looks::Filter::through(ID2D1DeviceContext *dc, ID2D1Image *image, const Matrix &at) const {
    const float larger = stretch(at);
    Com<ID2D1Image> now = image;
    if (blur > 0) if (auto e = effect(dc, CLSID_D2D1GaussianBlur, now.Get())) {
        e->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, std::min(blur * larger, 250.f));
        now = outputOf(e.Get());
    }
    if (colors()) {
        // One after the other, and nothing is cut off before the last.
        Mix all = evenly(1, 0);
        if (brightness != 1) all = then(all, evenly(brightness, 0));
        if (saturate != 1 || gray > 0) all = then(all, saturated(saturate * (1 - std::min(gray, 1.f))));
        if (contrast != 1) all = then(all, evenly(contrast, 0.5f - 0.5f * contrast));
        if (sepia > 0) all = then(all, browned(std::min(sepia, 1.f)));
        if (invert > 0) all = then(all, evenly(1 - 2 * std::min(invert, 1.f), std::min(invert, 1.f)));
        if (hue != 0) all = then(all, turned(hue));
        if (auto e = effect(dc, CLSID_D2D1ColorMatrix, now.Get())) {
            e->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, all);
            e->SetValue(D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, TRUE);
            now = outputOf(e.Get());
        }
    }
    if (const D2D1_COLOR_F ink = color(drop); drops() && ink.a > 0) {
        auto shadow = effect(dc, CLSID_D2D1Shadow, now.Get()), moved = effect(dc, CLSID_D2D12DAffineTransform, shadow.Get()), both = effect(dc, CLSID_D2D1Composite, moved.Get());
        if (shadow && moved && both) {
            shadow->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, std::clamp(soft / 2 * larger, 0.f, 250.f));
            shadow->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(ink.r, ink.g, ink.b, ink.a));
            const D2D1_MATRIX_3X2_F by = D2D1::Matrix3x2F::Translation(x * at._11 + y * at._21, x * at._12 + y * at._22);
            moved->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, by);
            both->SetInput(1, now.Get());
            now = outputOf(both.Get());
        }
    }
    return now;
}
float Looks::Filter::reach() const {
    float most = blur > 0 ? 3 * blur + 1 : 0;
    if (drops()) most += std::max(std::abs(x), std::abs(y)) + soft * 1.5f + 1;
    return most;
}

// ---- Materials

bool seesThrough() {
    static double asked = -1e9;
    static bool on = true;
    if (now() - asked > 2000) {
        asked = now();
        DWORD set = 1, size = sizeof set;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &set, &size);
        on = set != 0;
    }
    return on && !contrast();
}

/// How much of its own color a material has over what is behind it.
static float bodyOf(uint32_t material) {
    switch (material) {
        case 0: case 14: return 0.45f;                    // ultra thin, full screen
        case 1: return 0.58f;
        case 2: case 7: case 8: case 13: return 0.72f;    // regular, menus, popovers, a panel over all
        case 3: case 11: case 15: return 0.86f;           // thick, sheets, tooltips
        case 4: case 5: case 6: case 9: case 10: return 0.8f;
        default: return 0.94f;                            // the backgrounds of windows
    }
}
void drawBehind(Draw &d, Node &n, Looks::Backdrop &b) {
    auto own = n.outline();
    if (!own || n.drawn.w <= 0 || n.drawn.h <= 0) return;
    const bool night = b.tone == 0 ? dark() : b.tone == 2, hud = b.material == 13;
    D2D1_COLOR_F body = night || hud ? D2D1_COLOR_F{0.173f, 0.173f, 0.173f, 1} : D2D1_COLOR_F{0.988f, 0.988f, 0.988f, 1};
    if (contrast()) body = color({5, 5});
    const float strength = std::clamp(b.blur / 30, 0.f, 1.f);
    if (strength <= 0 && b.glass == 0) return;
    const bool glass = b.glass != 0;
    // What the system has behind the window is a material already.
    if (b.flags & 1 && !d.paper && seesThrough() && punch(d, n)) return;
    if (b.behind) {
        const float soft = b.softness() * std::max(stretch(d.at), 0.01f);
        if (!b.soft || b.generation != gfx().generation) {
            b.generation = gfx().generation;
            if ((b.soft = effect(d.dc, CLSID_D2D1GaussianBlur))) {
                b.soft->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
                b.soft->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED);
            }
        }
        Com<ID2D1TransformedGeometry> there;
        if (b.soft && SUCCEEDED(gfx().d2dFactory->CreateTransformedGeometry(own.Get(), d.at, &there))) {
            b.soft->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, glass && b.glass == 2 ? soft / 4 : soft);
            b.soft->SetInput(0, b.behind.Get());
            // Colors come through a material stronger than they are.
            auto lively = effect(d.dc, CLSID_D2D1Saturation, b.soft.Get());
            if (lively) lively->SetValue(D2D1_SATURATION_PROP_SATURATION, 1 + 0.4f * strength);
            d.dc->SetTransform(PLAIN);
            d.dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), there.Get()), nullptr);
            d.dc->DrawImage(lively ? lively.Get() : b.soft.Get(), at(b.corner));
            d.dc->PopLayer();
            d.dc->SetTransform(d.at);
            // What is recorded for a filter or a mask is drawn after this, with the effect as it is then.
            if (!d.picture) b.soft->SetInput(0, nullptr);
        }
        body.a = b.glass == 2 ? 0.08f : b.glass == 1 ? 0.4f : bodyOf(b.material) * strength;
    } else if (!glass && strength < 1 && seesThrough()) body.a = bodyOf(b.material) * strength; // nothing to read: its color alone
    d.dc->FillGeometry(own.Get(), brush(body));
    if (!glass) return;
    if (D2D1_COLOR_F tint = color(b.tint); tint.a > 0) { tint.a *= 0.6f; d.dc->FillGeometry(own.Get(), brush(tint)); }
    // Glass has a bright edge, brightest where the light falls on it.
    if (contrast()) return;
    const float line = 1, light = night ? 0.35f : 0.8f;
    auto rim = linear(d.dc, {{{1, 1, 1, light}, 0}, {{1, 1, 1, light * 0.15f}, 0.5f}, {{1, 1, 1, light * 0.5f}, 1}}, {0, 0}, {0, n.drawn.h});
    auto in = n.outline(line / 2);
    if (rim && in) d.dc->DrawGeometry(in.Get(), rim.Get(), line);
}

// ---- Facets

VEIN_LOAD {
    onFacet(203, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        Looks &l = Looks::of(*n);
        l.filter.reset();
        if (r.has()) {
            Looks::Filter f;
            f.blur = r.f32(); f.brightness = r.f32(); f.contrast = r.f32(); f.saturate = r.f32();
            f.gray = r.f32(); f.sepia = r.f32(); f.invert = r.f32(); f.hue = r.f32();
            f.x = r.f32(); f.y = r.f32(); f.soft = std::max(r.f32(), 0.f);
            f.drop = r.color();
            f.blend = r.u32();
            if (f.blend > 27 || (f.blend > 15 && f.blend < 26)) f.blend = 0;
            if (f.any()) l.filter = f;
        }
        Looks::changed(*n);
    });
    onFacet(204, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        Looks &l = Looks::of(*n);
        if (!r.has()) l.backdrop.reset();
        else {
            if (!l.backdrop) l.backdrop = std::make_unique<Looks::Backdrop>();
            Looks::Backdrop &b = *l.backdrop;
            b.material = r.u32(); b.blur = r.f32(); b.tone = r.u32(); b.flags = r.u32(); b.glass = r.u32(); b.tint = r.color();
        }
        Looks::changed(*n);
    });
}
}
