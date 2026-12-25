// Pictures by their source, loaded, decoded and kept once for all parts, and symbols by the Mac's names. All of it is for
// the main thread unless it says otherwise.
#pragma once
#include "../host.h"
#include "../blood.h"

namespace vein { struct OutText; }

namespace vein::pics {

// ---- Pixels

/// Blue, green, red and alpha, a byte each, premultiplied, sRGB; rows without gaps, the top one first.
struct Pixels {
    uint32_t w = 0, h = 0;
    std::unique_ptr<uint8_t[]> bits;
    Pixels() = default;
    /// Not cleared; `bits` is null when there is no memory for them.
    Pixels(uint32_t w, uint32_t h) : w(w), h(h), bits(new (std::nothrow) uint8_t[size_t(w) * h * 4]) {}
    size_t row() const { return size_t(w) * 4; }
    size_t size() const { return row() * h; }
};
using PixelsRef = std::shared_ptr<const Pixels>;
class Pic;

// pixels.blood. Pixels go in as their bytes, and come back as pixels for a `shared_ptr`, null for none.
extern "C" {
HRESULT VeinEncoded(const uint8_t *bits, uint64_t size, uint32_t w, uint32_t h, uint32_t format, float quality, OutText *out);
Pixels *VeinDrawn(float w, float h, float scale, const void *paint);
HBITMAP VeinBitmapOf(const uint8_t *bits, uint64_t size, uint32_t w, uint32_t h);
ID2D1Bitmap1 *VeinUpload(const uint8_t *bits, uint64_t size, uint32_t w, uint32_t h); // the caller releases it
ID2D1Bitmap1 *VeinPicBitmap(const Pic *p, uint64_t frame);
void VeinPicGone(const Pic *p);
uint64_t VeinFrameAt(const double *starts, uint64_t count, double duration, uint32_t loops, double seconds);
}
inline uint64_t bitsSize(const Pixels &p) { return p.bits ? p.size() : 0; }

/// Decodes the first picture of any file Windows can read, upright, no side longer than `longest` (0 for no limit). Null
/// when it cannot; `why` then says it. Any thread that has COM. decode.blood.
extern "C" Pixels *VeinDecoded(const char *file, uint64_t length, uint32_t longest, OutText *why);
inline PixelsRef decoded(std::string_view file, uint32_t longest = 0, std::string *why = nullptr) {
    std::string words;
    PixelsRef p(VeinDecoded(file.data(), file.size(), longest, reinterpret_cast<OutText *>(&words)));
    if (!p && why) *why = words;
    return p;
}
/// Files of them, empty when that fails. Any thread that has COM. What is clear becomes white in a JPEG.
inline std::string png(const Pixels &p) { std::string f; VeinEncoded(p.bits.get(), bitsSize(p), p.w, p.h, 0, 1, reinterpret_cast<OutText *>(&f)); return f; }
inline std::string jpeg(const Pixels &p, float quality) { std::string f; VeinEncoded(p.bits.get(), bitsSize(p), p.w, p.h, 1, quality, reinterpret_cast<OutText *>(&f)); return f; }
/// The same for whatever `draw` draws, on nothing: at `scale` pixels a point into `size` points. Waits for the device.
inline PixelsRef drawn(Size size, float scale, const std::function<void(Draw &)> &draw) { return PixelsRef(VeinDrawn(size.w, size.h, scale, &draw)); }
/// Draws `image` (as `vein::picture(node)` gives one).
inline PixelsRef drawn(ID2D1Image *image, Size size, float scale) { return image ? drawn(size, scale, [&](Draw &d) { d.dc->DrawImage(image); }) : nullptr; }
/// For the shell's drag image: 32 bits, top down, its colors not multiplied by the alpha, for `IDragSourceHelper` does that
/// itself. `AlphaBlend` and layered windows want them multiplied. The caller's to delete. Any thread.
inline HBITMAP bitmapOf(const Pixels &p) { return p.bits ? VeinBitmapOf(p.bits.get(), p.size(), p.w, p.h) : nullptr; }
/// A bitmap of today's device, for as long as `gfx().generation` stays the same.
inline Com<ID2D1Bitmap1> upload(const Pixels &p) { Com<ID2D1Bitmap1> b; if (p.bits) b.Attach(VeinUpload(p.bits.get(), p.size(), p.w, p.h)); return b; }

// ---- Where a picture comes from: loading.blood

struct Source {
    uint32_t kind = 0;  // 0 none, 1 the web, 2 a file, 3 what came with the app, 4 bytes
    uint64_t key = 0;   // tells it from others of its kind
    std::string record; // as `put_src` of vein/image.blood wrote it
    explicit operator bool() const { return kind != 0; }
    bool operator==(const Source &o) const { return kind == o.kind && key == o.key; }
};
extern "C" uint64_t VeinPicSource(const uint8_t *record, uint64_t length, uint32_t *kind, uint64_t *key);
/// What `put_src` of vein/image.blood wrote.
inline Source readSource(Reader &r) {
    Source s;
    const uint64_t n = VeinPicSource(r.at, uint64_t(r.end - r.at), &s.kind, &s.key);
    s.record.assign(reinterpret_cast<const char *>(r.at), size_t(n));
    r.at += n;
    return s;
}

enum Fit : uint32_t { FILL, FIT, STRETCH, CENTER, SHRINK };
struct Want {
    Size px;             // of the box it is for, in pixels, as `bucket` gives it; 0, 0 for the picture's own size
    uint32_t fit = FIT;
    float blur = 0;      // its radius in pixels
    uint32_t page = 0;   // of a PDF
    bool frames = false; // all of an animation, or the first one alone
    float screen = 1;    // pixels per point
};
extern "C" plain::Size VeinPicBucket(plain::Size points, float scale);
/// The pixels of a box of `points`, rounded up, so that a small change decodes nothing anew.
inline Size bucket(Size points, float scale) { return VeinPicBucket(plain::of(points), scale); }

// ---- Pictures

/// A decoded picture: one image, or the frames of an animation. It never changes.
class Pic {
public:
    std::vector<PixelsRef> frames; // at least one
    std::vector<double> starts;    // of each frame, in seconds
    double duration = 0;           // of one round, 0 for a still one
    uint32_t loops = 0;            // rounds, 0 for ever
    Size pixels;                   // the source's own size
    float scale = 1;               // its pixels a point
    bool whole = false;            // decoded at its own size: no larger one is to be had

    ~Pic() { VeinPicGone(this); }
    /// Its own size in points.
    Size points() const { return {pixels.w / scale, pixels.h / scale}; }
    /// The frame to show so many seconds after it began.
    size_t frameAt(double seconds) const { return frames.size() < 2 ? 0 : size_t(VeinFrameAt(starts.data(), starts.size(), duration, loops, seconds)); }
    /// A frame as a bitmap of today's device: made when it is first asked for, dropped when nothing asked for a while, so
    /// ask in each drawing and keep nothing. Its DPI is 96: draw it into the rectangle it is to fill. Null while there is none.
    /// For the main thread.
    ID2D1Bitmap1 *bitmap(size_t frame = 0) const { return VeinPicBitmap(this, frame); }
    /// Bytes of its frames.
    size_t cost() const { size_t n = 0; for (auto &f : frames) n += f->size(); return n; }
};
using PicRef = std::shared_ptr<const Pic>;
/// The picture an object of picture/blood.h holds; it takes the object. flat.cpp.
PicRef unheld(IUnknown *pic);

/// What who waits for a picture hears from loading.blood, for as long as the call: `data` is his, the picture is not held. When
/// `stopped`, nothing is to be done but to let go of `data`.
struct Told { void *data; IUnknown *pic; const char *why; uint64_t length; bool stopped; };
extern "C" {
IUnknown *VeinPicCachedOf(const uint8_t *record, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen);
IUnknown *VeinPicAtOnceOf(const uint8_t *record, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen);
IUnknown *VeinPicBegin(const uint8_t *record, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen, bool urgent, DWORD (WINAPI *hears)(void *told), void *data);
uint32_t VeinPicEditionNow();
void VeinPicFollow(DWORD (WINAPI *hears)(void *told), void *data);
void VeinPicTrim();
IUnknown *VeinPicHeldNew();
IUnknown *VeinPicHeldGet(IUnknown *held, const uint8_t *record, uint64_t length, plain::Size box, float scale, uint32_t fit, float blur, bool frames, DWORD (WINAPI *hears)(void *told), void *data);
bool VeinPicHeldFailed(IUnknown *held);
plain::Rect VeinPicPlaced(plain::Size own, plain::Size box, uint32_t fit, plain::Point focus);
}
inline const uint8_t *recordOf(const Source &s) { return reinterpret_cast<const uint8_t *>(s.record.data()); }

/// The one that is in memory already, or null.
inline PicRef cached(const Source &src, const Want &w) {
    return unheld(VeinPicCachedOf(recordOf(src), src.record.size(), plain::of(w.px), w.fit, w.blur, w.page, w.frames, w.screen));
}
/// The same, and one that needs no download is read and decoded at once: for a drawing that cannot wait for it. Null for
/// one of the web that is not here yet.
inline PicRef atOnce(const Source &src, const Want &w) {
    return unheld(VeinPicAtOnceOf(recordOf(src), src.record.size(), plain::of(w.px), w.fit, w.blur, w.page, w.frames, w.screen));
}

/// A load under way; it is called off when this goes.
class Load {
public:
    Load() = default;
    explicit Load(IUnknown *seat) { this->seat.Attach(seat); }
    void stop() { seat.Reset(); }
    explicit operator bool() const { return seat != nullptr; }
private:
    Com<IUnknown> seat;
};
/// Loads a picture off the main thread, together with others who want the same, and answers once and later, on the main
/// thread: the picture, or null and why. `urgent` ones, which are on the screen, go first.
using Got = std::function<void(PicRef pic, const std::string &error)>;
inline DWORD WINAPI toldGot(void *told) {
    const Told &t = *static_cast<const Told *>(told);
    const std::unique_ptr<Got> got(static_cast<Got *>(t.data));
    if (!t.stopped && *got) {
        if (t.pic) t.pic->AddRef();
        try { (*got)(unheld(t.pic), std::string(t.why, size_t(t.length))); } catch (...) {}
    }
    return 0;
}
inline Load load(const Source &src, const Want &w, bool urgent, Got got) {
    return Load(VeinPicBegin(recordOf(src), src.record.size(), plain::of(w.px), w.fit, w.blur, w.page, w.frames, w.screen, urgent, toldGot, new Got(std::move(got))));
}

/// A picture that something draws: asked for in each drawing, it loads what is missing and says when to draw again. The
/// one before stays until a sharper one is there. held.blood has it.
class Held {
public:
    Held() = default;
    Held(const Held &) = delete;
    Held &operator=(const Held &) = delete;
    /// What there is of `src` now for a box of `box` points, or null; `came` runs when more is.
    PicRef get(const Source &src, Size box, float scale, uint32_t fit, const std::function<void()> &came, float blur = 0, bool frames = false) {
        if (!it) it.Attach(VeinPicHeldNew());
        *tell = came;
        return unheld(VeinPicHeldGet(it.Get(), recordOf(src), src.record.size(), plain::of(box), scale, fit, blur, frames, toldCame, tell.get()));
    }
    /// It will not come: the source cannot be read.
    bool failed() const { return it && VeinPicHeldFailed(it.Get()); }
    void drop() { it.Reset(); }
private:
    static DWORD WINAPI toldCame(void *told) {
        const Told &t = *static_cast<const Told *>(told);
        auto &came = *static_cast<std::function<void()> *>(t.data);
        if (!t.stopped && came) { auto now = came; try { now(); } catch (...) {} }
        return 0;
    }
    std::unique_ptr<std::function<void()>> tell = std::make_unique<std::function<void()>>();
    Com<IUnknown> it; // after `tell`, which it may tell until it goes
};
/// Where a picture of `own` points lies in a box: by how it fits, and which part of it stays in view (0 to 1 each way).
inline Rect placed(Size own, Size box, uint32_t fit, Point focus = {0.5f, 0.5f}) {
    const plain::Rect r = VeinPicPlaced(plain::of(own), plain::of(box), fit, plain::of(focus));
    return {r.x, r.y, r.w, r.h};
}

/// Grows when a site has other headers: what came from the web is asked for again. `onAgain` runs then, for what draws
/// pictures and does not ask in each drawing, for as long as the app runs.
inline uint32_t edition() { return VeinPicEditionNow(); }
inline DWORD WINAPI toldAgain(void *told) {
    try { (*static_cast<std::function<void()> *>(static_cast<const Told *>(told)->data))(); } catch (...) {}
    return 0;
}
inline void onAgain(std::function<void()> fn) { VeinPicFollow(toldAgain, new std::function<void()>(std::move(fn))); }
/// Forgets the decoded pictures and downloads held in memory. What is shown keeps its own.
inline void trim() { VeinPicTrim(); }

/// The words an `image` component has for those who cannot see it; empty for one that is only decoration, or another node.
/// image_node.blood has them.
extern "C" void VeinImageLabel(const Node *n, OutText *out);
inline std::string label(const Node &n) { std::string s; VeinImageLabel(&n, reinterpret_cast<OutText *>(&s)); return s; }

// ---- Drawing without a window, for the service `picture`

/// draw/flat.cpp sets it: draws the operations of a canvas into `d`, whose `dc` belongs to `gfx().d2d` and is not the shared one,
/// `size` points large. Colors are `argb(color, dark)`; there is no window (`d.window` is null).
using Paint = std::function<void(Draw &d, Reader ops, Size size, bool dark)>;
void onPaint(Paint paint);

// ---- Symbols: symbol.blood

extern "C" bool VeinHasSymbol(const char *name, uint64_t length);
extern "C" float VeinSymbolSide(float size);
extern "C" void VeinDrawSymbol(Draw *d, const char *name, uint64_t length, const Rect *box, float size, uint32_t weight, const D2D1_COLOR_F *ink, bool mirrored);
/// Whether there is one of that name (SF Symbols' names: "chevron.right", "folder.badge.plus").
inline bool hasSymbol(std::string_view name) { return VeinHasSymbol(name.data(), name.size()); }
/// How large a symbol is with letters of `size` points around it, a weight as in fonts (400 regular), at 0, 0.
inline Size symbolSize(std::string_view, float size, uint32_t = 400) { const float side = VeinSymbolSide(size); return {side, side}; }
/// Draws it in the middle of `box`, turned around when `mirrored` and the symbol has a direction to read in.
inline void drawSymbol(Draw &d, std::string_view name, Rect box, float size, uint32_t weight, D2D1_COLOR_F ink, bool mirrored = false) {
    VeinDrawSymbol(&d, name.data(), name.size(), &box, size, weight, &ink, mirrored);
}

}
