// Pictures by their source, loaded, decoded and kept once for all parts, and symbols by the Mac's names. All of it is for
// the main thread unless it says otherwise.
#pragma once
#include "../host.h"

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

/// Decodes the first picture of any file Windows can read, upright, no side longer than `longest` (0 for no limit). Null
/// when it cannot; `why` then says it. Any thread that has COM.
PixelsRef decoded(std::string_view file, uint32_t longest = 0, std::string *why = nullptr);
/// Files of them, empty when that fails. Any thread that has COM. What is clear becomes white in a JPEG.
std::string png(const Pixels &p);
std::string jpeg(const Pixels &p, float quality);
/// Draws `image` (as `vein::picture(node)` gives one) at `scale` pixels a point into `size` points. Waits for the device.
PixelsRef drawn(ID2D1Image *image, Size size, float scale);
/// The same for whatever `draw` draws, on nothing.
PixelsRef drawn(Size size, float scale, const std::function<void(Draw &)> &draw);
/// For the shell's drag image: 32 bits, top down, its colors not multiplied by the alpha, for `IDragSourceHelper` does that
/// itself. `AlphaBlend` and layered windows want them multiplied. The caller's to delete. Any thread.
HBITMAP bitmapOf(const Pixels &p);
/// A bitmap of today's device, for as long as `gfx().generation` stays the same.
Com<ID2D1Bitmap1> upload(const Pixels &p);

// ---- Where a picture comes from

struct Source {
    uint32_t kind = 0; // 0 none, 1 the web, 2 a file, 3 what came with the app, 4 bytes
    std::string text;  // the address, the file's whole path (empty when it is none of the app's), its name in the app
    std::shared_ptr<const std::string> bytes;
    uint64_t key = 0;  // tells it from others of its kind
    explicit operator bool() const { return kind != 0; }
    bool operator==(const Source &o) const { return kind == o.kind && key == o.key; }
};
/// What `put_src` of vein/image.blood wrote.
Source readSource(Reader &r);

enum Fit : uint32_t { FILL, FIT, STRETCH, CENTER, SHRINK };
struct Want {
    Size px;             // of the box it is for, in pixels, as `bucket` gives it; 0, 0 for the picture's own size
    uint32_t fit = FIT;
    float blur = 0;      // its radius in pixels
    uint32_t page = 0;   // of a PDF
    bool frames = false; // all of an animation, or the first one alone
    float screen = 1;    // pixels per point
};
/// The pixels of a box of `points`, rounded up, so that a small change decodes nothing anew.
Size bucket(Size points, float scale);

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

    ~Pic();
    /// Its own size in points.
    Size points() const { return {pixels.w / scale, pixels.h / scale}; }
    /// The frame to show so many seconds after it began.
    size_t frameAt(double seconds) const;
    /// A frame as a bitmap of today's device: made when it is first asked for, dropped when nothing asked for a while, so
    /// ask in each drawing and keep nothing. Its DPI is 96: draw it into the rectangle it is to fill. Null while there is none.
    ID2D1Bitmap1 *bitmap(size_t frame = 0) const;
    /// Bytes of its frames.
    size_t cost() const;
private:
    struct Made { Com<ID2D1Bitmap1> bitmap; double used = 0; };
    mutable std::vector<Made> made;
    mutable uint32_t generation = 0;
    friend void sweep();
};
using PicRef = std::shared_ptr<const Pic>;

/// The one that is in memory already, or null.
PicRef cached(const Source &src, const Want &want);
/// The same, and one that needs no download is read and decoded at once: for a drawing that cannot wait for it. Null for
/// one of the web that is not here yet.
PicRef atOnce(const Source &src, const Want &want);

/// A load under way; it is called off when this goes.
class Load {
public:
    struct Inside;
    Load() = default;
    explicit Load(std::shared_ptr<Inside> in) : in(std::move(in)) {}
    Load(Load &&) = default;
    Load &operator=(Load &&o) { if (this != &o) { stop(); in = std::move(o.in); } return *this; }
    ~Load() { stop(); }
    void stop();
    explicit operator bool() const { return in != nullptr; }
private:
    std::shared_ptr<Inside> in;
};
/// Loads a picture off the main thread, together with others who want the same, and answers once and later, on the main
/// thread: the picture, or null and why. `urgent` ones, which are on the screen, go first.
using Got = std::function<void(PicRef pic, const std::string &error)>;
Load load(const Source &src, const Want &want, bool urgent, Got got);

/// A picture that something draws: asked for in each drawing, it loads what is missing and says when to draw again. The
/// one before stays until a sharper one is there.
class Held {
public:
    /// What there is of `src` now for a box of `box` points, or null; `came` runs when more is.
    PicRef get(const Source &src, Size box, float scale, uint32_t fit, const std::function<void()> &came, float blur = 0, bool frames = false);
    /// It will not come: the source cannot be read.
    bool failed() const { return error; }
    void drop();
private:
    Source source;
    Want asked, has;
    PicRef pic;
    Load loading;
    bool error = false;
    uint32_t edition = 0;
};
/// Where a picture of `own` points lies in a box: by how it fits, and which part of it stays in view (0 to 1 each way).
Rect placed(Size own, Size box, uint32_t fit, Point focus = {0.5f, 0.5f});

/// Grows when a site has other headers: what came from the web is asked for again. `onAgain` runs then, for what draws
/// pictures and does not ask in each drawing.
uint32_t edition();
Stop onAgain(std::function<void()> fn);
/// Forgets the decoded pictures and downloads held in memory. What is shown keeps its own.
void trim();

/// The words an `image` component has for those who cannot see it; empty for one that is only decoration, or another node.
std::string label(const Node &n);

// ---- Drawing without a window, for the service `picture`

/// draw/pictures.cpp sets it: draws the operations of a canvas into `d`, whose `dc` belongs to `gfx().d2d` and is not the shared one,
/// `size` points large. Colors are `argb(color, dark)`; there is no window (`d.window` is null).
using Paint = std::function<void(Draw &d, Reader ops, Size size, bool dark)>;
void onPaint(Paint paint);

// ---- Symbols

/// Whether there is one of that name (SF Symbols' names: "chevron.right", "folder.badge.plus").
bool hasSymbol(std::string_view name);
/// How large a symbol is with letters of `size` points around it, a weight as in fonts (400 regular), at 0, 0.
Size symbolSize(std::string_view name, float size, uint32_t weight = 400);
/// Draws it in the middle of `box`, turned around when `mirrored` and the symbol has a direction to read in.
void drawSymbol(Draw &d, std::string_view name, Rect box, float size, uint32_t weight, D2D1_COLOR_F ink, bool mirrored = false);

}
