// What Blood says of an editor's text, and where its places are. How it is drawn is ink.cpp.
#include "sheet.h"
#include <algorithm>
#include <cmath>

namespace vein::code {

enum : uint32_t { ROW_FOLDS = 2, ROW_FOLDED = 4, ROW_DOTS = 8 };
static constexpr size_t FRAME_BYTES = 88;

/// A list of `n` things of the wire, or none when there are not that many.
template <class T> static std::vector<T> list(Reader &r) {
    const size_t n = r.u32();
    std::vector<T> all;
    if (!r.at || r.at > r.end || n > size_t(r.end - r.at) / sizeof(T)) { r.at = r.end; return all; }
    all.resize(n);
    if (n) memcpy(all.data(), r.at, n * sizeof(T));
    r.at += n * sizeof(T);
    return all;
}

// ---- What comes

void Sheet::take(Reader r) {
    if (!r.has() || size_t(r.end - r.at) < FRAME_BYTES) return;
    args.assign((const char *)r.at, size_t(r.end - r.at));
    Frame f;
    static_assert(sizeof(Frame) == FRAME_BYTES);
    memcpy(&f, r.at, sizeof f);
    if (f.anchor != now.anchor || f.head != now.head || f.marked != now.marked || f.markedTo != now.markedTo || f.rev != now.rev) stirred = true;
    // Another editor in the same place: what Blood was told, it forgot.
    if (f.flags & IS_FRESH && !(now.flags & IS_FRESH)) { told.reset(); sized = true; }
    now = f;
    pending = true;
    asked = false;
}
void Sheet::mirror(Reader r) {
    const uint32_t wanted = r.u32();
    if (r.flag()) {
        if (wanted == rev && got) return;
        text.put(std::string(r.data()));
        rev = wanted;
        got = stirred = true;
        lost = false;
        return;
    }
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) {
        const uint32_t piece = r.u32(), at = r.u32(), gone = r.u32();
        if (r.at + 4 > r.end) break;
        const std::string_view with = r.str();
        if (!r.at || r.at > r.end + 3) break;
        if (piece <= rev) continue;
        if (piece != rev + 1 || uint64_t(at) + gone > text.size()) break;
        text.replace(at, gone, with);
        rev = piece;
        stirred = true;
    }
    lost = rev != wanted;
}
void Sheet::look(Reader r) {
    const std::string name(r.str());
    const float size = r.f32();
    for (VeinColor &c : colors) c = r.color();
    if (faces && size == fontSize && name == font) return;
    font = name;
    fontSize = size;
    sized = true;
    make();
}
void Sheet::more(Reader r) {
    std::string bytes = r.has() && r.at < r.end ? std::string((const char *)r.at, size_t(r.end - r.at)) : std::string();
    if (bytes == named) return;
    named = std::move(bytes);
    if (faces) make();
}
uint32_t Sheet::turn() const { uint32_t t = 0; if (named.size() >= 4) memcpy(&t, named.data(), 4); return t; }
void Sheet::make() {
    std::vector<Face> all{faceOf(font, fontSize)};
    if (!named.empty()) {
        Reader r{(const uint8_t *)named.data(), (const uint8_t *)named.data() + named.size()};
        r.u32();
        while (r.at < r.end && all.size() < 256) {
            const std::string_view name = r.str();
            const float size = r.f32();
            all.push_back(faceOf(name.empty() ? std::string_view(font) : name, size));
        }
    }
    measured = !named.empty();
    faces = std::make_shared<const std::vector<Face>>(std::move(all));
    numbers.clear();
    notes[0] = notes[1] = nullptr;
    stale = true;
    pending = !args.empty();
}
bool Sheet::settle() {
    if (pending && faces) build();
    return std::exchange(stirred, false);
}
void Sheet::build() {
    pending = false;
    Reader r{(const uint8_t *)args.data() + FRAME_BYTES, (const uint8_t *)args.data() + args.size()};
    const std::wstring words[] = {wide(r.str()), wide(r.str())};
    if (words[0] != hint) { hint = words[0]; notes[0] = nullptr; }
    if (words[1] != rest) { rest = words[1]; notes[1] = nullptr; }
    under = r.f32();
    rulers = list<float>(r);
    own = list<VeinColor>(r);
    carets = list<uint32_t>(r);
    strip = list<Strip>(r);
    if (tab != now.tab || rowHigh != now.row) { tab = now.tab; rowHigh = now.row; stale = true; notes[0] = notes[1] = nullptr; }
    if (stale) laid.clear();
    stale = false;

    // Letters that stay as they were are not set again, wherever their row went.
    std::unordered_map<std::string, std::shared_ptr<Laid>> used;
    rows.clear();
    uint32_t n = r.u32();
    double y = r.u32();
    y += r.f32();
    for (; n && r.at < r.end; n--) {
        Row w;
        w.row = r.u32(); w.line = r.u32(); w.at = r.u32();
        const uint32_t size = r.u32();
        w.number = r.u32();
        if (size < 4 || r.at > r.end || size - 4 > size_t(r.end - r.at)) break;
        Reader b{r.at, r.at + (size - 4)};
        r.at = b.end;
        w.flags = b.u32(); w.x = b.f32(); w.high = b.f32(); w.guides = b.u32(); w.behind = b.u32();
        w.bars = list<uint32_t>(b);
        w.length = b.u32();
        const std::string_view shown = b.data();
        w.inserts = list<Insert>(b);
        const std::vector<Run> runs = list<Run>(b);
        w.boxes = list<Box>(b);
        const float x = now.width > 0 && shown.find('\t') != shown.npos ? w.x : 0;
        std::string key((const char *)&x, sizeof x);
        key.append(shown).push_back(0);
        key.append((const char *)runs.data(), runs.size() * sizeof(Run));
        auto &l = used[key];
        if (!l) {
            const auto old = laid.find(key);
            l = old != laid.end() ? old->second : std::make_shared<Laid>(shown, runs, faces, tab, x);
        }
        w.laid = l;
        w.base = std::round((w.high - l->ascent - l->descent) / 2 + l->ascent);
        w.y = y;
        y += w.high;
        rows.push_back(std::move(w));
    }
    laid = std::move(used);
    from = rows.empty() ? 0 : rows.front().y;
    to = rows.empty() ? 0 : y;
}
std::optional<Far> Sheet::wants() {
    if (now.turn == turned || view.w <= 0 || view.h <= 0 || waits()) return {};
    turned = now.turn;
    Far p = scroll;
    const double x = now.gutter + now.pad + now.x, y = double(now.pad) + now.y;
    if (now.how == 3) p = {now.x, now.y};
    else {
        const double room = face()->space() * 3;
        if (now.x - room < p.x) p.x = now.x < view.w / 2 ? 0 : now.x - room;
        else if (x + room > p.x + view.w) p.x = x + room - view.w;
        if (now.how == 1) p.y = y - (view.h - now.tall) / 2;
        else if (now.how == 2) p.y = y;
        else if (y - now.around < p.y) p.y = y - now.around;
        else if (y + now.tall + now.around > p.y + view.h) p.y = y + now.tall + now.around - view.h;
    }
    p = held(p);
    if (p.x == scroll.x && p.y == scroll.y) return {};
    return p;
}

// ---- Where things are

const Row *Sheet::rowOf(uint32_t place) const {
    const auto i = std::upper_bound(rows.begin(), rows.end(), place, [](uint32_t at, const Row &r) { return at < r.at; });
    if (i == rows.begin()) return nullptr;
    const Row &r = *(i - 1);
    return place <= r.at + r.length ? &r : nullptr;
}
std::optional<Rect> Sheet::caret(uint32_t at) {
    const Row *r = rowOf(at);
    if (!r) return {};
    return Rect{leftOf(*r) + r->xOf(at - r->at), topOf(*r), 1, r->high};
}
std::vector<Rect> Sheet::boxes(uint32_t at, uint32_t to) {
    std::vector<Rect> all;
    for (const Row &r : rows) {
        if (r.at > to) break;
        if (r.at + r.length < at || (r.at == to && to > at)) continue;
        const float a = r.xOf(at > r.at ? at - r.at : 0);
        const float z = to > r.at + r.length ? std::max(r.laid->end + face()->space(), a) : r.xOf(to - r.at);
        all.push_back({leftOf(r) + std::min(a, z), topOf(r), std::abs(z - a), r.high});
    }
    return all;
}
std::optional<Rect> Sheet::dots(const Row &r) const {
    if (!(r.flags & ROW_DOTS)) return {};
    return Rect{leftOf(r) + r.laid->end + 6, topOf(r) + (r.high - now.row * 0.6f) / 2, 24, now.row * 0.6f};
}
Placed Sheet::place(Point p, bool parts) {
    if (rows.empty()) return {};
    const double y = p.y + scroll.y - now.pad;
    // Above the first row is its start, and below the last one its end.
    if (y < 0 && !rows.front().row) return {rows.front().at};
    auto i = std::upper_bound(rows.begin(), rows.end(), y, [](double at, const Row &r) { return at < r.y; });
    const Row &r = i == rows.begin() ? *i : *(i - 1);
    if (parts && now.gutter > 0 && p.x < now.gutter) {
        const bool folds = now.flags & HAS_FOLDS && p.x >= now.gutter - 16 && r.flags & (ROW_FOLDS | ROW_FOLDED);
        return {r.at, false, folds ? ON_FOLDS : ON_NUMBERS};
    }
    if (const auto d = dots(r); parts && d && p.x >= d->x - 3 && p.x < d->x + d->w + 3 && p.y >= d->y - 3 && p.y < d->y + d->h + 3) return {r.at, false, ON_FOLDS};
    if (y >= r.y + r.high && r.at + r.length == text.size()) return {r.at + r.length};
    const float x = p.x - leftOf(r);
    return {r.at + r.place(r.laid->byte(r.laid->hit(x))), y >= r.y && y < r.y + r.high && x >= 0 && x < r.laid->end};
}
}
