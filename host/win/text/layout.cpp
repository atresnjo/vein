// Setting a text: its fonts and stretches, how it breaks, shrinks and is cut, and drawing it.
#include "layout.h"
#include "attached.h"
#include <d2d1_1helper.h>
#include <d2d1effects.h>
#include <algorithm>
#include <cmath>
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dxguid.lib")

namespace vein::text {

// ---- Reading what Blood wrote

Style readStyle(Reader r) {
    Style s;
    if (!r.has() || r.at + 76 > r.end) return s;
    s.given = true;
    s.flags = r.u32(); s.scale = r.f32(); s.lineHeight = r.f32(); s.spacing = r.f32(); s.shrink = r.f32();
    s.under = r.u32(); s.through = r.u32(); s.rule = r.color();
    s.letters = r.u32(); s.cut = r.u32(); s.reading = r.u32();
    s.selection = r.color(); s.shadow = r.color(); s.x = r.f32(); s.y = r.f32(); s.blur = r.f32();
    s.family = std::string(r.str());
    if (s.flags & T_RULED) { s.underWidth = r.f32(); s.underGap = r.f32(); }
    if (s.scale <= 0) s.scale = 1;
    return s;
}
Style styleOf(const Node *n) {
    auto *t = n ? n->get<Type>() : nullptr;
    if (!t) return {};
    auto *p = reinterpret_cast<const uint8_t *>(t->bytes.data());
    return readStyle(Reader{p, p + t->bytes.size()});
}
/// UTF-8 offsets as UTF-16 ones, asked for mostly in their order.
struct Units {
    const char *text; uint32_t length, at = 0, unit = 0;
    uint32_t of(uint32_t byte) {
        if (byte < at) at = unit = 0;
        byte = std::min(byte, length);
        while (at < byte) {
            const uint8_t c = uint8_t(text[at]);
            const uint32_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            at += n; unit += n == 4 ? 2 : 1;
        }
        return unit;
    }
};
std::wstring cased(std::wstring s, const Style &style) {
    if (!style.letters || s.empty()) return s;
    const DWORD how = style.letters == 1 ? LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING : style.letters == 2 ? LCMAP_LOWERCASE | LCMAP_LINGUISTIC_CASING : LCMAP_TITLECASE;
    std::wstring out(s.size(), 0);
    return LCMapStringEx(LOCALE_NAME_USER_DEFAULT, how, s.data(), int(s.size()), out.data(), int(out.size()), nullptr, nullptr, 0) == int(out.size()) ? out : s;
}
Words read(const VeinText &t, const Style &style) {
    Words w;
    w.style = style;
    w.size = (t.size > 0 ? t.size : 14) * style.scale;
    w.weight = t.weight ? t.weight : 400;
    w.mono = t.mono != 0;
    w.align = t.align; w.lines = t.lines; w.fg = t.fg;
    w.text = wide({t.text, t.textLen});
    Units units{t.text, t.textLen};
    Reader r{t.data, t.data + t.dataLen};
    if (!style.given) {
        // Plain text with stretches of its own color, weight or slant: 28 bytes each.
        while (r.at && r.at + 28 <= r.end) {
            Span s;
            const uint32_t at = r.u32(), n = r.u32();
            s.fg = r.color(); s.bg = r.color();
            const uint32_t look = r.u32();
            s.weight = look & 0x7FFF;
            if (look & 0x8000) s.flags = T_ITALIC;
            s.at = units.of(at); s.length = units.of(at + n) - s.at;
            if (s.length) w.spans.push_back(std::move(s));
        }
    } else while (style.flags & T_RUNS && r.at && r.at < r.end) {
        Span s;
        const uint32_t at = r.u32(), n = r.u32();
        s.fg = r.color(); s.bg = r.color();
        s.radius = r.f32(); s.size = r.f32() * style.scale; s.weight = r.u32(); s.flags = r.u32();
        s.spacing = r.f32() * style.scale; s.under = r.u32(); s.through = r.u32(); s.rule = r.color();
        s.family = std::string(r.str()); s.link = std::string(r.str());
        if (s.flags & T_RISE) s.rise = r.f32() * style.scale;
        if (s.flags & T_PICTURE) {
            const pics::Source src = pics::readSource(r);
            s.width = r.f32() * style.scale; s.height = r.f32() * style.scale;
            r.u32();
            if (s.height <= 0) s.height = w.size;
            const bool follows = s.width <= 0; // its own shape, once that is known
            if (follows) s.width = s.height;
            s.picture = attached(src, {s.width, s.height}, t.slot);
            if (follows && s.picture && s.picture->pixels.h > 0) s.width = s.height * s.picture->pixels.w / s.picture->pixels.h;
            s.base = s.height + std::round((w.size * 0.7f - s.height) / 2); // in the middle of the letters
            s.holds = true;
        }
        if (s.flags & T_VIEW) { s.sits = r.u32(); s.says = std::string(r.str()); s.width = r.f32(); s.height = r.f32(); s.base = r.f32(); s.holds = true; }
        if (s.flags & T_RULED) { s.underWidth = r.f32() * style.scale; s.underGap = r.f32() * style.scale; }
        s.at = units.of(at); s.length = units.of(at + n) - s.at;
        if (!s.length) continue;
        if (s.flags & T_VIEW) w.views.push_back(s.at);
        w.spans.push_back(std::move(s));
    }
    w.text = cased(std::move(w.text), style);
    return w;
}
bool runsBack(std::wstring_view s) {
    for (size_t i = 0; i < s.size(); i += 64) {
        WORD kinds[64];
        const int n = int(std::min<size_t>(64, s.size() - i));
        if (!GetStringTypeW(CT_CTYPE2, s.data() + i, n, kinds)) return false;
        for (int k = 0; k < n; k++) { if (kinds[k] == C2_RIGHTTOLEFT) return true; if (kinds[k] == C2_LEFTTORIGHT) return false; }
    }
    return false;
}
std::wstring copied(const Words &w, uint32_t from, uint32_t to) {
    std::wstring all;
    to = std::min(to, uint32_t(w.text.size()));
    while (from < to) {
        const Span *next = nullptr;
        for (const Span &s : w.spans) if (s.holds && s.at + s.length > from && s.at < to && (!next || s.at < next->at)) next = &s;
        const uint32_t stop = next ? std::max(next->at, from) : to;
        all.append(w.text, from, stop - from);
        if (!next) break;
        all += wide(next->says);
        from = next->at + next->length;
    }
    return all;
}
uint32_t copiedLength(const Words &w, uint32_t at) {
    uint32_t n = std::min(at, uint32_t(w.text.size()));
    for (const Span &s : w.spans) if (s.holds && s.at < at) n = n - std::min(s.length, at - s.at) + uint32_t(wide(s.says).size());
    return n;
}

// ---- What stands among the words

/// Room for a view or a picture, or words that stand higher or lower than the line.
class Holder final : public IDWriteInlineObject {
public:
    float width, height, base;
    Com<IDWriteTextLayout> raised;
    pics::PicRef picture;
    Holder(float w, float h, float b) : width(w), height(h), base(b) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) noexcept override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IDWriteInlineObject)) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() noexcept override { ULONG n = --count; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE Draw(void *, IDWriteTextRenderer *, FLOAT x, FLOAT y, BOOL, BOOL, IUnknown *effect) noexcept override {
        if (picture && to) if (ID2D1Bitmap1 *b = picture->bitmap()) {
            const Rect r = pics::placed(picture->points(), {width, height}, pics::FIT);
            const D2D1_RECT_F box{x + r.x, y + r.y, x + r.x + r.w, y + r.y + r.h};
            to->DrawBitmap(b, &box, 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        }
        if (!raised) return S_OK;
        Com<ID2D1Brush> ink;
        if (effect) effect->QueryInterface(IID_PPV_ARGS(&ink));
        if (!ink) ink = plain;
        if (ink && to) to->DrawTextLayout({x, y}, raised.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMetrics(DWRITE_INLINE_OBJECT_METRICS *m) noexcept override { *m = {width, height, base, FALSE}; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetOverhangMetrics(DWRITE_OVERHANG_METRICS *m) noexcept override { *m = {}; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetBreakConditions(DWRITE_BREAK_CONDITION *a, DWRITE_BREAK_CONDITION *b) noexcept override { *a = *b = DWRITE_BREAK_CONDITION_NEUTRAL; return S_OK; }
    /// What the words around it are drawn with now.
    static ID2D1Brush *plain;
    static ID2D1DeviceContext *to;
private:
    ULONG count = 1;
};
ID2D1Brush *Holder::plain = nullptr;
ID2D1DeviceContext *Holder::to = nullptr;

// ---- Laying out

static const float NO_END = 1000000;

static Com<IDWriteTypography> features(uint32_t flags) {
    Com<IDWriteTypography> t;
    if (FAILED(gfx().dwrite->CreateTypography(&t))) return t;
    if (flags & T_TABULAR) t->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
    if (flags & T_OLD_DIGITS) t->AddFontFeature({DWRITE_FONT_FEATURE_TAG_OLD_STYLE_FIGURES, 1});
    if (flags & T_SMALL_CAPS) t->AddFontFeature({DWRITE_FONT_FEATURE_TAG_SMALL_CAPITALS, 1});
    return t;
}
static const uint32_t FEATURES = T_TABULAR | T_OLD_DIGITS | T_SMALL_CAPS;
static std::vector<DWRITE_LINE_METRICS> linesOf(IDWriteTextLayout *l) {
    UINT32 n = 0;
    l->GetLineMetrics(nullptr, 0, &n);
    std::vector<DWRITE_LINE_METRICS> all(n);
    if (n && FAILED(l->GetLineMetrics(all.data(), n, &n))) all.clear();
    return all;
}
static DWRITE_FONT_WEIGHT heft(uint32_t w) { return DWRITE_FONT_WEIGHT(std::clamp(w, 1u, 999u)); }
/// The variable cut of the system's font has no small capitals and no old digits; the one before it has.
static std::wstring having(std::wstring name, uint32_t flags) { return flags & (T_SMALL_CAPS | T_OLD_DIGITS) && name.starts_with(L"Segoe UI Variable") ? L"Segoe UI" : name; }
static Com<IDWriteTextFormat> format(const std::string &families, bool mono, float size, uint32_t weight, uint32_t flags) {
    const bool italic = flags & T_ITALIC;
    auto [name, collection] = family(families, mono, size);
    name = having(name, flags);
    static const std::wstring locale = wide(localeTag());
    Com<IDWriteTextFormat> f;
    gfx().dwrite->CreateTextFormat(name.c_str(), collection.Get(), heft(weight), italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, std::max(size, 0.1f), locale.c_str(), &f);
    return f;
}
/// How wide a tab is in code: four digits.
static float tabs(const std::string &families, float size) {
    static std::unordered_map<int, float> known;
    auto [i, fresh] = known.try_emplace(int(size * 10), size * 2.2f);
    if (fresh) {
        Com<IDWriteTextLayout> l;
        DWRITE_TEXT_METRICS m;
        auto f = format(families, true, size, 400, 0);
        if (f && SUCCEEDED(gfx().dwrite->CreateTextLayout(L"0000", 4, f.Get(), NO_END, NO_END, &l)) && SUCCEEDED(l->GetMetrics(&m)) && m.width > 0) i->second = m.width;
    }
    return i->second;
}
void paintEmoji(IDWriteTextLayout *l, std::wstring_view s) {
    // U+FE0F asks for the picture where the font has a plain sign of the same character, and for all that is joined to it.
    auto before = [&](size_t i) { return i >= 2 && IS_LOW_SURROGATE(s[i - 1]) && IS_HIGH_SURROGATE(s[i - 2]) ? i - 2 : i ? i - 1 : 0; };
    auto after = [&](size_t i) { return i + 1 < s.size() && IS_HIGH_SURROGATE(s[i]) && IS_LOW_SURROGATE(s[i + 1]) ? i + 2 : std::min(i + 1, s.size()); };
    for (size_t i = s.find(0xFE0F); l && i != s.npos;) {
        size_t from = before(i), to = i + 1;
        while (from && s[from - 1] == 0x200D) { from = before(from - 1); if (from && s[from] == 0xFE0F) from = before(from); }
        while (to < s.size()) {
            const bool tone = s[to] == 0xD83C && to + 1 < s.size() && s[to + 1] >= 0xDFFB && s[to + 1] <= 0xDFFF;
            if (s[to] == 0x20E3 || s[to] == 0xFE0F) to++; else if (tone) to += 2; else if (s[to] == 0x200D && to + 1 < s.size()) to = after(to + 1); else break;
        }
        const DWRITE_TEXT_RANGE r{UINT32(from), UINT32(to - from)};
        l->SetFontCollection(nullptr, r);
        l->SetFontFamilyName(L"Segoe UI Emoji", r);
        i = s.find(0xFE0F, to);
    }
}
static Com<IDWriteTextLayout> lay(const Words &w, float width, float k) {
    const Style &y = w.style;
    const bool mono = w.mono || y.flags & T_MONO, one = w.lines == 1;
    const float size = w.size * k;
    auto f = format(y.family, mono, size, w.weight, y.flags);
    Com<IDWriteTextLayout> l;
    if (!f || FAILED(gfx().dwrite->CreateTextLayout(w.text.data(), UINT32(w.text.size()), f.Get(), std::max(width, 0.f), NO_END, &l))) return nullptr;
    const DWRITE_TEXT_RANGE all{0, UINT32(w.text.size())};
    l->SetWordWrapping(one ? DWRITE_WORD_WRAPPING_NO_WRAP : DWRITE_WORD_WRAPPING_WRAP);
    const bool back = y.reading ? y.reading == 2 : runsBack(w.text);
    if (back) l->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
    auto side = DWRITE_TEXT_ALIGNMENT_LEADING;
    if (y.flags & T_JUSTIFY) side = DWRITE_TEXT_ALIGNMENT_JUSTIFIED;
    else if (w.align == 1 || w.align == 4) side = DWRITE_TEXT_ALIGNMENT_CENTER;
    else if (w.align == 2) side = DWRITE_TEXT_ALIGNMENT_TRAILING;
    else if (w.align >= 3) side = (w.align == 3) == back ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING; // left or right, whichever way it runs
    l->SetTextAlignment(side);
    if (mono) l->SetIncrementalTabStop(tabs(y.family, size));
    if (y.flags & FEATURES) if (auto t = features(y.flags)) l->SetTypography(t.Get(), all);
    Com<IDWriteTextLayout1> l1;
    l.As(&l1);
    if (y.spacing != 0 && l1) l1->SetCharacterSpacing(0, y.spacing * y.scale * k, 0, all);
    auto first = linesOf(l.Get());
    float tall = 0;
    for (const Span &s : w.spans) {
        const DWRITE_TEXT_RANGE r{s.at, s.length};
        const uint32_t flags = s.flags | y.flags, weight = s.weight ? s.weight : w.weight;
        const float own = (s.size > 0 ? s.size : w.size) * k;
        const bool code = mono || s.flags & T_MONO;
        const std::string &named = !s.family.empty() ? s.family : s.flags & T_MONO ? s.family : y.family;
        if (s.size > 0 || !s.family.empty() || s.flags & T_MONO) {
            auto [name, collection] = family(named, code, own);
            l->SetFontCollection(collection.Get(), r);
            l->SetFontFamilyName(having(name, flags).c_str(), r);
            l->SetFontSize(own, r);
        } else if (s.flags & (T_SMALL_CAPS | T_OLD_DIGITS)) {
            auto [name, collection] = family(named, code, own);
            l->SetFontFamilyName(having(name, flags).c_str(), r);
        }
        if (s.weight) l->SetFontWeight(heft(s.weight), r);
        if (s.flags & T_ITALIC) l->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, r);
        if (s.flags & FEATURES) if (auto t = features(flags)) l->SetTypography(t.Get(), r);
        if (s.spacing != 0 && l1) l1->SetCharacterSpacing(0, s.spacing * k, 0, r);
        if (s.holds && !first.empty()) {
            const float up = first[0].baseline, down = first[0].height - up, h = s.height;
            float base = s.base >= 0 ? s.base : h;
            if (s.sits == 1) base = up; else if (s.sits == 2) base = h - down; else if (s.sits == 3) base = h / 2 + size * 0.25f;
            Com<Holder> o;
            o.Attach(new Holder(s.width, h, base));
            o->picture = s.picture;
            l->SetInlineObject(o.Get(), r);
            tall = std::max(tall, h);
        } else if (s.rise != 0) {
            auto f = format(named, code, own, weight, flags);
            Com<IDWriteTextLayout> up;
            DWRITE_TEXT_METRICS m;
            if (f && SUCCEEDED(gfx().dwrite->CreateTextLayout(w.text.data() + s.at, s.length, f.Get(), NO_END, NO_END, &up)) && SUCCEEDED(up->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) && SUCCEEDED(up->GetMetrics(&m))) {
                auto lines = linesOf(up.Get());
                Com<Holder> o;
                o.Attach(new Holder(m.widthIncludingTrailingWhitespace, m.height, (lines.empty() ? own : lines[0].baseline) + s.rise * k));
                o->raised = up;
                l->SetInlineObject(o.Get(), r);
            }
        }
    }
    paintEmoji(l.Get(), w.text);
    // Every line as high as was said, with the letters in its middle; one with a view that needs more takes it.
    const float high = y.lineHeight * y.scale * k;
    if (high > 0 && tall <= high && !first.empty()) l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, high, (high - first[0].height) / 2 + first[0].baseline);
    return l;
}

/// How many lines there is room for: at least one.
static size_t room(const std::vector<DWRITE_LINE_METRICS> &lines, uint32_t most, float height) {
    size_t n = 0;
    float at = 0;
    for (auto &l : lines) {
        at += l.height;
        if (n && height >= 0 && at > height + 1) break;
        n++;
        if (most && n == most) break;
    }
    return n;
}
static bool fits(IDWriteTextLayout *l, uint32_t most, float width, float height) {
    DWRITE_TEXT_METRICS m;
    if (!l || FAILED(l->GetMetrics(&m))) return true;
    auto lines = linesOf(l);
    return room(lines, most, height) >= lines.size() && m.width <= width + 0.5f;
}
/// Without what is from `a` to `b`, an ellipsis in its place.
static Words without(const Words &w, uint32_t a, uint32_t b, bool dots) {
    Words s = w;
    const uint32_t n = dots ? 1 : 0;
    s.text = w.text.substr(0, a) + (dots ? L"\u2026" : L"") + w.text.substr(b);
    s.spans.clear();
    for (Span one : w.spans) {
        uint32_t from = one.at, to = one.at + one.length;
        auto moved = [&](uint32_t at) { return at <= a ? at : at >= b ? at - (b - a) + n : a; };
        const bool lost = one.holds && from >= a && from < b;
        from = moved(from); to = moved(to);
        // The dots look as what they stand for begins.
        if (dots && one.at <= a && one.at + one.length > a && !one.holds) to = std::max(to, a + 1);
        if (lost || to <= from) continue;
        one.at = from; one.length = to - from;
        s.spans.push_back(std::move(one));
    }
    return s;
}
static uint32_t whole(const std::wstring &s, uint32_t at) { return at < s.size() && at && IS_LOW_SURROGATE(s[at]) ? at - 1 : at; }

Page set(const Words &given, float width, float height) {
    Page p;
    p.words = given;
    p.width = width; p.height = height;
    p.hidden.assign(given.views.size(), false);
    const uint32_t most = given.lines;
    p.layout = lay(given, width, 1);
    if (!p.layout || fits(p.layout.Get(), most, width, height)) return p;
    if (given.style.shrink > 0 && given.style.shrink < 1) {
        float low = given.style.shrink, high = 1;
        for (int i = 0; i < 6; i++) { const float mid = (low + high) / 2; (fits(lay(given, width, mid).Get(), most, width, height) ? low : high) = mid; }
        p.shrunk = low;
        p.layout = lay(given, width, low);
        if (!p.layout || fits(p.layout.Get(), most, width, height)) return p;
    }
    p.cut = true;
    const auto lines = linesOf(p.layout.Get());
    const size_t shown = room(lines, most, height);
    if (!shown) return p;
    uint32_t start = 0;
    for (size_t i = 0; i + 1 < shown; i++) start += lines[i].length;
    const uint32_t end = uint32_t(given.text.size()), here = lines[shown - 1].length, breaks = lines[shown - 1].newlineLength;
    const uint32_t how = given.style.cut;
    if (how >= 3) { // clipped: only whole lines below go
        if (shown < lines.size()) { p.gone = start + here - breaks; p.goneTo = end; p.words = without(given, p.gone, end, false); p.layout = lay(p.words, width, p.shrunk); }
    } else if (how == 0 && given.lines == 1) {
        if (shown < lines.size()) { p.gone = start + here - breaks; p.goneTo = end; p.dots = 1; p.words = without(given, p.gone, end, true); p.layout = lay(p.words, width, p.shrunk); }
        Com<IDWriteInlineObject> dots;
        const DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (p.layout && SUCCEEDED(gfx().dwrite->CreateEllipsisTrimmingSign(p.layout.Get(), &dots))) p.layout->SetTrimming(&t, dots.Get());
    } else {
        const uint32_t rest = end - start;
        auto cut = [&](uint32_t keep, uint32_t &a, uint32_t &b) {
            if (how == 1) { a = start; b = end - keep; }
            else if (how == 2) { a = start + (keep + 1) / 2; b = end - keep / 2; }
            else {
                a = start + keep; b = end;
                while (a > start && iswspace(given.text[a - 1])) a--;
            }
            a = whole(given.text, a);
            if (b < end && IS_LOW_SURROGATE(given.text[b])) b++;
        };
        uint32_t low = 0, high = how == 0 ? std::min(rest, here + 1) : rest;
        while (low < high) {
            const uint32_t mid = (low + high + 1) / 2;
            uint32_t a, b;
            cut(mid, a, b);
            if (fits(lay(without(given, a, b, true), width, p.shrunk).Get(), uint32_t(shown), width, -1)) low = mid; else high = mid - 1;
        }
        uint32_t a, b;
        cut(low, a, b);
        p.gone = a; p.goneTo = b; p.dots = 1;
        p.words = without(given, a, b, true);
        p.layout = lay(p.words, width, p.shrunk);
        for (size_t i = 0; i < given.views.size(); i++) p.hidden[i] = given.views[i] >= a && given.views[i] < b;
        for (uint32_t &v : p.words.views) v = v < a ? v : v >= b ? v - (b - a) + 1 : 0;
    }
    // One that is off the edge is as gone as one cut away.
    for (size_t i = 0; i < p.hidden.size() && p.layout; i++) if (!p.hidden[i]) {
        FLOAT x, y;
        DWRITE_HIT_TEST_METRICS m;
        if (p.words.views[i] >= p.words.text.size() || (SUCCEEDED(p.layout->HitTestTextPosition(p.words.views[i], FALSE, &x, &y, &m)) && (m.isTrimmed || m.left + m.width > width + 0.5f || m.left < -0.5f))) p.hidden[i] = true;
    }
    return p;
}

// ---- Asking

Size Page::used() const {
    DWRITE_TEXT_METRICS m{};
    if (!layout || FAILED(layout->GetMetrics(&m))) return {};
    const float w = words.lines == 1 ? std::max(m.widthIncludingTrailingWhitespace, m.width) : m.width;
    float h = 0;
    for (auto &l : linesOf(layout.Get())) h += l.height;
    return {std::min(std::ceil(w) + 1, width), std::ceil(h)};
}
float Page::baseline() const {
    auto lines = layout ? linesOf(layout.Get()) : std::vector<DWRITE_LINE_METRICS>();
    return lines.empty() ? words.size : lines[0].baseline;
}
float Page::lead() const { return shrunk < 1 && !(words.style.flags & T_SELECTABLE) && height > 0 ? std::max(std::floor((height - used().h) / 2), 0.f) : 0; }
/// The top and the baseline of the line a place is on.
static std::pair<float, float> lineAt(const std::vector<DWRITE_LINE_METRICS> &lines, uint32_t at) {
    float top = 0;
    uint32_t end = 0;
    for (auto &l : lines) { end += l.length; if (at < end || &l == &lines.back()) return {top, top + l.baseline}; top += l.height; }
    return {0, 0};
}
Point Page::view(uint32_t n) const {
    if (!layout || n >= words.views.size() || hidden[n]) return {};
    const uint32_t at = words.views[n];
    FLOAT x, y;
    DWRITE_HIT_TEST_METRICS m;
    Com<IDWriteInlineObject> o;
    DWRITE_INLINE_OBJECT_METRICS size{};
    if (FAILED(layout->HitTestTextPosition(at, FALSE, &x, &y, &m)) || FAILED(layout->GetInlineObject(at, &o)) || !o) return {};
    o->GetMetrics(&size);
    return {m.left, lineAt(linesOf(layout.Get()), at).second - size.baseline + lead()};
}
std::vector<Rect> Page::rects(uint32_t at, uint32_t length) const {
    std::vector<Rect> all;
    if (!layout || !length) return all;
    UINT32 n = 0;
    layout->HitTestTextRange(at, length, 0, 0, nullptr, 0, &n);
    std::vector<DWRITE_HIT_TEST_METRICS> m(n);
    if (!n || FAILED(layout->HitTestTextRange(at, length, 0, 0, m.data(), n, &n))) return all;
    for (auto &one : m) if (!one.isTrimmed) {
        // Stretches of one line that touch are one.
        if (!all.empty() && all.back().y == one.top && std::abs(all.back().x + all.back().w - one.left) < 0.1f) { all.back().w += one.width; all.back().h = std::max(all.back().h, one.height); }
        else all.push_back({one.left, one.top, one.width, one.height});
    }
    return all;
}
const Span *Page::link(Point p, float slop) const {
    p.y -= lead();
    for (const Span &s : words.spans) if (!s.link.empty()) for (Rect r : rects(s.at, s.length))
        if (Rect{r.x - slop, r.y - slop, r.w + 2 * slop, r.h + 2 * slop}.contains(p)) return &s;
    return nullptr;
}

// ---- Selecting and typing

const std::vector<Page::Line> &Page::lines() const {
    if (!known.empty() || !layout) return known;
    float top = 0;
    uint32_t at = 0;
    for (auto &l : linesOf(layout.Get())) {
        known.push_back({at, at + l.length - l.newlineLength, at + l.length, top, l.height, top + l.baseline});
        at += l.length; top += l.height;
    }
    return known;
}
size_t Page::lineOf(uint32_t at, bool upper) const {
    const auto &all = lines();
    size_t i = 0;
    while (i + 1 < all.size() && (at > all[i].end || (at == all[i].end && !(upper && all[i].to == all[i].end)))) i++;
    return i;
}
uint32_t Page::hit(Point p, bool *upper) const {
    if (upper) *upper = false;
    const auto &all = lines();
    if (all.empty()) return 0;
    size_t i = 0;
    while (i + 1 < all.size() && p.y >= all[i].top + all[i].height) i++;
    const Line &l = all[i];
    BOOL trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    if (FAILED(layout->HitTestPoint(p.x, l.top + l.height / 2, &trailing, &inside, &m))) return l.from;
    const uint32_t at = std::clamp(m.textPosition + (trailing ? m.length : 0), l.from, l.to);
    if (upper) *upper = at == l.to && at > l.from && l.to == l.end && i + 1 < all.size();
    return at;
}
Rect Page::caret(uint32_t at, bool upper) const {
    const auto &all = lines();
    if (all.empty()) return {0, 0, 0, words.size * 1.33f};
    if (up < 0) {
        up = all[0].base; down = all[0].height - up;
        if (words.style.lineHeight > 0) {
            Words one;
            one.text = L"x"; one.style = words.style; one.size = words.size; one.weight = words.weight; one.mono = words.mono;
            one.style.lineHeight = 0;
            if (auto l = lay(one, NO_END, shrunk)) if (auto m = linesOf(l.Get()); !m.empty()) { up = m[0].baseline; down = m[0].height - up; }
        }
    }
    at = std::min(at, uint32_t(words.text.size()));
    const Line &l = all[lineOf(at, upper)];
    FLOAT x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS m;
    const bool end = upper && at > l.from && at == l.to;
    layout->HitTestTextPosition(end ? at - 1 : at, end, &x, &y, &m);
    return {x, l.base - up, 0, up + down};
}
std::vector<Rect> Page::chosen(const Chosen &c) const {
    std::vector<Rect> all;
    if (c.from >= c.to && !c.on) return all;
    const uint32_t to = std::max(c.to, c.from);
    for (const Line &l : lines()) {
        const bool last = &l == &known.back(), breaks = last ? c.on && to >= l.to : c.from <= l.to && to > l.to && l.end > l.to;
        const uint32_t a = std::max(c.from, l.from), b = std::min(to, l.to);
        if (a < b) for (Rect r : rects(a, b - a)) all.push_back({r.x, l.top, r.w, l.height});
        if (!breaks || c.from > l.to) continue;
        const float x = caret(l.to, false).x, wide = words.size * shrunk * 0.3f;
        all.push_back({runsBack(words.text) ? x - wide : x, l.top, wide, l.height});
    }
    return all;
}

// ---- Drawing

/// On the pixels: two boxes that touch neither overlap nor leave a gap.
static void settle(std::vector<Rect> &boxes, Point o, float scale) {
    auto even = [&](float v) { return std::round(v * scale) / scale; };
    for (Rect &r : boxes) { const float x = even(o.x + r.x), y = even(o.y + r.y); r = {x, y, even(o.x + r.x + r.w) - x, even(o.y + r.y + r.h) - y}; }
}
void Page::draw(Draw &d, Point at, VeinColor fg, const Chosen *c) {
    if (!layout) return;
    // The system's covers the letters, and they are drawn again on it in the color that goes with it.
    if (c && c->active && clear(c->color)) { draw(d, at, fg); over(d, at, *c, vein::color(SELECTED), vein::color(ON_SELECTED)); return; }
    if (c) {
        auto boxes = chosen(*c);
        settle(boxes, {at.x, at.y + lead()}, d.scale);
        for (const Rect &r : boxes) d.dc->FillRectangle(r.d2d(), brush(c->active ? c->color : VeinColor{8, 8}));
    }
    draw(d, at, fg);
}
void Page::over(Draw &d, Point at, const Chosen &c, D2D1_COLOR_F back, D2D1_COLOR_F letters) {
    if (!layout) return;
    at.y += lead();
    auto boxes = chosen(c);
    if (boxes.empty()) return;
    settle(boxes, at, d.scale);
    for (const Rect &r : boxes) d.dc->FillRectangle(r.d2d(), brush(back));
    Com<ID2D1SolidColorBrush> ink;
    if (FAILED(d.dc->CreateSolidColorBrush(letters, &ink))) return;
    layout->SetDrawingEffect(nullptr, {0, UINT32(words.text.size())});
    inkGeneration = 0; inks.assign(1, 0);
    // The lines in the middle are selected from one side to the other: one box for all of them.
    size_t first = 0, last = boxes.size();
    while (first < last && boxes[first].y == boxes[0].y) first++;
    while (last > first && boxes[last - 1].y == boxes.back().y) last--;
    std::vector<Rect> cuts(boxes.begin(), boxes.begin() + first);
    if (first < last) {
        float l = boxes[first].x, r = l;
        for (size_t i = first; i < last; i++) { l = std::min(l, boxes[i].x); r = std::max(r, boxes[i].x + boxes[i].w); }
        cuts.push_back({l, boxes[first].y, r - l, boxes[last - 1].y + boxes[last - 1].h - boxes[first].y});
    }
    cuts.insert(cuts.end(), boxes.begin() + last, boxes.end());
    Holder::to = d.dc; Holder::plain = ink.Get();
    for (const Rect &r : cuts) {
        d.dc->PushAxisAlignedClip(r.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
        // What is marked keeps its mark on the selection, half as strong, and its rules in the color of the letters.
        for (const Span &s : words.spans) if (!clear(s.bg)) {
            D2D1_COLOR_F mark = vein::color(s.bg);
            mark.a *= 0.5f;
            for (Rect m : rects(s.at, s.length)) {
                m.x += at.x; m.y += at.y;
                d.dc->FillRoundedRectangle(D2D1::RoundedRect(m.d2d(), s.radius, s.radius), brush(mark));
            }
        }
        d.dc->DrawTextLayout({at.x, at.y}, layout.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        drawRules(d, at, VeinColor{}, &letters);
        d.dc->PopAxisAlignedClip();
    }
    Holder::to = nullptr; Holder::plain = nullptr;
}
void Page::color(ID2D1DeviceContext *dc) {
    std::vector<uint32_t> now;
    for (const Span &s : words.spans) now.push_back(argb(s.fg));
    if (now == inks && inkGeneration == gfx().generation) return;
    inks = std::move(now);
    inkGeneration = gfx().generation;
    for (size_t i = 0; i < words.spans.size(); i++) {
        const Span &s = words.spans[i];
        Com<ID2D1SolidColorBrush> b;
        if (inks[i] >> 24) dc->CreateSolidColorBrush(vein::color(s.fg), &b);
        layout->SetDrawingEffect(b.Get(), {s.at, s.length});
    }
}
void Page::drawRules(Draw &d, Point at, VeinColor fg, const D2D1_COLOR_F *all) {
    const auto lines = linesOf(layout.Get());
    auto rule = [&](uint32_t from, uint32_t length, uint32_t kind, bool through, VeinColor ink, float thick, float gap, float size) {
        // The spaces a line breaks at are not underlined.
        while (length && iswspace(words.text[from + length - 1])) length--;
        if (thick <= 0) thick = std::max(size / 14, 0.5f) * (kind == 5 ? 2 : 1);
        if (gap <= 0) gap = size * 0.1f;
        Com<ID2D1StrokeStyle> style;
        if (kind == 3 || kind == 4) {
            const float parts[2] = {kind == 3 ? 0.001f : 3.f, 2.f};
            const auto cap = kind == 3 ? D2D1_CAP_STYLE_ROUND : D2D1_CAP_STYLE_FLAT;
            gfx().d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(cap, cap, cap, D2D1_LINE_JOIN_MITER, 10, D2D1_DASH_STYLE_CUSTOM), parts, 2, &style);
        }
        for (Rect r : rects(from, length)) {
            float base = 0, top = 0;
            for (auto &l : lines) { base = top + l.baseline; if (r.y + r.h / 2 < top + l.height) break; top += l.height; }
            const float y = at.y + (through ? base - size * 0.27f : base + gap + thick / 2);
            auto *b = all ? brush(*all) : brush(ink);
            d.dc->DrawLine({at.x + r.x, y}, {at.x + r.x + r.w, y}, b, thick, style.Get());
            if (kind == 2) d.dc->DrawLine({at.x + r.x, y + 2 * thick}, {at.x + r.x + r.w, y + 2 * thick}, b, thick);
        }
    };
    const Style &y = words.style;
    if (y.under || y.through) {
        // Around the stretches that have rules of their own, and views.
        std::vector<std::pair<uint32_t, uint32_t>> own;
        for (const Span &s : words.spans) if (s.holds || s.under) own.emplace_back(s.at, s.at + s.length);
        std::sort(own.begin(), own.end());
        own.emplace_back(uint32_t(words.text.size()), uint32_t(words.text.size()));
        uint32_t from = 0;
        for (auto [a, b] : own) {
            if (a > from && y.under) rule(from, a - from, y.under, false, clear(y.rule) ? fg : y.rule, y.underWidth * y.scale * shrunk, y.underGap * y.scale * shrunk, words.size * shrunk);
            if (a > from && y.through) rule(from, a - from, y.through, true, clear(y.rule) ? fg : y.rule, 0, 0, words.size * shrunk);
            from = std::max(from, b);
        }
    }
    for (const Span &s : words.spans) {
        if (s.holds) continue;
        const float size = (s.size > 0 ? s.size : words.size) * shrunk;
        const VeinColor ink = !clear(s.rule) ? s.rule : clear(s.fg) ? fg : s.fg;
        if (s.under) rule(s.at, s.length, s.under, false, ink, s.underWidth * shrunk, s.underGap * shrunk, size);
        if (s.through) rule(s.at, s.length, s.through, true, ink, 0, 0, size);
    }
}
void Page::draw(Draw &d, Point at, VeinColor fg) {
    if (!layout) return;
    at.y += lead();
    for (const Span &s : words.spans) if (!clear(s.bg)) for (Rect r : rects(s.at, s.length)) {
        r.x += at.x; r.y += at.y;
        d.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), s.radius, s.radius), brush(s.bg));
    }
    color(d.dc);
    const auto options = words.style.cut >= 3 ? D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT | D2D1_DRAW_TEXT_OPTIONS_CLIP : D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT;
    const Style &y = words.style;
    if (!clear(y.shadow)) {
        Com<ID2D1DeviceContext> dc;
        Com<ID2D1CommandList> list;
        Com<ID2D1SolidColorBrush> black;
        Com<ID2D1Effect> soft;
        if (SUCCEEDED(gfx().d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc)) && SUCCEEDED(dc->CreateCommandList(&list)) && SUCCEEDED(d.dc->CreateEffect(CLSID_D2D1Shadow, &soft))) {
            dc->SetTarget(list.Get());
            dc->CreateSolidColorBrush(D2D1::ColorF(0), &black);
            dc->BeginDraw();
            Holder::to = dc.Get(); Holder::plain = black.Get();
            dc->DrawTextLayout({0, 0}, layout.Get(), black.Get());
            dc->EndDraw();
            dc->SetTarget(nullptr);
            list->Close();
            const D2D1_COLOR_F c = vein::color(y.shadow);
            soft->SetInput(0, list.Get());
            soft->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, std::max(y.blur / 2, 0.f));
            soft->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(c.r, c.g, c.b, c.a));
            d.dc->DrawImage(soft.Get(), D2D1::Point2F(at.x + y.x, at.y + y.y));
        }
    }
    Com<ID2D1SolidColorBrush> ink;
    if (FAILED(d.dc->CreateSolidColorBrush(vein::color(fg), &ink))) return;
    Holder::to = d.dc; Holder::plain = ink.Get();
    d.dc->DrawTextLayout({at.x, at.y}, layout.Get(), ink.Get(), options);
    Holder::to = nullptr; Holder::plain = nullptr;
    drawRules(d, at, fg);
}
}
