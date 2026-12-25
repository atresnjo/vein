// Pixels: out of Windows' codecs and into them, scaled, turned, softened, and as bitmaps of the device.
#include "inside.h"
#include <d2d1_1helper.h>
#include <shlwapi.h>
#include <set>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace vein::pics {

IWICImagingFactory *codecs() {
    // Never let go: threads of the pool may still use it when the app ends.
    static IWICImagingFactory *const f = [] {
        IWICImagingFactory *made = nullptr;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&made));
        return made;
    }();
    return f;
}
Com<IStream> streamOf(std::string_view bytes) {
    Com<IWICStream> s;
    if (!codecs() || bytes.size() > 0xFFFFFFFFu || FAILED(codecs()->CreateStream(&s))) return nullptr;
    if (FAILED(s->InitializeFromMemory(reinterpret_cast<BYTE *>(const_cast<char *>(bytes.data())), DWORD(bytes.size())))) return nullptr;
    return s;
}

std::shared_ptr<Pixels> read(IWICBitmapSource *from) {
    Com<IWICBitmapSource> plain;
    UINT w = 0, h = 0;
    if (!from || FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, from, &plain)) || FAILED(plain->GetSize(&w, &h)) || !w || !h || w > 0xFFFFFFFFu / 4) return nullptr;
    auto p = std::make_shared<Pixels>(w, h);
    if (!p->bits) return nullptr;
    // In bands: one call takes no more than 4 GB, and a codec that is cancelled or fails ends early.
    const UINT row = UINT(p->row()), band = std::max(1u, (256u << 20) / row);
    for (UINT y = 0; y < h; y += band) {
        const UINT rows = std::min(band, h - y);
        const WICRect r{0, INT(y), INT(w), INT(rows)};
        if (FAILED(plain->CopyPixels(&r, row, row * rows, p->bits.get() + size_t(row) * y))) return nullptr;
    }
    return p;
}

/// Its pixels for a codec, which are not copied.
static Com<IWICBitmapSource> sourceOf(const Pixels &p) {
    Com<IWICBitmap> b;
    if (!p.bits || !codecs() || p.size() > 0xFFFFFFFFu) return nullptr;
    codecs()->CreateBitmapFromMemory(p.w, p.h, GUID_WICPixelFormat32bppPBGRA, UINT(p.row()), UINT(p.size()), p.bits.get(), &b);
    return b;
}
std::shared_ptr<Pixels> scaled(const Pixels &p, uint32_t w, uint32_t h) {
    auto from = sourceOf(p);
    Com<IWICBitmapScaler> s;
    if (!from || FAILED(codecs()->CreateBitmapScaler(&s))) return nullptr;
    // Fant averages what falls into a pixel, so that a much smaller picture does not flicker.
    if (FAILED(s->Initialize(from.Get(), w, h, w < p.w || h < p.h ? WICBitmapInterpolationModeFant : WICBitmapInterpolationModeHighQualityCubic))
        && FAILED(s->Initialize(from.Get(), w, h, WICBitmapInterpolationModeFant))) return nullptr;
    return read(s.Get());
}

std::shared_ptr<Pixels> upright(std::shared_ptr<Pixels> p, uint32_t o) {
    if (!p || o < 2 || o > 8) return p;
    const uint32_t w = p->w, h = p->h;
    const bool lies = o >= 5;
    auto out = std::make_shared<Pixels>(lies ? h : w, lies ? w : h);
    if (!out->bits) return nullptr;
    auto *from = reinterpret_cast<const uint32_t *>(p->bits.get());
    auto *to = reinterpret_cast<uint32_t *>(out->bits.get());
    for (uint32_t y = 0; y < out->h; y++) for (uint32_t x = 0; x < out->w; x++) {
        uint32_t u = lies ? y : x, v = lies ? x : y; // where the pixel was, before it is mirrored
        if (o == 2 || o == 3 || o == 7 || o == 8) u = w - 1 - u;
        if (o == 3 || o == 4 || o == 6 || o == 7) v = h - 1 - v;
        to[size_t(y) * out->w + x] = from[size_t(v) * w + u];
    }
    return out;
}

/// Averages of `2 * r + 1` pixels along a line of `n`, `step` bytes from one to the next.
static void average(const uint8_t *from, uint8_t *to, uint32_t n, size_t step, uint32_t r) {
    const uint32_t all = 2 * r + 1;
    // A division by `all` as a multiplication.
    const uint64_t part = ((uint64_t(1) << 32) + all / 2) / all;
    for (int c = 0; c < 4; c++) {
        const uint8_t *f = from + c;
        uint8_t *t = to + c;
        const uint32_t first = f[0], last = f[(n - 1) * step];
        uint64_t sum = uint64_t(first) * (r + 1);
        for (uint32_t i = 1; i <= r; i++) sum += i < n ? f[i * step] : last;
        for (uint32_t i = 0; i < n; i++) {
            t[i * step] = uint8_t(std::min<uint64_t>((sum * part + (uint64_t(1) << 31)) >> 32, 255));
            sum += i + r + 1 < n ? f[(i + r + 1) * step] : last;
            sum -= i >= r ? f[(i - r) * step] : first;
        }
    }
}
void soften(Pixels &p, float sigma) {
    if (sigma <= 0.2f || !p.bits || !p.w || !p.h) return;
    // Three averages one after the other are close to a bell curve of that width.
    uint32_t radii[3];
    const double ideal = std::sqrt(4.0 * sigma * sigma + 1);
    uint32_t low = uint32_t(ideal);
    if (low % 2 == 0) low--;
    const double m = (12.0 * sigma * sigma - 3.0 * low * low - 12.0 * low - 9) / (-4.0 * low - 4);
    for (int i = 0; i < 3; i++) radii[i] = (i < std::lround(m) ? low : low + 2) / 2;
    const size_t row = p.row();
    std::vector<uint8_t> line(std::max(row, size_t(p.h) * 4)), other(line.size());
    for (uint32_t y = 0; y < p.h; y++) {
        uint8_t *at = p.bits.get() + row * y;
        memcpy(line.data(), at, row);
        for (uint32_t r : radii) if (r) { average(line.data(), other.data(), p.w, 4, r); line.swap(other); }
        memcpy(at, line.data(), row);
    }
    // Columns are copied out, which is kinder to the cache than walking down the picture three times.
    for (uint32_t x = 0; x < p.w; x++) {
        uint8_t *at = p.bits.get() + size_t(x) * 4;
        for (uint32_t y = 0; y < p.h; y++) memcpy(&line[size_t(y) * 4], at + row * y, 4);
        for (uint32_t r : radii) if (r) { average(line.data(), other.data(), p.h, 4, r); line.swap(other); }
        for (uint32_t y = 0; y < p.h; y++) memcpy(at + row * y, &line[size_t(y) * 4], 4);
    }
}
bool opaque(const Pixels &p) {
    auto *at = reinterpret_cast<const uint32_t *>(p.bits.get());
    for (size_t i = 0, n = size_t(p.w) * p.h; i < n; i++) if (at[i] >> 24 != 255) return false;
    return true;
}

// ---- Files

std::string encoded(const Pixels &p, Format format, float quality, HRESULT *why) {
    HRESULT hr = E_FAIL;
    auto fail = [&] { if (why) *why = hr; return std::string(); };
    if (!codecs() || !p.bits) return fail();
    const bool full = opaque(p);
    if (format == JPEG_OR_PNG) format = full ? JPEG : PNG;
    // Without a clear part the colors alone are written, in rows that end at four bytes.
    const bool plain = full || format == JPEG;
    Com<IWICBitmapSource> from;
    std::vector<uint8_t> flat;
    if (plain) {
        const size_t row = (size_t(p.w) * 3 + 3) & ~size_t(3);
        if (row * p.h > 0xFFFFFFFFu) return fail();
        flat.resize(row * p.h);
        for (uint32_t y = 0; y < p.h; y++) {
            const uint8_t *f = p.bits.get() + p.row() * y;
            uint8_t *t = flat.data() + row * y;
            // Premultiplied, so what lies under it on white is only added.
            for (uint32_t x = 0; x < p.w; x++, f += 4, t += 3) { const uint32_t white = 255 - f[3]; for (int c = 0; c < 3; c++) t[c] = uint8_t(std::min(f[c] + white, 255u)); }
        }
        Com<IWICBitmap> b;
        hr = codecs()->CreateBitmapFromMemory(p.w, p.h, GUID_WICPixelFormat24bppBGR, UINT(row), UINT(flat.size()), flat.data(), &b);
        from = b;
    } else from = sourceOf(p);
    if (!from) return fail();
    Com<IStream> out;
    Com<IWICBitmapEncoder> encoder;
    Com<IWICBitmapFrameEncode> frame;
    Com<IPropertyBag2> bag;
    WICPixelFormatGUID as = plain ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    if (FAILED(hr = CreateStreamOnHGlobal(nullptr, TRUE, &out)) || FAILED(hr = codecs()->CreateEncoder(format == PNG ? GUID_ContainerFormatPng : format == JPEG ? GUID_ContainerFormatJpeg : GUID_ContainerFormatHeif, nullptr, &encoder))
        || FAILED(hr = encoder->Initialize(out.Get(), WICBitmapEncoderNoCache)) || FAILED(hr = encoder->CreateNewFrame(&frame, &bag))) return fail();
    if (format != PNG && bag) {
        PROPBAG2 name{};
        name.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_R4;
        v.fltVal = std::clamp(quality, 0.f, 1.f);
        bag->Write(1, &name, &v);
    }
    // The encoder may answer another format than it was asked for: then it gets that one.
    Com<IWICBitmapSource> fits;
    if (FAILED(hr = frame->Initialize(bag.Get())) || FAILED(hr = frame->SetSize(p.w, p.h)) || FAILED(hr = frame->SetPixelFormat(&as)) || FAILED(hr = WICConvertBitmapSource(as, from.Get(), &fits))
        || FAILED(hr = frame->WriteSource(fits.Get(), nullptr)) || FAILED(hr = frame->Commit()) || FAILED(hr = encoder->Commit())) return fail();
    HGLOBAL h = nullptr;
    STATSTG s{};
    if (FAILED(hr = GetHGlobalFromStream(out.Get(), &h)) || FAILED(hr = out->Stat(&s, STATFLAG_NONAME))) return fail();
    std::string file;
    if (auto *at = static_cast<const char *>(GlobalLock(h))) { file.assign(at, size_t(s.cbSize.QuadPart)); GlobalUnlock(h); }
    return file;
}
std::string png(const Pixels &p) { return encoded(p, PNG, 1); }
std::string jpeg(const Pixels &p, float quality) { return encoded(p, JPEG, quality); }

HBITMAP bitmapOf(const Pixels &p) {
    BITMAPINFO b{};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = LONG(p.w); b.bmiHeader.biHeight = -LONG(p.h);
    b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32; b.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP h = p.bits ? CreateDIBSection(nullptr, &b, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (h && bits) for (size_t i = 0; i < p.size(); i += 4) {
        const uint8_t *from = p.bits.get() + i;
        uint8_t *to = static_cast<uint8_t *>(bits) + i;
        const uint32_t a = from[3];
        for (int k = 0; k < 3; k++) to[k] = a ? uint8_t(std::min(255u, (from[k] * 255u + a / 2) / a)) : 0;
        to[3] = uint8_t(a);
    }
    return h;
}

// ---- The device

static const D2D1_PIXEL_FORMAT FORMAT = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};

Com<ID2D1Bitmap1> upload(const Pixels &p) {
    Com<ID2D1Bitmap1> b;
    if (p.bits) gfx().dc->CreateBitmap({p.w, p.h}, p.bits.get(), UINT32(p.row()), D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, FORMAT, 96, 96), &b);
    return b;
}
PixelsRef drawn(Size size, float scale, const std::function<void(Draw &)> &draw) {
    const D2D1_SIZE_U px{UINT32(std::max(std::ceil(size.w * scale - 0.01f), 1.f)), UINT32(std::max(std::ceil(size.h * scale - 0.01f), 1.f))};
    // A context of its own: the shared one may be in the middle of a frame.
    Com<ID2D1DeviceContext> dc;
    Com<ID2D1Bitmap1> target, copy;
    if (FAILED(gfx().d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) return nullptr;
    const float dpi = 96 * scale;
    if (std::max(px.width, px.height) > dc->GetMaximumBitmapSize() || FAILED(dc->CreateBitmap(px, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, FORMAT, dpi, dpi), &target))
        || FAILED(dc->CreateBitmap(px, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, FORMAT, dpi, dpi), &copy))) return nullptr;
    dc->SetTarget(target.Get());
    dc->SetDpi(dpi, dpi);
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0));
    Draw d{dc.Get(), nullptr, scale, 1, D2D1::Matrix3x2F::Identity(), true};
    draw(d);
    const HRESULT hr = dc->EndDraw();
    dc->SetTarget(nullptr);
    D2D1_MAPPED_RECT m{};
    if (FAILED(hr) || FAILED(copy->CopyFromBitmap(nullptr, target.Get(), nullptr)) || FAILED(copy->Map(D2D1_MAP_OPTIONS_READ, &m))) return nullptr;
    auto p = std::make_shared<Pixels>(px.width, px.height);
    if (p->bits) for (uint32_t y = 0; y < p->h; y++) memcpy(p->bits.get() + p->row() * y, m.bits + size_t(m.pitch) * y, p->row());
    copy->Unmap();
    return p->bits ? p : nullptr;
}
PixelsRef drawn(ID2D1Image *image, Size size, float scale) { return image ? drawn(size, scale, [&](Draw &d) { d.dc->DrawImage(image); }) : nullptr; }

/// The pictures that have bitmaps on the device now.
struct Uploaded { std::mutex turn; std::set<const Pic *> all; };
static Uploaded &uploaded() { static auto &u = *new Uploaded; return u; }

Pic::~Pic() {
    if (made.empty()) return;
    auto &u = uploaded();
    std::lock_guard l(u.turn);
    u.all.erase(this);
}
size_t Pic::frameAt(double s) const {
    if (frames.size() < 2 || duration <= 0) return 0;
    if (loops && s >= duration * loops) return frames.size() - 1;
    s = std::fmod(std::max(s, 0.0), duration);
    return size_t(std::upper_bound(starts.begin(), starts.end(), s) - starts.begin()) - 1;
}
size_t Pic::cost() const {
    size_t n = 0;
    for (auto &f : frames) n += f->size();
    return n;
}
ID2D1Bitmap1 *Pic::bitmap(size_t i) const {
    if (i >= frames.size()) return nullptr;
    if (generation != gfx().generation) { made.clear(); generation = gfx().generation; }
    if (made.empty()) {
        made.resize(frames.size());
        auto &u = uploaded();
        std::lock_guard l(u.turn);
        u.all.insert(this);
        static bool sweeps;
        if (!std::exchange(sweeps, true)) every(5000, sweep);
    }
    Made &m = made[i];
    if (!m.bitmap) m.bitmap = upload(*frames[i]);
    m.used = now();
    return m.bitmap.Get();
}
void sweep() {
    auto &u = uploaded();
    std::lock_guard l(u.turn);
    const double old = now() - 10000;
    for (auto it = u.all.begin(); it != u.all.end();) {
        const Pic *p = *it;
        bool any = false;
        for (auto &m : p->made) { if (m.used < old) m.bitmap.Reset(); any |= m.bitmap != nullptr; }
        if (!any) { p->made.clear(); it = u.all.erase(it); } else ++it;
    }
}
}
