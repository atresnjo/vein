// Makes the shape of a symbol from its name.
//
// A name that symbol_names.cpp does not have is put together as SF Symbols' names are: `NAME.circle`, `.square` and `.rectangle`,
// also `.fill`, have NAME small inside of that; `NAME.slash` is crossed out; `NAME.badge.OTHER` has OTHER small in its lower corner,
// `NAME.badge` a dot in the upper one; a letter or a number up to two digits is written: `12.circle.fill`. What is still not found
// loses its last words until something is: `car.side.air.fresh` is a car, and says so once.
#include "symbol.h"
#include <d2d1_1helper.h>

namespace vein::pics {

using Shape = Com<ID2D1Geometry>;
static ID2D1Factory1 *factory() { return gfx().d2dFactory; }
static const float LINE = 75; // how wide the lines of the icons are

static std::unordered_map<std::string_view, std::string_view> table(const Row *rows, size_t n) {
    std::unordered_map<std::string_view, std::string_view> all;
    all.reserve(n);
    for (size_t i = 0; i < n; i++) all.emplace(rows[i].name, rows[i].is);
    return all;
}
static std::string_view lookUp(std::string_view name) {
    static const auto &all = *new auto(table(SYMBOLS, SYMBOL_COUNT));
    auto it = all.find(name);
    return it == all.end() ? std::string_view() : it->second;
}

// ---- Shapes, all on the grid

static Shape moved(const Shape &s, const Matrix &m) {
    Com<ID2D1TransformedGeometry> t;
    return s && SUCCEEDED(factory()->CreateTransformedGeometry(s.Get(), m, &t)) ? Shape(t) : nullptr;
}
static Shape made(const std::function<HRESULT(ID2D1GeometrySink *)> &draw) {
    Com<ID2D1PathGeometry> p;
    Com<ID2D1GeometrySink> s;
    if (FAILED(factory()->CreatePathGeometry(&p)) || FAILED(p->Open(&s)) || FAILED(draw(s.Get())) || FAILED(s->Close())) return nullptr;
    return p;
}
static Shape combined(const Shape &a, const Shape &b, D2D1_COMBINE_MODE how) {
    if (!a || !b) return a;
    auto c = made([&](ID2D1GeometrySink *s) { return a->CombineWithGeometry(b.Get(), how, nullptr, 0.5f, s); });
    return c ? c : a;
}
static Shape without(const Shape &a, const Shape &b) { return combined(a, b, D2D1_COMBINE_MODE_EXCLUDE); }
static Shape both(const Shape &a, const Shape &b) { return combined(a, b, D2D1_COMBINE_MODE_UNION); }
/// Its lines so much wider, all around.
static Shape thicker(const Shape &s, float by) {
    if (!s || by <= 0) return s;
    Com<ID2D1StrokeStyle> round;
    factory()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
    const auto edge = made([&](ID2D1GeometrySink *to) { return s->Widen(by, round.Get(), nullptr, 0.5f, to); });
    return both(s, edge);
}
/// How often its lines are made wider for a weight. There are no thinner ones than the regular one.
static uint32_t stepsOf(uint32_t weight) { return weight < 450 ? 0 : weight < 550 ? 1 : weight < 650 ? 2 : weight < 750 ? 3 : 4; }
static const float STEP = 14;
static Shape disc(float x, float y, float r) {
    Com<ID2D1EllipseGeometry> e;
    factory()->CreateEllipseGeometry(D2D1::Ellipse({x, y}, r, r), &e);
    return e;
}
static D2D1_RECT_F boundsOf(const Shape &s) { D2D1_RECT_F r{}; if (s) s->GetBounds(nullptr, &r); return r.right > r.left ? r : D2D1_RECT_F{}; }
/// `part` of its size around x, y, which is where the middle of the grid goes.
static Matrix within(float part, float x = GRID / 2, float y = GRID / 2) { return D2D1::Matrix3x2F(part, 0, 0, part, x - GRID / 2 * part, y - GRID / 2 * part); }

static Shape pathNamed(std::string_view name) {
    static const auto &all = *new auto(table(SYMBOL_PATHS, SYMBOL_PATH_COUNT));
    auto it = all.find(name);
    return it == all.end() ? nullptr : Shape(svgPath(factory(), it->second));
}

// ---- Signs of fonts

static Com<IDWriteFontFace> face(const wchar_t *family, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL) {
    Com<IDWriteFontCollection> fonts;
    Com<IDWriteFontFamily> one;
    Com<IDWriteFont> font;
    Com<IDWriteFontFace> f;
    UINT32 at = 0;
    BOOL there = FALSE;
    if (FAILED(gfx().dwrite->GetSystemFontCollection(&fonts)) || FAILED(fonts->FindFamilyName(family, &at, &there)) || !there || FAILED(fonts->GetFontFamily(at, &one))
        || FAILED(one->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font))) return nullptr;
    font->CreateFontFace(&f);
    return f;
}
/// The outlines of `text` in a line, `size` high, its base line beginning at 0, 0. Null when the font has not all of it.
static Shape outlines(IDWriteFontFace *f, const std::vector<UINT32> &text, float size, float *wide = nullptr) {
    std::vector<UINT16> glyphs(text.size());
    if (!f || text.empty() || FAILED(f->GetGlyphIndices(text.data(), UINT32(text.size()), glyphs.data()))) return nullptr;
    for (UINT16 g : glyphs) if (!g) return nullptr;
    if (wide) {
        std::vector<DWRITE_GLYPH_METRICS> m(glyphs.size());
        DWRITE_FONT_METRICS all;
        f->GetMetrics(&all);
        *wide = 0;
        if (SUCCEEDED(f->GetDesignGlyphMetrics(glyphs.data(), UINT32(glyphs.size()), m.data()))) for (auto &one : m) *wide += one.advanceWidth * size / all.designUnitsPerEm;
    }
    return made([&](ID2D1GeometrySink *s) { return f->GetGlyphRunOutline(size, glyphs.data(), nullptr, nullptr, UINT32(glyphs.size()), FALSE, FALSE, s); });
}
struct Signs { Com<IDWriteFontFace> face; float size = GRID, middle = 0; };
/// The fonts of Windows' own symbols, the newer one first.
static const std::vector<Signs> &signs() {
    static const auto &all = *[] {
        auto *v = new std::vector<Signs>;
        for (const wchar_t *family : {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}) {
            Signs s;
            if (!(s.face = face(family))) continue;
            // They fill more of their square than the paths do: a circle becomes as large as that of the paths.
            const auto r = boundsOf(outlines(s.face.Get(), {0xE930}, GRID));
            if (const float side = std::max(r.right - r.left, r.bottom - r.top); side > GRID / 2) s.size = GRID * (GRID * 20 / 24) / side;
            DWRITE_FONT_METRICS m;
            s.face->GetMetrics(&m);
            s.middle = (float(m.ascent) - m.descent) / 2 / m.designUnitsPerEm * s.size;
            v->push_back(std::move(s));
        }
        return v;
    }();
    return all;
}
static Shape sign(UINT32 code) {
    for (const Signs &s : signs()) {
        float wide = 0;
        if (auto o = outlines(s.face.Get(), {code}, s.size, &wide)) return moved(o, D2D1::Matrix3x2F::Translation((GRID - wide) / 2, GRID / 2 + s.middle));
    }
    return nullptr;
}
static Shape written(std::string_view text) {
    static const auto &letters = *new Com<IDWriteFontFace>(face(L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD));
    std::vector<UINT32> all;
    const std::wstring w = wide(text);
    for (wchar_t c : w) all.push_back(c);
    const auto o = outlines(letters.Get(), all, GRID);
    const auto r = boundsOf(o);
    if (r.right <= r.left) return nullptr;
    // Letters are all one size, unless they are too wide.
    const float part = std::min(1.f, GRID * 20 / 24 / std::max(r.right - r.left, r.bottom - r.top));
    return moved(o, D2D1::Matrix3x2F(part, 0, 0, part, GRID / 2 - (r.left + r.right) / 2 * part, GRID / 2 - (r.top + r.bottom) / 2 * part));
}

// ---- Names

static bool ends(std::string_view &s, std::string_view with) {
    if (s.size() <= with.size() || s.substr(s.size() - with.size()) != with) return false;
    s.remove_suffix(with.size());
    return true;
}
static std::optional<Symbol> put(std::string_view name, bool parts);
static Shape whole(const Symbol &s) {
    Shape all;
    for (auto &l : s.flat) all = all ? both(all, l.shape) : l.shape;
    return all;
}
static Symbol plain(Shape s) { return {{{s, 0}}, {{s, 0}}, s != nullptr}; }

/// `in` small in the middle of `frame`: cut out of one that is filled, else inside of its line.
static std::optional<Symbol> enclosed(const Shape &frame, const Symbol &in, bool filled, float part) {
    // Its lines stay nearly as wide as the frame's.
    const Shape little = thicker(moved(whole(in), within(part)), LINE * (1 - part) * 0.8f);
    if (!frame || !little) return {};
    Symbol s;
    s.exact = in.exact;
    if (filled) s.flat = {{without(frame, little), 0}}; else s.flat = {{frame, 0}, {little, 0}};
    s.layered = {{frame, 1}, {little, 0}};
    return s;
}
static std::optional<Symbol> made(std::string_view how, bool parts) {
    if (how.empty()) return {};
    if (how[0] == '\'') { auto s = written(how.substr(1)); return s ? std::optional(plain(s)) : std::nullopt; }
    if (how[0] != '=') {
        auto s = how.find(':') != how.npos ? pathNamed(how) : sign(UINT32(strtoul(std::string(how).c_str(), nullptr, 16)));
        return s ? std::optional(plain(s)) : std::nullopt;
    }
    how.remove_prefix(1);
    if (how.size() > 2 && how[how.size() - 2] == '/') {
        const char turn = how.back();
        auto s = put(how.substr(0, how.size() - 2), parts);
        if (!s) return {};
        const Matrix m = turn == 'x' ? D2D1::Matrix3x2F(-1, 0, 0, 1, GRID, 0) : D2D1::Matrix3x2F::Rotation(turn == 'l' ? 90.f : -90.f, {GRID / 2, GRID / 2});
        for (auto *layers : {&s->flat, &s->layered}) for (auto &l : *layers) l.shape = moved(l.shape, m);
        return s;
    }
    if (const size_t at = how.find_first_of("+-"); at != how.npos) {
        auto a = put(how.substr(0, at), false), b = put(how.substr(at + 1), false);
        return a && b ? enclosed(whole(*a), *b, how[at] == '-', 0.5f) : std::nullopt;
    }
    return put(how, parts);
}
static std::optional<Symbol> crossedOut(const Symbol &s) {
    auto band = [](float wide) {
        Com<ID2D1StrokeStyle> round;
        factory()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &round);
        const auto line = made([](ID2D1GeometrySink *to) {
            to->BeginFigure({140, 140}, D2D1_FIGURE_BEGIN_HOLLOW);
            to->AddLine({1060, 1060});
            to->EndFigure(D2D1_FIGURE_END_OPEN);
            return S_OK;
        });
        return line ? made([&](ID2D1GeometrySink *to) { return line->Widen(wide, round.Get(), nullptr, 0.5f, to); }) : nullptr;
    };
    const Shape left = without(whole(s), band(LINE * 3.2f)), line = band(LINE);
    if (!left || !line) return {};
    return Symbol{{{left, 0}, {line, 0}}, {{left, 1}, {line, 0}}, s.exact};
}
static std::optional<Symbol> badged(const Symbol &s, std::string_view badge) {
    if (badge.empty()) {
        const float x = 930, y = 270, r = 170;
        const Shape left = without(whole(s), disc(x, y, r + LINE)), dot = disc(x, y, r);
        return Symbol{{{left, 0}, {dot, 0}}, {{left, 1}, {dot, 0}}, s.exact};
    }
    // Simple marks lie on a disc of their own.
    const float x = 900, y = 900, r = 270;
    const bool mark = badge == "plus" || badge == "minus" || badge == "xmark" || badge == "checkmark" || badge == "questionmark" || badge == "exclamationmark" || badge == "ellipsis";
    const auto other = put(mark ? std::string(badge) + ".circle.fill" : std::string(badge), false);
    if (!other) return {};
    const Shape left = without(whole(s), disc(x, y, r + LINE * 0.8f));
    const Shape on = moved(whole(*other), within(r * 2 / (GRID * 20 / 24), x, y));
    return Symbol{{{left, 0}, {on, 0}}, {{left, 1}, {on, 0}}, s.exact && other->exact};
}
static bool isShort(std::string_view s) {
    if (s.size() == 1) return isalnum(uint8_t(s[0])) != 0;
    return s.size() == 2 && isdigit(uint8_t(s[0])) && isdigit(uint8_t(s[1]));
}
/// `parts`: rather put together than whole from the table, for those in several colors.
static std::optional<Symbol> put(std::string_view name, bool parts) {
    const auto how = lookUp(name);
    if (!how.empty() && !(parts && how[0] != '=')) return made(how, parts);
    std::string_view base = name;
    const bool filled = ends(base, ".fill");
    struct { const char *end, *line, *fill; } static const FRAMES[] = {{".circle", "circle:r", "circle:f"}, {".square", "square:r", "square:f"}, {".app", "square:r", "square:f"}, {".rectangle", "rectangle_landscape:r", "rectangle_landscape:f"}, {".capsule", "capsule:r", "capsule:f"}};
    for (auto &f : FRAMES) {
        std::string_view in = base;
        if (!ends(in, f.end)) continue;
        ends(in, ".crop");
        std::optional<Symbol> inner;
        if (isShort(in)) { std::string up(in); up[0] = char(toupper(uint8_t(up[0]))); if (auto s = written(up)) inner = plain(s); }
        else inner = put(in, false);
        if (!inner && filled) inner = put(std::string(in) + ".fill", false);
        if (!inner) break;
        const bool flat = std::string_view(f.end) == ".capsule" || std::string_view(f.end) == ".rectangle";
        if (auto s = enclosed(pathNamed(filled ? f.fill : f.line), *inner, filled, flat ? 0.5f : 0.6f)) return s;
        break;
    }
    if (std::string_view of = base; ends(of, ".slash")) {
        auto s = filled ? put(std::string(of) + ".fill", false) : std::nullopt;
        if (!s) s = put(of, false);
        if (s) return crossedOut(*s);
    }
    if (const size_t at = name.rfind(".badge"); at != name.npos && at > 0 && (at + 6 == name.size() || name[at + 6] == '.')) {
        std::string_view badge = name.substr(std::min(at + 7, name.size()));
        // `NAME.badge.OTHER.fill` is a filled NAME.
        const bool solid = ends(badge, ".fill") || badge == "fill";
        if (badge == "fill") badge = {};
        auto s = solid ? put(std::string(name.substr(0, at)) + ".fill", false) : std::nullopt;
        if (!s) s = put(name.substr(0, at), false);
        if (s) if (auto b = badged(*s, badge)) return b;
    }
    if (!how.empty()) return made(how, false);
    if (filled) return put(base, parts);
    if (isShort(name)) { if (auto s = written(name)) return plain(s); }
    return {};
}
static std::optional<Symbol> closest(std::string_view name) {
    if (auto s = put(name, false)) {
        // Those of several parts have to be put together from them, where the table has them in one.
        if (auto p = put(name, true); p && p->layered.size() > 1) s->layered = p->layered;
        return s;
    }
    for (std::string_view less = name; ;) {
        const size_t dot = less.rfind('.');
        if (dot == less.npos) return {};
        less = less.substr(0, dot);
        auto s = put(less, false);
        if (!s) continue;
        s->exact = false;
        return s;
    }
}

struct Weighted { std::string name; uint32_t weight; bool operator<(const Weighted &o) const { return weight != o.weight ? weight < o.weight : name < o.name; } };
static std::map<Weighted, std::optional<Symbol>> &kept() {
    static auto &all = *new std::map<Weighted, std::optional<Symbol>>;
    // Shapes are of a factory.
    static ID2D1Factory1 *of;
    if (of != factory()) { all.clear(); of = factory(); }
    return all;
}
const Symbol *symbolOf(std::string_view name, uint32_t weight) {
    if (name.empty()) return nullptr;
    const uint32_t steps = stepsOf(weight);
    auto &all = kept();
    if (auto it = all.find({std::string(name), steps}); it != all.end()) return it->second ? &*it->second : nullptr;
    std::optional<Symbol> s;
    if (steps) {
        if (const Symbol *regular = symbolOf(name, 400)) {
            s = *regular;
            for (auto *layers : {&s->flat, &s->layered}) for (auto &l : *layers) l.shape = thicker(l.shape, STEP * steps);
        }
    } else {
        s = closest(name);
        if (!s || !s->exact) log(s ? "there is no symbol \"%.*s\" on Windows; one close to it stands in" : "there is no symbol \"%.*s\" on Windows", int(name.size()), name.data());
    }
    const auto &now = all[{std::string(name), steps}] = std::move(s);
    return now ? &*now : nullptr;
}
bool hasSymbol(std::string_view name) {
    static auto &known = *new std::map<std::string, bool, std::less<>>;
    if (auto it = known.find(name); it != known.end()) return it->second;
    const auto s = name.empty() ? std::nullopt : put(name, false);
    return known[std::string(name)] = s && s->exact;
}

bool levels(std::string_view name, float value, uint32_t weight, const Symbol *&all, const Symbol *&on) {
    // From one that is off to one that is all on. `first`: what is on also at 0.
    struct { const char *name; std::vector<const char *> steps; bool first; } static const VARY[] = {
        {"wifi", {"wifi_4:r", "wifi_3:r", "wifi_2:r", "wifi_1:r"}, false},
        {"speaker.wave.1", {"speaker_0:r", "speaker_1:r"}, true}, {"speaker.wave.2", {"speaker_0:r", "speaker_1:r", "speaker_2:r"}, true},
        {"speaker.wave.3", {"speaker_0:r", "speaker_1:r", "speaker_2:r"}, true}, {"speaker.wave.1.fill", {"speaker_0:f", "speaker_1:f"}, true},
        {"speaker.wave.2.fill", {"speaker_0:f", "speaker_1:f", "speaker_2:f"}, true}, {"speaker.wave.3.fill", {"speaker_0:f", "speaker_1:f", "speaker_2:f"}, true},
        {"cellularbars", {"cellular_data_5:f", "cellular_data_4:f", "cellular_data_3:f", "cellular_data_2:f", "cellular_data_1:f"}, false},
    };
    const uint32_t steps = stepsOf(weight);
    for (auto &v : VARY) {
        if (name != v.name) continue;
        const int most = int(v.steps.size()) - (v.first ? 1 : 0), n = std::clamp(int(std::ceil(value * most - 0.001f)), 0, most) + (v.first ? 1 : 0);
        auto get = [&](int k) -> const Symbol * {
            if (k <= 0) return nullptr;
            auto &shelf = kept();
            const Weighted key{std::string("=") + v.steps[size_t(k - 1)], steps};
            auto it = shelf.find(key);
            if (it == shelf.end()) it = shelf.emplace(key, plain(thicker(pathNamed(v.steps[size_t(k - 1)]), STEP * steps))).first;
            return it->second ? &*it->second : nullptr;
        };
        all = get(int(v.steps.size()));
        on = get(n);
        return all != nullptr;
    }
    return false;
}

bool readsAlong(std::string_view name) {
    for (const char *one : {"list.bullet", "list.number", "list.dash", "list.star", "checklist", "increase.indent", "decrease.indent", "text.append", "text.insert"}) if (name.substr(0, strlen(one)) == one) return true;
    // `chevron.forward`, but not the `forward` of a player.
    for (const char *one : {".forward", ".backward", ".leading", ".trailing", ".leadinghalf", ".trailinghalf"})
        if (const size_t at = name.find(one), end = at + strlen(one); at != name.npos && (end == name.size() || name[end] == '.')) return true;
    return false;
}
}
