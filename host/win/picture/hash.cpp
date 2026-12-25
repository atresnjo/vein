// Placeholders drawn from a few bytes: ThumbHash (evanw.github.io/thumbhash, by Evan Wallace, MIT) and BlurHash
// (blurha.sh, by Wolt, MIT), as host/shared/image_hash.blood has them. Any thread.
#include "inside.h"
#include <cmath>

namespace vein::pics {

const double PI = 3.14159265358979323846;

std::string unbase64(std::string_view text) {
    std::string out;
    uint32_t held = 0, bits = 0;
    for (char c : text) {
        // What belongs to neither alphabet is passed over.
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (c == '=') break;
        if (v < 0) continue;
        held = held << 6 | uint32_t(v);
        if ((bits += 6) >= 8) { bits -= 8; out += char(held >> bits); }
    }
    return out;
}

/// Straight colors into a pixel.
static void put(uint8_t *to, double r, double g, double b, double a) {
    auto unit = [](double v) { return !(v > 0) ? 0u : v >= 1 ? 255u : uint32_t(255 * v); };
    const uint32_t all = unit(a);
    to[0] = uint8_t(unit(b) * all / 255); to[1] = uint8_t(unit(g) * all / 255); to[2] = uint8_t(unit(r) * all / 255); to[3] = uint8_t(all);
}

PixelsRef thumbHash(std::string_view text) {
    const std::string h = unbase64(text);
    auto at = [&](size_t i) { return i < h.size() ? uint32_t(uint8_t(h[i])) : 0u; };
    if (h.size() < 5) return nullptr;
    const uint32_t h24 = at(0) | at(1) << 8 | at(2) << 16, h16 = at(3) | at(4) << 8;
    const double ldc = (h24 & 63) / 63.0, pdc = (h24 >> 6 & 63) / 31.5 - 1, qdc = (h24 >> 12 & 63) / 31.5 - 1;
    const double lscale = (h24 >> 18 & 31) / 31.0, pscale = (h16 >> 3 & 63) / 63.0, qscale = (h16 >> 9 & 63) / 63.0;
    const bool clear = h24 >> 23, landscape = h16 >> 15;
    const int lx = std::max(3, landscape ? clear ? 5 : 7 : int(h16 & 7)), ly = std::max(3, landscape ? int(h16 & 7) : clear ? 5 : 7);
    if (clear && h.size() < 6) return nullptr;
    const double adc = clear ? (at(5) & 15) / 15.0 : 1, ascale = clear ? (at(5) >> 4) / 15.0 : 0;
    const size_t start = clear ? 6 : 5;
    size_t index = 0;
    // A channel's factors, four bits each, a little stronger against their coarseness.
    auto channel = [&](int nx, int ny, double scale) {
        std::vector<double> all;
        for (int cy = 0; cy < ny; cy++) for (int cx = cy ? 0 : 1; cx * ny < nx * (ny - cy); cx++, index++) all.push_back(((at(start + (index >> 1)) >> ((index & 1) << 2) & 15) / 7.5 - 1) * scale);
        return all;
    };
    const auto lac = channel(lx, ly, lscale), pac = channel(3, 3, pscale * 1.25), qac = channel(3, 3, qscale * 1.25), aac = clear ? channel(5, 5, ascale) : std::vector<double>();
    const double ratio = double(lx) / ly;
    auto p = std::make_shared<Pixels>(uint32_t(std::lround(ratio > 1 ? 32 : 32 * ratio)), uint32_t(std::lround(ratio > 1 ? 32 / ratio : 32)));
    if (!p->bits) return nullptr;
    double fx[8], fy[8];
    for (uint32_t y = 0; y < p->h; y++) for (uint32_t x = 0; x < p->w; x++) {
        double l = ldc, u = pdc, v = qdc, a = adc;
        for (int c = 0; c < 8; c++) { fx[c] = std::cos(PI / p->w * (x + 0.5) * c); fy[c] = std::cos(PI / p->h * (y + 0.5) * c); }
        size_t j = 0;
        for (int cy = 0; cy < ly; cy++) for (int cx = cy ? 0 : 1; cx * ly < lx * (ly - cy); cx++) l += lac[j++] * fx[cx] * fy[cy] * 2;
        j = 0;
        for (int cy = 0; cy < 3; cy++) for (int cx = cy ? 0 : 1; cx < 3 - cy; cx++, j++) { const double f = fx[cx] * fy[cy] * 2; u += pac[j] * f; v += qac[j] * f; }
        j = 0;
        if (clear) for (int cy = 0; cy < 5; cy++) for (int cx = cy ? 0 : 1; cx < 5 - cy; cx++) a += aac[j++] * fx[cx] * fy[cy] * 2;
        const double b = l - 2.0 / 3 * u, r = (3 * l - b + v) / 2;
        put(p->bits.get() + p->row() * y + size_t(x) * 4, r, r - v, b, a);
    }
    return p;
}

static int digits(std::string_view s, size_t from, size_t to) {
    static const std::string_view CHARS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz#$%*+,-.:;=?@[]^_{|}~";
    int v = 0;
    for (size_t i = from; i < to; i++) {
        const size_t d = CHARS.find(s[i]);
        if (d == CHARS.npos) return -1;
        v = v * 83 + int(d);
    }
    return v;
}
PixelsRef blurHash(std::string_view s) {
    if (s.size() < 6) return nullptr;
    const int size = digits(s, 0, 1), quant = digits(s, 1, 2);
    if (size < 0 || quant < 0) return nullptr;
    const int nx = size % 9 + 1, ny = size / 9 + 1;
    if (s.size() != size_t(4 + 2 * nx * ny)) return nullptr;
    auto linear = [](int c) { const double v = c / 255.0; return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    auto gamma = [](double v) { v = std::clamp(v, 0.0, 1.0); return uint8_t(std::lround((v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055) * 255)); };
    auto part = [&](int n) { const double v = (n - 9) / 9.0; return std::copysign(v * v, v) * (quant + 1) / 166; };
    double colors[81][3] = {};
    const int dc = digits(s, 2, 6);
    if (dc < 0) return nullptr;
    colors[0][0] = linear(dc >> 16 & 255); colors[0][1] = linear(dc >> 8 & 255); colors[0][2] = linear(dc & 255);
    for (int i = 1; i < nx * ny; i++) {
        const int v = digits(s, size_t(4 + i * 2), size_t(6 + i * 2));
        if (v < 0) return nullptr;
        colors[i][0] = part(v / 361); colors[i][1] = part(v / 19 % 19); colors[i][2] = part(v % 19);
    }
    const uint32_t side = 32;
    auto p = std::make_shared<Pixels>(side, side);
    if (!p->bits) return nullptr;
    double wave[9][side];
    for (int i = 0; i < 9; i++) for (uint32_t x = 0; x < side; x++) wave[i][x] = std::cos(PI * x * i / side);
    for (uint32_t y = 0; y < side; y++) for (uint32_t x = 0; x < side; x++) {
        double c[3] = {};
        for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) for (int k = 0; k < 3; k++) c[k] += colors[i + j * nx][k] * wave[i][x] * wave[j][y];
        uint8_t *to = p->bits.get() + p->row() * y + x * 4;
        to[0] = gamma(c[2]); to[1] = gamma(c[1]); to[2] = gamma(c[0]); to[3] = 255;
    }
    return p;
}
}
