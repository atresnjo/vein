// Pictures on the clipboard and in a drag.
#include "clipboard.h"
#include "../picture/picture.h"

namespace vein::board {

std::string bmpOf(std::string_view dib) {
    // Only what comes before the file's own: how far its pixels are from the start.
    BITMAPINFOHEADER h;
    if (dib.size() < sizeof h) return {};
    memcpy(&h, dib.data(), sizeof h);
    if (h.biSize < sizeof h || h.biSize > dib.size()) return {};
    const uint64_t masks = h.biSize > sizeof h ? 0 : h.biCompression == BI_BITFIELDS ? 12 : h.biCompression == 6 /* BI_ALPHABITFIELDS */ ? 16 : 0;
    const uint64_t colors = h.biClrUsed ? h.biClrUsed : h.biBitCount && h.biBitCount <= 8 ? uint64_t(1) << h.biBitCount : 0;
    const uint64_t pixels = h.biSize + masks + colors * 4;
    if (pixels > dib.size() || dib.size() > UINT32_MAX - sizeof(BITMAPFILEHEADER)) return {};
    BITMAPFILEHEADER f{};
    f.bfType = 0x4D42; // BM
    f.bfSize = DWORD(sizeof f + dib.size());
    f.bfOffBits = DWORD(sizeof f + pixels);
    return std::string(reinterpret_cast<const char *>(&f), sizeof f).append(dib);
}
/// For apps that know no other: what is clear in it becomes white.
static std::string dibOf(const pics::Pixels &p) {
    BITMAPINFOHEADER h{};
    h.biSize = sizeof h;
    h.biWidth = LONG(p.w);
    h.biHeight = LONG(p.h); // the lowest row first
    h.biPlanes = 1;
    h.biBitCount = 24;
    const size_t row = (size_t(p.w) * 3 + 3) & ~size_t(3);
    if (row * p.h > UINT32_MAX) return {};
    h.biSizeImage = DWORD(row * p.h);
    std::string all(sizeof h + row * p.h, 0);
    memcpy(all.data(), &h, sizeof h);
    for (uint32_t y = 0; y < p.h; y++) {
        const uint8_t *from = p.bits.get() + size_t(p.h - 1 - y) * p.row();
        auto *to = reinterpret_cast<uint8_t *>(all.data()) + sizeof h + y * row;
        for (uint32_t x = 0; x < p.w; x++, from += 4, to += 3) for (int i = 0; i < 3; i++) to[i] = uint8_t(std::min(255, from[i] + 255 - from[3]));
    }
    return all;
}

/// The type of a picture's file, by how it begins; empty for one of another kind.
static std::string_view kindOf(std::string_view file) {
    auto at = [&](size_t i, std::string_view s) { return file.size() >= i + s.size() && file.substr(i, s.size()) == s; };
    if (at(0, "\x89PNG")) return "public.png";
    if (at(0, "\xFF\xD8\xFF")) return "public.jpeg";
    if (at(0, "GIF8")) return "com.compuserve.gif";
    if (at(0, "RIFF") && at(8, "WEBP")) return "org.webmproject.webp";
    if (at(4, "ftyphei") || at(4, "ftyphev") || at(4, "ftypmif1")) return "public.heic";
    if (at(0, std::string_view("II*\0", 4)) || at(0, std::string_view("MM\0*", 4))) return "public.tiff";
    return {};
}
std::vector<std::pair<UINT, std::string>> pictured(const std::string &file) {
    std::vector<std::pair<UINT, std::string>> all;
    const auto kind = kindOf(file);
    std::string why;
    auto pixels = pics::decoded(file, 0, &why);
    if (!kind.empty()) all.emplace_back(formatOf(kind), file);
    if (!pixels) { log("a picture to copy cannot be read: %s", why.c_str()); return all; }
    if (kind != "public.png") if (auto png = pics::png(*pixels); !png.empty()) all.emplace_back(formatOf("public.png"), std::move(png));
    if (auto dib = dibOf(*pixels); !dib.empty()) all.emplace_back(CF_DIB, std::move(dib));
    return all;
}

/// The best first. The last ones are given on as PNG.
static const std::string_view KINDS[] = {"public.png", "public.jpeg", "com.compuserve.gif", "org.webmproject.webp", "public.heic", "public.tiff", "com.microsoft.bmp"};
bool Held::hasPicture() {
    if (has(UINT(CF_HDROP))) return false;
    for (auto kind : KINDS) if (has(kind)) return true;
    return false;
}
std::function<std::optional<Picture>()> Held::picture() {
    for (auto kind : KINDS) {
        auto file = has(kind) ? data(kind) : std::nullopt;
        if (!file || file->empty()) continue;
        return [kind, file = std::move(*file)]() -> std::optional<Picture> {
            auto pixels = pics::decoded(file);
            if (!pixels) return std::nullopt;
            Picture p{pixels->w, pixels->h, std::string(kind), file};
            if (kind == "public.tiff" || kind == "com.microsoft.bmp") { p.kind = "public.png"; p.bytes = pics::png(*pixels); }
            return p.bytes.empty() ? std::nullopt : std::optional(std::move(p));
        };
    }
    return nullptr;
}
}
