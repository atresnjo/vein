// What layout.h and blood_layout.h declare in C++: how words, styles and pages cross to layout.blood, and the pictures among
// words for it.
#include "layout.h"
#include "attached.h"

namespace vein::text {

// ---- Words and styles, both ways. layout.blood reads and writes the same.

void styleTo(Bytes &b, const Style &s) {
    b.u32(s.given);
    b.u32(s.flags); b.f32(s.scale); b.f32(s.lineHeight); b.f32(s.spacing); b.f32(s.shrink);
    b.u32(s.under); b.u32(s.through); b.u32(s.rule.light); b.u32(s.rule.dark);
    b.u32(s.letters); b.u32(s.cut); b.u32(s.reading);
    b.u32(s.selection.light); b.u32(s.selection.dark); b.u32(s.shadow.light); b.u32(s.shadow.dark);
    b.f32(s.x); b.f32(s.y); b.f32(s.blur);
    b.str(s.family);
    b.f32(s.underWidth); b.f32(s.underGap);
}
Style styleFrom(Reader &r) {
    Style s;
    s.given = r.flag();
    s.flags = r.u32(); s.scale = r.f32(); s.lineHeight = r.f32(); s.spacing = r.f32(); s.shrink = r.f32();
    s.under = r.u32(); s.through = r.u32(); s.rule = r.color();
    s.letters = r.u32(); s.cut = r.u32(); s.reading = r.u32();
    s.selection = r.color(); s.shadow = r.color(); s.x = r.f32(); s.y = r.f32(); s.blur = r.f32();
    s.family = std::string(r.str());
    s.underWidth = r.f32(); s.underGap = r.f32();
    return s;
}
static void units(Bytes &b, std::wstring_view s) { b.str({reinterpret_cast<const char *>(s.data()), s.size() * 2}); }
std::wstring unitsOf(std::string_view b) {
    std::wstring s(b.size() / 2, 0);
    if (!s.empty()) memcpy(s.data(), b.data(), s.size() * 2);
    return s;
}
std::string bytesOf(const Words &w) {
    Bytes b;
    styleTo(b, w.style);
    units(b, w.text);
    b.f32(w.size); b.u32(w.weight); b.u32(w.align); b.u32(w.lines); b.u32(w.mono); b.u32(w.fg.light); b.u32(w.fg.dark);
    b.u32(uint32_t(w.views.size()));
    for (uint32_t v : w.views) b.u32(v);
    b.u32(uint32_t(w.spans.size()));
    for (const Span &s : w.spans) {
        b.u32(s.at); b.u32(s.length); b.u32(s.fg.light); b.u32(s.fg.dark); b.u32(s.bg.light); b.u32(s.bg.dark);
        b.f32(s.radius); b.f32(s.size); b.f32(s.spacing); b.f32(s.rise);
        b.u32(s.weight); b.u32(s.flags); b.u32(s.under); b.u32(s.through); b.u32(s.rule.light); b.u32(s.rule.dark);
        b.f32(s.underWidth); b.f32(s.underGap);
        b.str(s.family); b.str(s.link);
        b.u32(s.holds); b.u32(s.sits); b.f32(s.width); b.f32(s.height); b.f32(s.base);
        units(b, wide(s.says));
        b.str(s.picture);
    }
    return std::move(b.b);
}
Words wordsOf(Reader &r) {
    Words w;
    w.style = styleFrom(r);
    w.text = unitsOf(r.str());
    w.size = r.f32(); w.weight = r.u32(); w.align = r.u32(); w.lines = r.u32(); w.mono = r.flag(); w.fg = r.color();
    const uint32_t views = r.u32();
    for (uint32_t i = 0; i < views && r.at < r.end; i++) w.views.push_back(r.u32());
    const uint32_t spans = r.u32();
    for (uint32_t i = 0; i < spans && r.at < r.end; i++) {
        Span s;
        s.at = r.u32(); s.length = r.u32(); s.fg = r.color(); s.bg = r.color();
        s.radius = r.f32(); s.size = r.f32(); s.spacing = r.f32(); s.rise = r.f32();
        s.weight = r.u32(); s.flags = r.u32(); s.under = r.u32(); s.through = r.u32(); s.rule = r.color();
        s.underWidth = r.f32(); s.underGap = r.f32();
        s.family = std::string(r.str()); s.link = std::string(r.str());
        s.holds = r.flag(); s.sits = r.u32(); s.width = r.f32(); s.height = r.f32(); s.base = r.f32();
        s.says = narrow(unitsOf(r.str()));
        s.picture = std::string(r.str());
        w.spans.push_back(std::move(s));
    }
    return w;
}

// ---- Pages

/// `seen`: the layout as a number, which this takes over; the share it shrank to, whether it was cut, what the cut took, the
/// views it took away; then whether the words are other than those given, and those.
void Page::take(const std::string &seen) {
    Reader r{reinterpret_cast<const uint8_t *>(seen.data()), reinterpret_cast<const uint8_t *>(seen.data()) + seen.size()};
    const uint64_t low = r.u32(), raw = low | uint64_t(r.u32()) << 32;
    layout.Attach(reinterpret_cast<IDWriteTextLayout *>(raw));
    shrunk = r.f32(); cut = r.flag();
    gone = r.u32(); goneTo = r.u32(); dots = r.u32();
    hidden.assign(r.u32(), false);
    for (size_t i = 0; i < hidden.size(); i++) hidden[i] = r.flag();
    if (r.flag()) words = wordsOf(r);
}
const std::vector<Page::Line> &Page::lines() const {
    if (knows || !code) return known;
    knows = true;
    std::string b;
    VeinPageLines(code.Get(), out(b));
    Reader r{reinterpret_cast<const uint8_t *>(b.data()), reinterpret_cast<const uint8_t *>(b.data()) + b.size()};
    while (r.at + 24 <= r.end) {
        Line l;
        l.from = r.u32(); l.to = r.u32(); l.end = r.u32(); l.top = r.f32(); l.height = r.f32(); l.base = r.f32();
        known.push_back(l);
    }
    return known;
}
}

namespace vein {
namespace {
/// A picture among words, held for as long as a text shows it.
struct Held final : IUnknown {
    explicit Held(pics::PicRef p) : pic(std::move(p)) {}
    pics::PicRef pic;
    ULONG count = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        *out = id == __uuidof(IUnknown) ? this : nullptr;
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
};
}

extern "C" {
IUnknown *VeinTextAttached(const uint8_t *source, uint64_t length, float w, float h, uint32_t slot, plain::Size *pixels) {
    *pixels = {0, 0};
    Reader r{source, source + length};
    const pics::Source src = pics::readSource(r);
    pics::PicRef pic = text::attached(src, {w, h}, slot);
    if (!pic) return nullptr;
    *pixels = plain::of(pic->pixels);
    return new Held(std::move(pic));
}
void VeinTextPictureDraw(IUnknown *picture, ID2D1DeviceContext *dc, float x, float y, float w, float h) {
    if (!picture || !dc) return;
    const pics::PicRef &pic = static_cast<Held *>(picture)->pic;
    ID2D1Bitmap1 *b = pic ? pic->bitmap() : nullptr;
    if (!b) return;
    const Rect r = pics::placed(pic->points(), {w, h}, pics::FIT);
    const D2D1_RECT_F box{x + r.x, y + r.y, x + r.x + r.w, y + r.y + r.h};
    dc->DrawBitmap(b, &box, 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
}
}
}
