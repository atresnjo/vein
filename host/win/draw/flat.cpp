// The C++ side of blood.h.
#include "blood.h"
#include "draw.h"
#include <cstring>

namespace vein {
extern "C" ID2D1Brush *VeinArtLinear(ID2D1DeviceContext *dc, const char *s, uint64_t n, plain::Point from, plain::Point to) {
    std::vector<art::Stop> stops;
    for (uint64_t i = 0; i + 20 <= n; i += 20) {
        float f[5];
        std::memcpy(f, s + i, sizeof f);
        stops.push_back({{f[0], f[1], f[2], f[3]}, f[4]});
    }
    return art::linear(dc, stops, from, to).Detach();
}
}
