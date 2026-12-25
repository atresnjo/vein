// What the files of this folder share. Others use picture.h.
#pragma once
#include "picture.h"
#include "../system/system.h"
#include "../blood.h"
#include "blood.h"
#include <cstring>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <atomic>

namespace vein::pics {

const uint32_t LONGEST = 4096; // no side of a decoded picture is longer
const uint32_t MOST_FRAMES = 400;

// ---- pixels.blood

extern "C" {
IWICImagingFactory *VeinCodecs();
IStream *VeinStreamOf(const char *bytes, uint64_t length); // the caller releases it
Pixels *VeinRead(IWICBitmapSource *from);
Pixels *VeinScaled(const uint8_t *bits, uint64_t size, uint32_t w, uint32_t h, uint32_t toW, uint32_t toH);
void VeinUpright(const uint8_t *bits, uint64_t size, uint32_t w, uint32_t h, uint32_t orientation, uint8_t *to, uint64_t toSize);
void VeinSoften(uint8_t *bits, uint64_t size, uint32_t w, uint32_t h, float sigma);
bool VeinOpaque(const uint8_t *bits, uint64_t size);
}
/// Windows' codecs, for any thread that has COM.
inline IWICImagingFactory *codecs() { return VeinCodecs(); }
/// The bytes of a file as a stream; they have to stay for as long as it is there.
inline Com<IStream> streamOf(std::string_view bytes) { Com<IStream> s; s.Attach(VeinStreamOf(bytes.data(), bytes.size())); return s; }
/// What a source has, as pixels; null when it is damaged or there is no memory.
inline std::shared_ptr<Pixels> read(IWICBitmapSource *from) { return std::shared_ptr<Pixels>(VeinRead(from)); }
inline std::shared_ptr<Pixels> scaled(const Pixels &p, uint32_t w, uint32_t h) { return std::shared_ptr<Pixels>(VeinScaled(p.bits.get(), bitsSize(p), p.w, p.h, w, h)); }
/// Turned as EXIF's orientation 1 to 8 says.
inline std::shared_ptr<Pixels> upright(std::shared_ptr<Pixels> p, uint32_t o) {
    if (!p || o < 2 || o > 8) return p;
    auto out = std::make_shared<Pixels>(o >= 5 ? p->h : p->w, o >= 5 ? p->w : p->h);
    if (!out->bits || !p->bits) return nullptr;
    VeinUpright(p->bits.get(), p->size(), p->w, p->h, o, out->bits.get(), out->size());
    return out;
}
/// Blurred in place; what lies past the edge is like the edge.
inline void soften(Pixels &p, float sigma) { if (p.bits) VeinSoften(p.bits.get(), p.size(), p.w, p.h, sigma); }
inline bool opaque(const Pixels &p) { return VeinOpaque(p.bits.get(), bitsSize(p)); }
/// A file of it. `hr` says why there is none.
enum Format : uint32_t { PNG, JPEG, HEIC, JPEG_OR_PNG };
inline std::string encoded(const Pixels &p, Format format, float quality, HRESULT *hr = nullptr) {
    std::string file;
    const HRESULT why = VeinEncoded(p.bits.get(), bitsSize(p), p.w, p.h, format, quality, out(file));
    if (FAILED(why) && hr) *hr = why;
    return file;
}

// ---- decode.blood

/// What the head of a file says of its picture.
struct Head {
    uint32_t w = 0, h = 0, frames = 1; // upright
    bool moves = false, lossy = false; // `lossy`: of a kind that is decoded at a part of its size
    std::string mime, extension;
};
extern "C" {
IUnknown *VeinDecode(const char *file, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen, float scale, OutText *why);
void VeinMeasure(const char *file, uint64_t length, plain::Size *size);
double VeinFactor(plain::Size own, float scale, plain::Size px, uint32_t fit, float screen);
bool VeinHeadOf(const char *file, uint64_t length, HeadSeen *head, OutText *mime, OutText *extension, OutText *why);
Pixels *VeinShrunk(const char *file, uint64_t length, double part, OutText *why);
bool VeinInflated(const char *deflated, uint64_t length, uint64_t most, OutText *out);
}
/// The picture an object of `VeinPicHeld` holds; it takes the object. flat.cpp.
PicRef unheld(IUnknown *pic);
/// The picture for `want`, from a file's bytes; null and `why`. On a worker.
inline PicRef decode(std::string_view file, const Want &want, float scale, std::string &why) {
    return unheld(VeinDecode(file.data(), file.size(), plain::of(want.px), want.fit, want.blur, want.page, want.frames, want.screen, scale, out(why)));
}
/// Its own size from its head; 0, 0 for what is no picture.
inline Size measure(std::string_view file) { plain::Size s{0, 0}; VeinMeasure(file.data(), file.size(), &s); return s; }
/// How much of its own size a picture is decoded at: `own` is pixels for bitmaps, points for drawings.
inline double factor(Size own, float scale, const Want &want) { return VeinFactor(plain::of(own), scale, plain::of(want.px), want.fit, want.screen); }
/// Bitmaps alone. Empty, and `why`, for anything else.
inline std::optional<Head> headOf(std::string_view file, std::string &why) {
    HeadSeen seen{};
    Head h;
    if (!VeinHeadOf(file.data(), file.size(), &seen, out(h.mime), out(h.extension), out(why))) return {};
    h.w = seen.w; h.h = seen.h; h.frames = seen.frames; h.moves = seen.moves; h.lossy = seen.lossy;
    return h;
}
/// The first picture made smaller, by `part` of its size at most 1, never rounded up.
inline std::shared_ptr<Pixels> shrunk(std::string_view file, double part, std::string &why) { return std::shared_ptr<Pixels>(VeinShrunk(file.data(), file.size(), part, out(why))); }
/// What DEFLATE packed. Nothing when it is damaged or longer than `most`.
inline std::optional<std::string> inflated(std::string_view deflated, size_t most) {
    std::string all;
    if (!VeinInflated(deflated.data(), deflated.size(), most, out(all))) return {};
    return all;
}

// ---- web_win.blood

/// A function of C++ held for Blood as an object, which ends with the last who holds it.
template <class F> struct Called final : IUnknown {
    explicit Called(F f) : f(std::move(f)) {}
    F f;
    std::atomic<ULONG> count{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        *out = id == __uuidof(IUnknown) ? this : nullptr;
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
};
template <class F> Com<IUnknown> called(F f) { Com<IUnknown> c; c.Attach(new Called<F>(std::move(f))); return c; }

/// Downloads, or takes what is kept on the disk, and answers once on the main thread: the bytes, or null and why.
using Fetched = std::function<void(std::shared_ptr<const std::string> bytes, const std::string &error)>;
extern "C" {
void VeinPicSiteOf(const char *url, uint64_t length, OutText *out);
uint32_t VeinPicHeadersOf(const char *url, uint64_t length);
/// `headers` as `takePairs` reads them.
bool VeinPicSetHeaders(const char *site, uint64_t length, const uint8_t *headers, uint64_t size);
/// `got` is a `Called<Fetched>`; Blood holds it until it is told, or the fetch is stopped and it is not.
uint64_t VeinPicFetch(const char *url, uint64_t length, bool urgent, IUnknown *got);
void VeinPicUrge(uint64_t fetch);
void VeinPicStop(uint64_t fetch);
/// `done` is a `Called<std::function<void()>>`.
void VeinPicClearDisk(IUnknown *done);
}
/// Scheme, host and port of a web address, empty for any other. Any thread.
inline std::string siteOf(const std::string &url) { std::string s; VeinPicSiteOf(url.data(), url.size(), out(s)); return s; }
/// The number of the headers its site is asked with now, 0 for none. Any thread.
inline uint32_t headersOf(const std::string &url) { return VeinPicHeadersOf(url.data(), url.size()); }
/// Sets a site's headers. True when they differ from before.
inline bool setHeaders(const std::string &site, sys::Pairs headers) {
    Bytes b;
    b.u32(uint32_t(headers.size()));
    for (const auto &[name, value] : headers) { b.str(name); b.str(value); }
    return VeinPicSetHeaders(site.data(), site.size(), reinterpret_cast<const uint8_t *>(b.b.data()), b.b.size());
}
/// The main thread's: what is on the screen, `urgent`, goes first.
inline uint64_t fetch(const std::string &url, bool urgent, Fetched got) { return VeinPicFetch(url.data(), url.size(), urgent, called(std::move(got)).Get()); }
inline void urge(uint64_t fetch) { VeinPicUrge(fetch); }
inline void stopFetch(uint64_t fetch) { VeinPicStop(fetch); }
/// Forgets every download on the disk, then runs `done`.
inline void clearDisk(std::function<void()> done) { VeinPicClearDisk(called(std::move(done)).Get()); }

// ---- hash.blood

// Its pixels into `out`, and its width and height, 0 for none.
extern "C" uint64_t VeinThumbHash(const char *text, uint64_t length, OutText *out);
extern "C" uint64_t VeinBlurHash(const char *text, uint64_t length, OutText *out);
extern "C" void VeinUnbase64(const char *text, uint64_t length, OutText *out);
inline PixelsRef fromHash(uint64_t size, const std::string &bits) {
    if (!size) return nullptr;
    auto p = std::make_shared<Pixels>(uint32_t(size >> 32), uint32_t(size));
    if (!p->bits || bits.size() != p->size()) return nullptr;
    std::memcpy(p->bits.get(), bits.data(), bits.size());
    return p;
}
/// The picture of a ThumbHash or BlurHash, null for what is none. Any thread.
inline PixelsRef thumbHash(std::string_view base64) { std::string b; const uint64_t n = VeinThumbHash(base64.data(), base64.size(), out(b)); return fromHash(n, b); }
inline PixelsRef blurHash(std::string_view hash) { std::string b; const uint64_t n = VeinBlurHash(hash.data(), hash.size(), out(b)); return fromHash(n, b); }
inline std::string unbase64(std::string_view text) { std::string b; VeinUnbase64(text.data(), text.size(), out(b)); return b; }

// ---- load.cpp

/// Runs `work` on a worker with COM, the urgent ones first.
void work(bool urgent, std::function<void()> work);
/// Images that show something of a site load it again: image_node.blood.
extern "C" void VeinImagesSiteChanged(const char *site, uint64_t length);
/// The placeholder for a hash, on the main thread, at once when it is kept.
void hashed(const std::string &thumb, const std::string &blur, std::function<void(PicRef)> got);

// ---- easel.blood

extern "C" {
void VeinEaselTake();
void VeinEaselGive();
/// Its parts, which it keeps; null when there are none.
ID2D1DeviceContext *VeinEaselParts(ID2D1Factory1 **factory, ID2D1Device **device);
Pixels *VeinEaselDraws(uint32_t w, uint32_t h, const void *draw);
}
/// A Direct2D device in software, with a factory of its own: drawing on it neither waits for the screen's nor holds it up.
/// One thread at a time has it.
class Easel {
public:
    Easel() { VeinEaselTake(); dc = VeinEaselParts(&factory, &device); }
    ~Easel() { VeinEaselGive(); }
    Easel(const Easel &) = delete;
    Easel &operator=(const Easel &) = delete;
    explicit operator bool() const { return dc != nullptr; }
    ID2D1Factory1 *factory = nullptr;
    ID2D1Device *device = nullptr;
    ID2D1DeviceContext *dc = nullptr;
    /// Draws into a picture of `w` by `h` pixels at 96 DPI.
    std::shared_ptr<Pixels> paint(uint32_t w, uint32_t h, const std::function<void()> &draw) {
        std::shared_ptr<Pixels> p(VeinEaselDraws(w, h, &draw));
        dc = VeinEaselParts(&factory, &device);
        return p;
    }
};

// ---- svg.blood

/// An SVG file read into memory. It stays on the thread that read it.
class Svg {
public:
    /// Null for what is no SVG, or has no size and draws nothing. Any thread.
    static std::unique_ptr<Svg> read(std::string_view xml);
    Size size; // in points
    /// Draws it into a bitmap; null when that fails.
    std::shared_ptr<Pixels> draw(uint32_t w, uint32_t h);
private:
    Com<IUnknown> code;
};
/// The `d` of a path as a geometry.
Com<ID2D1PathGeometry> svgPath(ID2D1Factory *factory, std::string_view d);

}
