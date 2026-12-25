// The C++ side of blood.h, until texts, pictures and nodes are Blood.
#include "blood.h"
#include "../picture/picture.h"
#include "../text/layout.h"
#include <cmath>
#include <map>

using namespace vein;

namespace {
Rect of(plain::Rect r) { return {r.x, r.y, r.w, r.h}; }
/// `d` as it is for another context, with the transform that has.
Draw through(const Draw &d, ID2D1DeviceContext *dc) {
    Draw here = d;
    here.dc = dc;
    dc->GetTransform(&here.at);
    return here;
}
struct Pictures final : IUnknown {
    explicit Pictures(Node *n) : node(n) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) ? this : nullptr;
        if (*o) AddRef();
        return *o ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++held; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG n = --held; if (!n) delete this; return n; }
    const Ref node;
    std::map<std::string, pics::Held, std::less<>> all; // by their sources
    ULONG held = 1;
};
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// canvas.blood
void VeinArtCanvas(Draw *d, const char *ops, uint64_t length, plain::Size size, int32_t dark, IUnknown *kept);

IDWriteTextLayout *VeinArtWords(const char *s, uint64_t n, const char *families, uint64_t m, float size, uint32_t weight, bool mono, float most, float *base) {
    text::Words w;
    w.text = wide({s, size_t(n)});
    w.size = size; w.weight = weight; w.mono = mono; w.lines = 1;
    w.style.family.assign(families, size_t(m));
    text::Page p = text::set(w, most, -1);
    *base = p.baseline();
    return p.layout.Detach();
}
plain::Size VeinArtSymbolSize(const char *name, uint64_t n, float size) { return plain::of(pics::symbolSize({name, size_t(n)}, size)); }
void VeinArtSymbol(Draw *d, ID2D1DeviceContext *dc, const char *name, uint64_t n, plain::Rect box, float size, const D2D1_COLOR_F *ink) {
    Draw here = through(*d, dc);
    pics::drawSymbol(here, {name, size_t(n)}, of(box), size, 400, *ink);
}
IUnknown *VeinArtPictures(Node *n) { return new Pictures(n); }
void VeinArtPicture(Draw *d, ID2D1DeviceContext *dc, const char *source, uint64_t n, plain::Rect to, IUnknown *pictures) {
    auto *at = reinterpret_cast<const uint8_t *>(source);
    Reader r{at, at + n};
    const pics::Source src = pics::readSource(r);
    if (!src) return;
    const Draw here = through(*d, dc);
    const float dots = here.scale * std::sqrt(std::abs(here.at._11 * here.at._22 - here.at._12 * here.at._21));
    pics::PicRef pic;
    if (pictures) {
        auto *p = static_cast<Pictures *>(pictures);
        pic = p->all[std::string(source, size_t(n))].get(src, {to.w, to.h}, dots, pics::STRETCH, [ref = p->node] { if (Node *n = ref.get()) n->redraw(); });
    } else pic = pics::atOnce(src, {pics::bucket({to.w, to.h}, dots), pics::STRETCH, 0, 0, false, dots});
    if (ID2D1Bitmap1 *bitmap = pic ? pic->bitmap() : nullptr) dc->DrawBitmap(bitmap, of(to).d2d(), 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
}

void VeinArtInto(Draw *d, ID2D1DeviceContext *dc, bool picture) { d->dc = dc; d->picture = picture; }
bool VeinArtBegins(const Draw *d, const Node *n) { return d->sheet < 0 || d->sheet == n->last.from; }
bool VeinArtKnown(const Node *n) { return n->last.known; }
}
#pragma clang diagnostic pop

VEIN_LOAD {
    pics::onPaint([](Draw &d, Reader ops, Size size, bool dark) {
        VeinArtCanvas(&d, reinterpret_cast<const char *>(ops.at), uint64_t(ops.end - ops.at), plain::of(size), dark ? 1 : 0, nullptr);
    });
}
