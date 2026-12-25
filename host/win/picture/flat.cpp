// The C++ side of blood.h: the pixels and pictures that C++ keeps and what it hands them to draw, for pixels.blood,
// easel.blood and decode.blood; pictures by their source, for held.blood and the component `image`; the workers and the clerk
// of web_win.blood, and what it tells load.cpp; and what svg.blood uses, and what others call of it.
#include "blood.h"
#include "inside.h"
#include <d2d1_1helper.h>
#include <atomic>

namespace vein {
using pics::Pixels;
using pics::Pic;

extern "C" Pixels *VeinPixelsNew(uint32_t w, uint32_t h) {
    auto *p = new (std::nothrow) Pixels(w, h);
    if (p && !p->bits) { delete p; return nullptr; }
    return p;
}
extern "C" void VeinPixelsDrop(Pixels *p) { delete p; }
extern "C" uint8_t *VeinPixelsBits(const Pixels *p, uint32_t *w, uint32_t *h) {
    *w = p ? p->w : 0;
    *h = p ? p->h : 0;
    return p ? p->bits.get() : nullptr;
}

extern "C" uint64_t VeinPicFrames(const Pic *p) { return p->frames.size(); }
extern "C" const Pixels *VeinPicFrame(const Pic *p, uint64_t i) { return i < p->frames.size() ? p->frames[i].get() : nullptr; }

namespace {
/// One decoded picture, held for Blood.
struct HeldPic final : IUnknown {
    explicit HeldPic(pics::PicRef p) : pic(std::move(p)) {}
    pics::PicRef pic;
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
/// A load under way, called off when it goes.
struct HeldLoad final : IUnknown {
    pics::Load load;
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
const pics::PicRef *picOf(IUnknown *p) { return p ? &static_cast<HeldPic *>(p)->pic : nullptr; }
IUnknown *hold(pics::PicRef p) { return p ? new (std::nothrow) HeldPic(std::move(p)) : nullptr; }
std::string textOf(const char *s, uint64_t length) { return length ? std::string(s, size_t(length)) : std::string(); }
pics::Source sourceOf(const uint8_t *source, uint64_t length) { Reader r{source, source + length}; return pics::readSource(r); }
pics::Want wantOf(plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen) {
    pics::Want w;
    w.px = {px.w, px.h};
    w.fit = fit;
    w.blur = blur;
    w.page = page;
    w.frames = frames;
    w.screen = screen;
    return w;
}
}

extern "C" IUnknown *VeinPicCached(const uint8_t *source, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen) {
    const pics::Source src = sourceOf(source, length);
    return src ? hold(pics::cached(src, wantOf(px, fit, blur, page, frames, screen))) : nullptr;
}
extern "C" IUnknown *VeinPicAtOnce(const uint8_t *source, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen) {
    const pics::Source src = sourceOf(source, length);
    return src ? hold(pics::atOnce(src, wantOf(px, fit, blur, page, frames, screen))) : nullptr;
}
extern "C" IUnknown *VeinPicLoad(const uint8_t *source, uint64_t length, plain::Size px, uint32_t fit, float blur, uint32_t page, bool frames, float screen, bool urgent,
                                 void (*got)(IUnknown *data, IUnknown *pic, plain::Reader error), IUnknown *data) {
    auto *l = new (std::nothrow) HeldLoad;
    if (!l) return nullptr;
    Com<IUnknown> keep(data);
    l->load = pics::load(sourceOf(source, length), wantOf(px, fit, blur, page, frames, screen), urgent, [got, keep](pics::PicRef pic, const std::string &error) {
        Com<IUnknown> held;
        held.Attach(hold(std::move(pic)));
        got(keep.Get(), held.Get(), {reinterpret_cast<const uint8_t *>(error.data()), reinterpret_cast<const uint8_t *>(error.data()) + error.size()});
    });
    return l;
}
extern "C" plain::Size VeinPicPixels(IUnknown *pic) { auto *p = picOf(pic); return p && *p ? plain::of((*p)->pixels) : plain::Size{0, 0}; }
extern "C" plain::Size VeinPicPoints(IUnknown *pic) { auto *p = picOf(pic); return p && *p ? plain::of((*p)->points()) : plain::Size{0, 0}; }
extern "C" uint64_t VeinPicCost(IUnknown *pic) { auto *p = picOf(pic); return p && *p ? (*p)->cost() : 0; }
extern "C" bool VeinPicAlone(IUnknown *pic) { return pic && static_cast<HeldPic *>(pic)->count == 1 && static_cast<HeldPic *>(pic)->pic.use_count() == 1; }
extern "C" uint64_t VeinPicFrameAt(IUnknown *pic, double seconds) { auto *p = picOf(pic); return p && *p ? (*p)->frameAt(seconds) : 0; }
extern "C" const Pic *VeinPicOf(IUnknown *pic) { auto *p = picOf(pic); return p ? p->get() : nullptr; }
extern "C" void VeinPicDraw(IUnknown *pic, ID2D1DeviceContext *dc, uint64_t frame, plain::Rect to, float opacity) {
    auto *p = picOf(pic);
    ID2D1Bitmap1 *b = p && *p && dc ? (*p)->bitmap(size_t(frame)) : nullptr;
    if (!b) return;
    const D2D1_RECT_F box{to.x, to.y, to.x + to.w, to.y + to.h};
    dc->DrawBitmap(b, &box, opacity, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
}
extern "C" Pic *VeinPicMake(plain::Size pixels, float scale, bool whole, double duration, uint32_t loops) {
    auto *p = new (std::nothrow) Pic;
    if (!p) return nullptr;
    p->pixels = pixels;
    p->scale = scale;
    p->whole = whole;
    p->duration = duration;
    p->loops = loops;
    return p;
}
extern "C" void VeinPicPut(Pic *p, Pixels *frame, double start) {
    pics::PixelsRef f(frame);
    if (!p) return;
    try {
        p->frames.push_back(std::move(f));
        if (start >= 0) p->starts.push_back(start);
    } catch (...) {}
}
extern "C" IUnknown *VeinPicHeld(Pic *p) {
    if (!p) return nullptr;
    try { return hold(pics::PicRef(p)); } catch (...) { return nullptr; } // the picture went with the failure
}
namespace pics {
PicRef unheld(IUnknown *pic) {
    Com<IUnknown> held;
    held.Attach(pic);
    auto *p = picOf(pic);
    return p ? *p : nullptr;
}
}
extern "C" uint32_t VeinPicEdition() { return pics::edition(); }
extern "C" void VeinPicOnAgain(void (*again)(IUnknown *data), IUnknown *data) {
    Com<IUnknown> keep(data);
    pics::onAgain([again, keep] { again(keep.Get()); }); // for as long as the app runs
}
extern "C" void VeinPicHashed(const char *thumb, uint64_t thumbLength, const char *blur, uint64_t blurLength, void (*got)(IUnknown *data, IUnknown *pic), IUnknown *data) {
    Com<IUnknown> keep(data);
    pics::hashed(textOf(thumb, thumbLength), textOf(blur, blurLength), [got, keep](pics::PicRef pic) {
        Com<IUnknown> held;
        held.Attach(hold(std::move(pic)));
        got(keep.Get(), held.Get());
    });
}
extern "C" bool VeinPicOfSite(const char *url, uint64_t urlLength, const char *site, uint64_t siteLength) {
    return pics::siteOf(textOf(url, urlLength)) == textOf(site, siteLength);
}
extern "C" const double *VeinPicFacts(IUnknown *pic, PicFacts *out) {
    auto *p = picOf(pic);
    *out = {};
    if (!p || !*p) return nullptr;
    const Pic &q = **p;
    *out = {q.frames.size(), q.starts.size(), q.duration, q.loops, q.scale, q.whole};
    return q.starts.data();
}

extern "C" void VeinPicWork(bool urgent, void (*f)(uint64_t data), uint64_t data) { pics::work(urgent, [f, data] { f(data); }); }
extern "C" void VeinPicClerk(void (*f)(uint64_t data), uint64_t data) {
    static auto &clerk = *new sys::Queue; // a queue of its own: what is kept waits for no other file work, nor holds it up
    clerk.run([f, data] { f(data); });
}
extern "C" void VeinPicFetched(IUnknown *got, const uint8_t *bytes, uint64_t size, const char *error, uint64_t length) {
    try {
        static_cast<pics::Called<pics::Fetched> *>(got)->f(size ? std::make_shared<const std::string>(reinterpret_cast<const char *>(bytes), size_t(size)) : nullptr,
                                                           std::string(error, size_t(length)));
    } catch (...) {}
}
extern "C" void VeinPicDone(IUnknown *done) {
    try { static_cast<pics::Called<std::function<void()>> *>(done)->f(); } catch (...) {}
}

extern "C" Draw *VeinPictureDraw(ID2D1DeviceContext *dc, float scale) { return new (std::nothrow) Draw{dc, nullptr, scale, 1, D2D1::Matrix3x2F::Identity(), true}; }
extern "C" void VeinPictureDrawFree(Draw *d) { delete d; }
extern "C" void VeinPicturePaint(Draw *d, const void *paint) {
    try { (*static_cast<const std::function<void(Draw &)> *>(paint))(*d); } catch (...) {}
}
extern "C" void VeinPictureRun(const void *run) {
    try { (*static_cast<const std::function<void()> *>(run))(); } catch (...) {}
}
}


using namespace vein;

struct vein::HeldPixels { std::shared_ptr<pics::Pixels> it; };

static HeldPixels *held(std::shared_ptr<pics::Pixels> p) { return p ? new HeldPixels{std::move(p)} : nullptr; }

extern "C" {
HeldPixels *VeinEaselPaint(uint32_t w, uint32_t h, void (*draw)(ID2D1DeviceContext *, ID2D1Device *, ID2D1Factory1 *, IUnknown *), IUnknown *state) {
    pics::Easel e;
    return e ? held(e.paint(w, h, [&] { draw(e.dc, e.device, e.factory, state); })) : nullptr;
}
HeldPixels *VeinPixelsRead(const uint8_t *file, uint64_t length) {
    const std::string_view bytes(reinterpret_cast<const char *>(file), size_t(length));
    std::string why;
    const auto head = pics::headOf(bytes, why);
    if (!head || !head->w || !head->h) return nullptr;
    return held(pics::shrunk(bytes, std::min(1.0, double(pics::LONGEST) / std::max(head->w, head->h)), why));
}
const uint8_t *VeinPixelsAt(const HeldPixels *p, uint32_t *w, uint32_t *h) { *w = p->it->w; *h = p->it->h; return p->it->bits.get(); }
void VeinPixelsFree(HeldPixels *p) { delete p; }
pics::Pixels *VeinPixelsOut(HeldPixels *p) {
    const std::unique_ptr<HeldPixels> held(p);
    if (!held || !held->it || !held->it->bits) return nullptr;
    auto *out = new (std::nothrow) pics::Pixels;
    if (!out) return nullptr;
    out->w = held->it->w;
    out->h = held->it->h;
    if (held->it.use_count() == 1) { out->bits = std::move(held->it->bits); return out; }
    // Others hold them too: a copy of its own.
    out->bits.reset(new (std::nothrow) uint8_t[held->it->size()]);
    if (!out->bits) { delete out; return nullptr; }
    std::memcpy(out->bits.get(), held->it->bits.get(), held->it->size());
    return out;
}

// What svg.blood has.
IUnknown *VeinSvgRead(const char *xml, uint64_t length, Size *size);
HeldPixels *VeinSvgDraw(IUnknown *svg, uint32_t w, uint32_t h);
ID2D1PathGeometry *VeinSvgPath(ID2D1Factory *factory, const char *d, uint64_t length);
}

namespace vein::pics {
std::unique_ptr<Svg> Svg::read(std::string_view xml) {
    auto s = std::make_unique<Svg>();
    s->code.Attach(VeinSvgRead(xml.data(), xml.size(), &s->size));
    return s->code ? std::move(s) : nullptr;
}
std::shared_ptr<Pixels> Svg::draw(uint32_t w, uint32_t h) {
    const std::unique_ptr<HeldPixels> p(VeinSvgDraw(code.Get(), w, h));
    return p ? p->it : nullptr;
}
Com<ID2D1PathGeometry> svgPath(ID2D1Factory *factory, std::string_view d) {
    Com<ID2D1PathGeometry> g;
    g.Attach(VeinSvgPath(factory, d.data(), d.size()));
    return g;
}
}
