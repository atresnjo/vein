// The C++ side of blood.h.
#include "blood.h"
#include "draw.h"
#include "../text/layout.h"
#include <cstring>

namespace vein {
static std::vector<art::Stop> stopsOf(const char *s, uint64_t n) {
    std::vector<art::Stop> stops;
    for (uint64_t i = 0; i + 20 <= n; i += 20) {
        float f[5];
        std::memcpy(f, s + i, sizeof f);
        stops.push_back({{f[0], f[1], f[2], f[3]}, f[4]});
    }
    return stops;
}
extern "C" ID2D1Brush *VeinArtLinear(ID2D1DeviceContext *dc, const char *s, uint64_t n, plain::Point from, plain::Point to) {
    return art::linear(dc, stopsOf(s, n), from, to).Detach();
}
extern "C" ID2D1Brush *VeinArtRadial(ID2D1DeviceContext *dc, const char *s, uint64_t n, plain::Point middle, float radius) {
    return art::radial(dc, stopsOf(s, n), middle, radius).Detach();
}
extern "C" IDWriteTextLayout *VeinArtSay(const char *words, uint64_t n, float size, uint32_t weight, bool mono, float most, ArtSaid *out) {
    *out = {};
    try {
        const art::Said &s = art::say({words, n}, size, weight, mono, most);
        if (!s.layout) return nullptr;
        *out = {s.width, s.height, s.base, s.lead};
        return Com<IDWriteTextLayout>(s.layout).Detach();
    } catch (...) { return nullptr; }
}
extern "C" IDWriteTextLayout *VeinArtSayIn(const char *family, uint64_t familyLength, const char *words, uint64_t n, float size, float *baseline) {
    *baseline = 0;
    try {
        text::Words w;
        w.text = wide({words, n});
        w.size = size;
        w.lines = 1;
        w.style.family = std::string(family, familyLength);
        text::Page page = text::set(w, 1e4f, -1);
        if (!page.layout) return nullptr;
        *baseline = page.baseline();
        return page.layout.Detach();
    } catch (...) { return nullptr; }
}
}
