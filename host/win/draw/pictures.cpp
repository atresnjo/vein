// Pictures and symbols in canvases, and canvases drawn into pictures for the service `picture`.
#include "draw.h"
#include "../picture/picture.h"
#include <map>

namespace vein::art {

/// The pictures of one canvas, by their names.
struct Loaded final : Pictures { std::map<std::string, pics::Held, std::less<>> all; };

static pics::Source sourceOf(std::string_view name) {
    // As `put_src` of vein/image.blood: a file by its path, or what came with the app by its name.
    uint64_t key = 14695981039346656037ull;
    for (char c : name) key = (key ^ uint8_t(c)) * 1099511628211ull;
    Bytes b;
    b.u32(name[0] == '/' || (name.size() > 1 && name[1] == ':') ? 2 : 3);
    b.str(name);
    b.u32(uint32_t(key)); b.u32(uint32_t(key >> 32));
    auto *p = reinterpret_cast<const uint8_t *>(b.b.data());
    Reader r{p, p + b.b.size()};
    return pics::readSource(r);
}
void picture(Draw &d, std::string_view name, Rect to, D2D1_COLOR_F label, Kept *kept) {
    if (name.empty() || to.w <= 0 || to.h <= 0) return;
    if (name.substr(0, 3) == "sf:") {
        // Drawn as large as fits: a symbol keeps its shape.
        name.remove_prefix(3);
        const Size s = pics::symbolSize(name, 100);
        if (s.w > 0 && s.h > 0) pics::drawSymbol(d, name, to, 100 * std::min(to.w / s.w, to.h / s.h), 400, label);
        return;
    }
    const pics::Source src = sourceOf(name);
    if (!src) return;
    const float dots = d.scale * stretch(d.at);
    pics::PicRef pic;
    if (kept) {
        if (!kept->pictures) kept->pictures = std::make_unique<Loaded>();
        pic = static_cast<Loaded &>(*kept->pictures).all[std::string(name)].get(src, {to.w, to.h}, dots, pics::STRETCH, kept->again);
    } else pic = pics::atOnce(src, {pics::bucket({to.w, to.h}, dots), pics::STRETCH, 0, 0, false, dots});
    ID2D1Bitmap1 *bitmap = pic ? pic->bitmap() : nullptr;
    if (bitmap) d.dc->DrawBitmap(bitmap, to.d2d(), 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
}

VEIN_LOAD {
    pics::onPaint([](Draw &d, Reader ops, Size size, bool dark) { canvas(d, ops, size, {dark ? 1 : 0}); });
}
}
