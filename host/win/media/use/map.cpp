// A map: `map` of native/media.blood. Windows has none for programs, so this one draws the square pictures map servers have
// for each zoom, 256 pixels a side in Mercator's projection, and what lies on them. They come from OpenStreetMap, whose rules
// for that are https://operations.osmfoundation.org/policies/tiles/: who made the map is told on it, what was loaded is kept,
// and nothing is loaded that nobody looks at. An app with a server of its own names it in resources/maps.txt, a line each:
//
//     standard=https://tiles.example.com/{z}/{x}/{y}.png
//     standard.by=© Example
//     standard.link=https://example.com/about
//     standard.most=18
//
// The kinds are standard, muted, satellite and hybrid, each also with `.dark` behind (`standard.dark=…`). Satellite pictures
// are free nowhere: without a line of their own the standard map shows. North is always up.
#include "../media.h"
#include "../../access/access.h"
#include "../../motion/motion.h"
#include <winrt/Windows.Devices.Geolocation.h>
#include <winrt/Windows.Foundation.h>
#include <cmath>
#include <map>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")

namespace vein::media {
namespace {
namespace geo = winrt::Windows::Devices::Geolocation;

enum { MAP_USER = 1, MAP_FOLLOW = 2, MAP_ZOOM = 4, MAP_SCROLL = 8, MAP_SCALE = 128 };
constexpr double SIDE = 256, PI = 3.14159265358979323846, AROUND = 40075016.686; // points, and meters around the equator
constexpr float MOST = 20;

// ---- Places: x and y are shares of the world, from the top left

struct Spot { double x = 0.5, y = 0.5; };
Spot spotOf(double lat, double lon) {
    const double s = std::sin(std::clamp(lat, -85.05112878, 85.05112878) * PI / 180);
    return {lon / 360 + 0.5, 0.5 - std::log((1 + s) / (1 - s)) / (4 * PI)};
}
double latOf(double y) { return std::atan(std::sinh(PI * (1 - 2 * y))) * 180 / PI; }
double lonOf(double x) { return (x - std::floor(x)) * 360 - 180; }

// ---- Where the pictures come from

struct Server { std::string address, by, link; int most = 19; bool dark = false, own = false; };
/// What to load for a kind now. `dark` in it: it is a dark map already.
Server serverOf(uint32_t kind, bool dark) {
    static const auto &lines = *new sys::Pairs([] {
        sys::Pairs all;
        const std::string text = sys::readFile(file("maps.txt")).value_or("");
        for (size_t at = 0; at < text.size();) {
            const size_t end = std::min(text.find_first_of("\r\n", at), text.size()), eq = text.find('=', at);
            if (eq < end && text[at] != '#') all.emplace_back(text.substr(at, eq - at), text.substr(eq + 1, end - eq - 1));
            at = end + 1;
        }
        return all;
    }());
    const auto value = [](const std::string &key) { for (auto &[k, v] : lines) if (k == key) return v; return std::string(); };
    static const char *const KINDS[] = {"standard", "muted", "satellite", "hybrid"};
    const std::string name = KINDS[std::min(kind, 3u)];
    std::vector<std::pair<std::string, bool>> tries;
    if (dark) tries.emplace_back(name + ".dark", true);
    tries.emplace_back(name, false);
    for (auto &[key, isDark] : tries) if (Server s; !(s.address = value(key)).empty()) {
        s.by = value(key + ".by");
        s.link = value(key + ".link");
        if (const int most = atoi(value(key + ".most").c_str()); most > 0) s.most = std::min(most, 22);
        s.dark = isDark || kind >= 2; // a picture from above looks the same at night
        s.own = true;
        return s;
    }
    if (kind) {
        if (kind >= 2) notYet("satellite maps without a server for them in resources/maps.txt");
        Server s = serverOf(0, dark);
        s.own = false;
        return s;
    }
    return {"https://tile.openstreetmap.org/{z}/{x}/{y}.png", "© OpenStreetMap contributors", "https://www.openstreetmap.org/copyright"};
}

/// How a picture is changed to fit the look of the app.
enum { AS_IS, DARKER = 1, PALER = 2 };
void recolor(Still &s, uint32_t how) {
    if (!how) return;
    const auto put = [](float v) { return uint8_t(std::clamp(v, 0.f, 255.f) + 0.5f); };
    for (size_t i = 0; i + 3 < s.pixels.size(); i += 4) {
        float b = s.pixels[i], g = s.pixels[i + 1], r = s.pixels[i + 2];
        if (how & DARKER) {
            // Light for dark, with the hues as they were
            const float x = 255 - r, y = 255 - g, z = 255 - b;
            r = -0.574f * x + 1.43f * y + 0.144f * z;
            g = 0.426f * x + 0.43f * y + 0.144f * z;
            b = 0.426f * x + 1.43f * y - 0.856f * z;
            r = 18 + r * 0.85f; g = 18 + g * 0.85f; b = 20 + b * 0.85f;
        }
        if (how & PALER) {
            const float gray = 0.213f * r + 0.715f * g + 0.072f * b;
            r = gray + (r - gray) * 0.3f; g = gray + (g - gray) * 0.3f; b = gray + (b - gray) * 0.3f;
            if (!(how & DARKER)) { r = 255 - (255 - r) * 0.8f; g = 255 - (255 - g) * 0.8f; b = 255 - (255 - b) * 0.8f; }
        }
        s.pixels[i] = put(b); s.pixels[i + 1] = put(g); s.pixels[i + 2] = put(r);
    }
}

class Map;
/// One picture of a map: all maps share them.
struct Tile {
    std::shared_ptr<Still> picture;
    Stop stop;            // while it is on its way
    double used = 0, again = 0;
    int failed = 0;
};
struct Place {
    std::string address; // with its {z}, {x} and {y}
    uint32_t look = 0;
    int z = 0, x = 0, y = 0;
    auto operator<=>(const Place &) const = default;
};
class Store {
public:
    static Store &the() { static auto &one = *new Store; return one; }
    std::vector<Map *> maps;
    /// What there is of it now, or null.
    Still *at(const Place &p) {
        const auto i = tiles.find(p);
        if (i == tiles.end() || !i->second.picture) return nullptr;
        i->second.used = now();
        return i->second.picture.get();
    }
    /// Loads what the maps want, the middle first, a few at a time, and gives up what nobody wants any longer.
    void pump();
private:
    void load(const Place &p, Tile &t);
    std::map<Place, Tile> tiles;
    Timer later = 0;
    bool cleaned = false;
};

// ---- Words

Com<IDWriteTextLayout> words(std::string_view s, float size, bool strong, float room = 240) {
    static std::map<std::pair<float, bool>, Com<IDWriteTextFormat>> formats;
    Com<IDWriteTextLayout> l;
    if (s.empty()) return l;
    size *= textScale();
    auto &f = formats[{size, strong}];
    if (!f && FAILED(gfx().dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr, strong ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                    DWRITE_FONT_STRETCH_NORMAL, size, L"", &f))) return l;
    const std::wstring w = wide(s);
    if (FAILED(gfx().dwrite->CreateTextLayout(w.data(), UINT32(w.size()), f.Get(), room, 1000, &l))) return nullptr;
    DWRITE_TEXT_METRICS m;
    // As wide as its words are, and no wider than there is room.
    if (SUCCEEDED(l->GetMetrics(&m))) l->SetMaxWidth(std::ceil(m.widthIncludingTrailingWhitespace) + 1);
    return l;
}
Size sizeOf(IDWriteTextLayout *l) {
    DWRITE_TEXT_METRICS m{};
    if (l) l->GetMetrics(&m);
    return {std::ceil(m.widthIncludingTrailingWhitespace), std::ceil(m.height)};
}
/// Words on a map, with a rim that lifts them off it.
void onMap(Draw &d, IDWriteTextLayout *l, float x, float y, D2D1_COLOR_F ink, D2D1_COLOR_F rim) {
    if (!l) return;
    rim.a *= 0.75f;
    for (const auto &[dx, dy] : {std::pair{-1.f, 0.f}, {1.f, 0.f}, {0.f, -1.f}, {0.f, 1.f}, {-.7f, -.7f}, {.7f, -.7f}, {-.7f, .7f}, {.7f, .7f}})
        d.dc->DrawTextLayout({x + dx, y + dy}, l, brush(rim));
    d.dc->DrawTextLayout({x, y}, l, brush(ink));
}
bool meet(const Rect &a, const Rect &b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

// ---- Where the user is

/// Tells `there` on the main thread for as long as it lives. It asks nobody: before the app may know the place it looks now
/// and then whether that changed.
class Finder {
public:
    using There = std::function<void(double lat, double lon, double accuracy)>;
    explicit Finder(There there) : inside(std::make_shared<Inside>()) {
        inside->there = std::move(there);
        inside->begin();
        timer = every(3000, [i = inside] { i->begin(); });
    }
    ~Finder() { cancel(timer); inside->end(); }
private:
    struct Inside : std::enable_shared_from_this<Inside> {
        There there;
        geo::Geolocator from{nullptr};
        winrt::event_token moved{};
        void begin() {
            if (from || privacy(L"location") != ALLOW_GRANTED) return;
            try {
                from = geo::Geolocator();
                from.DesiredAccuracy(geo::PositionAccuracy::High);
                from.ReportInterval(1000);
                moved = from.PositionChanged([me = weak_from_this()](auto &&, const geo::PositionChangedEventArgs &e) {
                    try {
                        const auto c = e.Position().Coordinate();
                        const auto at = c.Point().Position();
                        post([me, lat = at.Latitude, lon = at.Longitude, close = c.Accuracy()] { if (auto i = me.lock(); i && i->there) i->there(lat, lon, close); });
                    } catch (const winrt::hresult_error &) {}
                });
            } catch (const winrt::hresult_error &) { from = nullptr; }
        }
        void end() {
            there = nullptr;
            try { if (from) from.PositionChanged(moved); } catch (const winrt::hresult_error &) {}
            from = nullptr;
        }
    };
    std::shared_ptr<Inside> inside;
    Timer timer;
};

// ---- The view

struct Pin {
    uint32_t id;
    Spot at;
    std::string title, detail;
    VeinColor tint;
    Com<IDWriteTextLayout> name, head, more; // under it, and in its callout
};

class Map final : public Node, public access::Speaks {
public:
    Map() { Store::the().maps.push_back(this); }
    ~Map() override { std::erase(Store::the().maps, this); }

    void args(Reader a) override;
    void gone() override { stopFrames(std::exchange(ticket, 0)); cancel(std::exchange(settling, 0)); finder = nullptr; }
    float reach() override { return 0; }
    void draw(Draw &d) override;
    bool press(const Press &p) override;
    uint32_t drags(Point) override { return flags & MAP_SCROLL ? 3 : 0; }
    bool pinch(uint32_t phase, Point between, float wider) override;
    uint32_t cursor(Point p) override { return !held && (onBy(p) || pinAt(p)) ? 1 : 0; }
    bool focusable() override { return flags & (MAP_ZOOM | MAP_SCROLL); }
    bool key(const Key &k) override;
    void axAbout(uint32_t part, access::About &a) override;
    std::vector<access::Piece> axPieces(uint32_t part) override;
    Rect axPlace(uint32_t part) override;
    bool axPress(uint32_t part) override;

    /// What it needs to show where it is, or where it is going, the middle first.
    std::vector<Place> wanted() const;
    void loaded() { redraw(); }

private:
    struct View { Spot c; double z = 1; };
    double worldOf(double z) const { return SIDE * std::exp2(z); }
    double least() const { return std::max(0.0, std::log2(std::max(size.h, 1.f) / SIDE)); }
    View kept(View v) const;
    View fit(double lat, double lon, double latSpan, double lonSpan, double z) const;
    Point toView(Spot s) const;
    Spot toWorld(Point p) const;
    void go(View to, bool animated);
    void move(View to) { at = kept(to); dirty = true; redraw(); }
    void zoomAt(Point p, double by, bool smooth);
    void run();
    bool tick(double ms);
    void byUser() { follows = false; user = true; cancel(std::exchange(settling, 0)); }
    /// The user let go: once all is still the app hears where the map is.
    void settle(uint32_t wait = 0);
    void choose(uint32_t id);
    const Pin *pinAt(Point p) const;
    const Pin *chosen() const { for (auto &p : pins) if (picked && p.id == picked) return &p; return nullptr; }
    Rect boxOf(const Pin &p) const;
    Rect byBox() const;
    bool onBy(Point p) const { return !server.by.empty() && byBox().contains(p); }
    void sized(Size to);
    void look();
    int level() const { return std::clamp(int(std::floor((flying ? to.z : at.z) + std::log2(double(scale)) * 0.5 + 0.3)), 0, server.most); }
    uint32_t looks() const { return (night && !server.dark ? DARKER : 0) | (kind == 1 && !server.own ? PALER : 0); }
    void drawTiles(Draw &d);
    void drawPin(Draw &d, const Pin &p);
    void drawCallout(Draw &d, const Pin &p);
    void drawScale(Draw &d);

    double region[4] = {};
    uint32_t kind = 0, flags = MAP_ZOOM | MAP_SCROLL, picked = 0;
    std::string pinBytes;
    std::vector<Pin> pins; // as they are drawn, the ones in front last
    Server server;
    Com<IDWriteTextLayout> byWords;
    bool night = false, looked = false, dirty = true, pending = false;
    float scale = 1, letters = 1;
    Size size;

    View at, from, to;
    bool flying = false, user = false, follows = false;
    motion::Number way;
    // The user's hand
    bool held = false, dragged = false;
    Point grip, last;
    double lastMs = 0, speedX = 0, speedY = 0; // while it is held
    double vx = 0, vy = 0;                  // on its own
    double goal = -1; // of a zoom on its way, about `grip`
    double ticked = 0;
    Ticket ticket = 0;
    Timer settling = 0;

    std::unique_ptr<Finder> finder;
    std::optional<Spot> me;
    double unsure = 0; // meters around it
};

// The pictures

void Store::load(const Place &p, Tile &t) {
    std::string url = p.address;
    for (const auto &[what, n] : {std::pair<const char *, int>{"{z}", p.z}, {"{x}", p.x}, {"{y}", p.y}})
        if (const size_t i = url.find(what); i != url.npos) url.replace(i, 3, std::to_string(n));
    const std::wstring folder = cacheFolder() + L"\\maps\\" + std::to_wstring(std::hash<std::string>()(p.address)) + L"\\";
    const std::wstring keep = folder + std::to_wstring(p.z) + L"\\" + std::to_wstring(p.x) + L"\\" + std::to_wstring(p.y);
    t.stop = media::load(url, [p](std::shared_ptr<Still> s, const std::string &) {
        Store &all = the();
        const auto i = all.tiles.find(p);
        if (i == all.tiles.end()) return;
        Tile &t = i->second;
        t.stop = nullptr;
        if (s) {
            recolor(*s, p.look);
            t.picture = std::move(s);
            t.used = now();
            t.failed = 0;
            for (Map *m : all.maps) m->loaded();
        } else t.again = now() + 5000 * std::exp2(std::min(t.failed++, 6));
        all.pump();
    }, keep, 14);
}
void Store::pump() {
    if (!std::exchange(cleaned, true)) sys::disk().run([] {
        // What nobody looked at for two months goes.
        const std::function<void(const std::wstring &)> clean = [&](const std::wstring &folder) {
            WIN32_FIND_DATAW f;
            const HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &f);
            if (h == INVALID_HANDLE_VALUE) return;
            FILETIME t;
            GetSystemTimeAsFileTime(&t);
            const auto ticks = [](FILETIME t) { return int64_t(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime); };
            do {
                const std::wstring name = f.cFileName;
                if (name == L"." || name == L".." || f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
                if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { clean(folder + L"\\" + name); RemoveDirectoryW((folder + L"\\" + name).c_str()); }
                else if (ticks(t) - ticks(f.ftLastWriteTime) > int64_t(60) * 86400 * 10000000) DeleteFileW((folder + L"\\" + name).c_str());
            } while (FindNextFileW(h, &f));
            FindClose(h);
        };
        clean(cacheFolder() + L"\\maps");
    });
    std::vector<Place> all;
    for (Map *m : maps) for (auto &p : m->wanted()) all.push_back(std::move(p));
    std::map<Place, bool> needed;
    for (auto &p : all) needed[p] = true;
    int running = 0;
    for (auto &[p, t] : tiles) if (t.stop) { if (needed.count(p)) running++; else std::exchange(t.stop, nullptr)(); }
    const double ms = now();
    double next = 0;
    for (auto &p : all) {
        Tile &t = tiles[p];
        if (t.picture || t.stop) continue;
        if (t.again > ms) { next = next ? std::min(next, t.again) : t.again; continue; }
        if (running < 6) { running++; load(p, t); }
    }
    // Two hundred that nobody shows are kept in memory.
    std::vector<std::pair<double, Place>> idle;
    for (auto &[p, t] : tiles) if (!t.stop && !needed.count(p)) idle.emplace_back(t.used, p);
    if (idle.size() > 200) {
        std::sort(idle.begin(), idle.end());
        for (size_t i = 0; i + 200 < idle.size(); i++) tiles.erase(idle[i].second);
    }
    cancel(std::exchange(later, 0));
    if (next) later = after(uint32_t(next - ms) + 1, [] { the().later = 0; the().pump(); });
}
std::vector<Place> Map::wanted() const {
    std::vector<std::pair<double, Place>> all;
    if (!looked || !window() || size.w <= 0 || size.h <= 0) return {};
    const View &v = flying ? to : at;
    const int z = level(), n = 1 << z;
    const double world = worldOf(v.z), mx = v.c.x * n, my = v.c.y * n, w = size.w / world * n / 2, h = size.h / world * n / 2;
    for (int y = std::max(0, int(std::floor(my - h))); y <= std::min(n - 1, int(std::floor(my + h))); y++)
        for (int x = int(std::floor(mx - w)); x <= int(std::floor(mx + w)); x++)
            all.emplace_back(std::hypot(x + 0.5 - mx, y + 0.5 - my), Place{server.address, looks(), z, ((x % n) + n) % n, y});
    std::sort(all.begin(), all.end());
    std::vector<Place> out;
    for (auto &[away, p] : all) out.push_back(std::move(p));
    return out;
}

// Where it is

Map::View Map::kept(View v) const {
    v.z = std::clamp(v.z, least(), std::max(double(MOST), least()));
    const double half = size.h / worldOf(v.z) / 2;
    v.c.y = half >= 0.5 ? 0.5 : std::clamp(v.c.y, half, 1 - half);
    v.c.x -= std::floor(v.c.x);
    return v;
}
/// The place with all of the region in sight. Without spans the zoom stays.
Map::View Map::fit(double lat, double lon, double latSpan, double lonSpan, double z) const {
    View v{spotOf(lat, lon), z};
    if (latSpan > 0 && lonSpan > 0) {
        const double top = spotOf(lat + latSpan / 2, 0).y, bottom = spotOf(lat - latSpan / 2, 0).y;
        v.c.y = (top + bottom) / 2;
        v.z = std::log2(std::min(size.w / (SIDE * std::min(lonSpan, 360.0) / 360), size.h / (SIDE * std::max(bottom - top, 1e-9))));
    }
    return kept(v);
}
Point Map::toView(Spot s) const {
    const double world = worldOf(at.z);
    double dx = s.x - at.c.x;
    dx -= std::round(dx); // the short way round
    return {float(dx * world + size.w / 2), float((s.y - at.c.y) * world + size.h / 2)};
}
Spot Map::toWorld(Point p) const {
    const double world = worldOf(at.z);
    return {at.c.x + (p.x - size.w / 2) / world, at.c.y + (p.y - size.h / 2) / world};
}
void Map::go(View v, bool animated) {
    v = kept(v);
    goal = -1;
    vx = vy = 0;
    // The short way round the world, too.
    v.c.x += std::round(at.c.x - v.c.x);
    const double world = worldOf(std::min(at.z, v.z));
    const bool away = std::hypot(v.c.x - at.c.x, v.c.y - at.c.y) * world > 4 * std::max(size.w, size.h);
    if (!animated || away || reduceMotion() || size.w <= 0) { flying = false; move(v); return; }
    from = at;
    to = v;
    flying = true;
    way.set(0);
    way.go(1, motion::curve(0.3, 0, 0.1, 1, 0.45));
    dirty = true;
    run();
}
void Map::zoomAt(Point p, double by, bool smooth) {
    byUser();
    if (flying) { flying = false; goal = -1; }
    const double was = goal >= 0 ? goal : at.z;
    goal = std::clamp(was + by, least(), std::max(double(MOST), least()));
    grip = p;
    if (!smooth || reduceMotion()) {
        const Spot s = toWorld(p);
        View v = at;
        v.z = goal;
        const double world = worldOf(v.z);
        v.c = {s.x - (p.x - size.w / 2) / world, s.y - (p.y - size.h / 2) / world};
        goal = -1;
        move(v);
        settle(300);
    } else run();
}
void Map::run() {
    if (ticket) return;
    ticked = now();
    ticket = frames([this](double ms) {
        if (tick(ms)) return true;
        ticket = 0;
        return false;
    });
}
bool Map::tick(double ms) {
    const double secs = std::clamp((ms - ticked) / 1000, 0.0, 0.1);
    ticked = ms;
    if (flying) {
        const double t = way.at(ms), dz = to.z - from.z;
        const bool ends = !way.moves(ms);
        View v = to;
        if (!ends) {
            v.z = from.z + dz * t;
            // So that the place that stays where it is does so all the way.
            const double u = std::abs(dz) < 0.01 ? t : (1 - std::exp2(-dz * t)) / (1 - std::exp2(-dz));
            v.c = {from.c.x + (to.c.x - from.c.x) * u, from.c.y + (to.c.y - from.c.y) * u};
        }
        flying = !ends;
        at = ends ? kept(v) : v;
        if (ends) { dirty = true; if (user) settle(); }
        redraw();
        return flying;
    }
    if (goal >= 0) {
        const Spot s = toWorld(grip);
        const double rest = goal - at.z;
        View v = at;
        const bool ends = std::abs(rest) < 0.005;
        v.z = ends ? goal : at.z + rest * (1 - std::exp(-secs * 14));
        const double world = worldOf(v.z);
        v.c = {s.x - (grip.x - size.w / 2) / world, s.y - (grip.y - size.h / 2) / world};
        if (ends) goal = -1;
        move(v);
        if (ends) settle(150);
        return !ends;
    }
    if (vx || vy) {
        const double world = worldOf(at.z), slows = std::exp(-secs * 4.5);
        View v = at;
        v.c.x -= vx * secs / world;
        v.c.y -= vy * secs / world;
        vx *= slows;
        vy *= slows;
        const bool ends = std::hypot(vx, vy) < 12;
        if (ends) vx = vy = 0;
        move(v);
        if (ends) settle();
        return !ends;
    }
    return false;
}
void Map::settle(uint32_t wait) {
    cancel(std::exchange(settling, 0));
    settling = after(wait, [this] {
        settling = 0;
        if (!user || held || flying || goal >= 0 || vx || vy) return;
        user = false;
        const double world = worldOf(at.z), half = size.h / world / 2;
        Bytes b;
        putDouble(b, latOf(at.c.y));
        putDouble(b, lonOf(at.c.x));
        putDouble(b, latOf(at.c.y - half) - latOf(at.c.y + half));
        putDouble(b, std::min(360.0, size.w / world * 360));
        emit(slot, ON_MAP_MOVE, 0, b);
    });
}

void Map::args(Reader a) {
    a.str();
    double r[4];
    for (double &one : r) one = takeDouble(a);
    const uint32_t k = a.u32(), f = a.u32(), p = a.u32();
    if (k != kind) { kind = k; looked = false; }
    flags = f;
    follows = f & MAP_FOLLOW;
    if (f & (MAP_USER | MAP_FOLLOW)) {
        if (!finder) finder = std::make_unique<Finder>([this](double lat, double lon, double accuracy) {
            me = spotOf(lat, lon);
            unsure = accuracy;
            if (follows && !held && size.w > 0) go(fit(lat, lon, 0, 0, std::max(at.z, 15.0)), true);
            redraw();
        });
        else if (follows && me && !held && size.w > 0) go({*me, at.z}, true);
    } else { finder = nullptr; me.reset(); }
    bool finite = true;
    for (double one : r) finite = finite && std::isfinite(one);
    if (finite && memcmp(r, region, sizeof r)) {
        const bool had = region[0] || region[1] || region[2] || region[3];
        memcpy(region, r, sizeof r);
        if (r[0] || r[1] || r[2] || r[3]) {
            user = false;
            if (size.w > 0 && size.h > 0) go(fit(r[0], r[1], r[2], r[3], at.z), had);
            else pending = true;
        }
    }
    const std::string_view rest = a.at && a.at < a.end ? std::string_view(reinterpret_cast<const char *>(a.at), size_t(a.end - a.at)) : std::string_view();
    if (rest != pinBytes) {
        pinBytes = rest;
        pins.clear();
        for (uint32_t n = a.u32(); n && a.at < a.end; n--) {
            Pin one{};
            one.id = a.u32();
            const double lat = takeDouble(a), lon = takeDouble(a);
            one.at = spotOf(lat, lon);
            one.title = a.str();
            one.detail = a.str();
            one.tint = a.color();
            pins.push_back(std::move(one));
        }
        // What is further south stands in front.
        std::stable_sort(pins.begin(), pins.end(), [](const Pin &a, const Pin &b) { return a.at.y < b.at.y; });
        letters = 0;
    }
    picked = p;
    redraw();
    access::changed(this);
}
/// It is drawn at another size, on its way to one too: what is in the middle stays there.
void Map::sized(Size s) {
    const bool first = size.w <= 0 || size.h <= 0;
    size = s;
    if (size.w <= 0 || size.h <= 0) return;
    if (first) {
        at = pending ? fit(region[0], region[1], region[2], region[3], 11) : kept({spotOf(25, 0), 0});
        pending = false;
    } else at = kept(at);
    if (flying) to = kept(to);
    dirty = true;
}

// How it looks

/// What depends on the kind, the light or dark look and the size of letters.
void Map::look() {
    if (!looked || night != dark()) {
        night = dark();
        server = serverOf(kind, night);
        looked = dirty = true;
        letters = 0;
    }
    if (letters != textScale()) {
        letters = textScale();
        byWords = words(server.by, 10, false, 400);
        for (Pin &p : pins) {
            p.name = words(p.title, 11, true, 140);
            if (p.name) p.name->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            p.head = words(p.title, 13, true);
            p.more = words(p.detail, 12, false);
        }
    }
}
void Map::draw(Draw &d) {
    if (drawn.w != size.w || drawn.h != size.h) sized({drawn.w, drawn.h});
    if (size.w <= 0 || size.h <= 0) return;
    if (scale != d.scale) { scale = d.scale; dirty = true; }
    look();
    // Only what is drawn is loaded.
    if (std::exchange(dirty, false)) post([] { Store::the().pump(); });
    d.dc->PushAxisAlignedClip({0, 0, size.w, size.h}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    drawTiles(d);
    if (me && flags & MAP_USER) {
        const Point p = toView(*me);
        const float r = float(unsure / (AROUND * std::cos(latOf(me->y) * PI / 180)) * worldOf(at.z));
        if (r > 14) d.dc->FillEllipse(D2D1::Ellipse({p.x, p.y}, r, r), brush(D2D1::ColorF(0x0A84FF, 0.15f)));
        d.dc->FillEllipse(D2D1::Ellipse({p.x, p.y + 0.5f}, 11.5f, 11.5f), brush(D2D1::ColorF(0, 0, 0, 0.2f)));
        d.dc->FillEllipse(D2D1::Ellipse({p.x, p.y}, 11, 11), brush(D2D1::ColorF(1, 1, 1)));
        d.dc->FillEllipse(D2D1::Ellipse({p.x, p.y}, 7.5f, 7.5f), brush(D2D1::ColorF(0x0A84FF)));
    }
    const Pin *top = chosen();
    // Names that would lie on others stay away.
    std::vector<Rect> taken;
    const D2D1_COLOR_F ink = night ? D2D1::ColorF(1, 1, 1) : D2D1::ColorF(0.1f, 0.1f, 0.12f), rim = night ? D2D1::ColorF(0.1f, 0.1f, 0.12f) : D2D1::ColorF(1, 1, 1);
    for (auto i = pins.rbegin(); i != pins.rend(); ++i) if (&*i != top && i->name) {
        const Point p = toView(i->at);
        const Size s = sizeOf(i->name.Get());
        const Rect r{std::round(p.x - s.w / 2), std::round(p.y + 2), s.w, s.h};
        if (r.x > size.w || r.x + r.w < 0 || r.y > size.h || r.y + r.h < 0 || std::any_of(taken.begin(), taken.end(), [&](const Rect &o) { return meet(o, r); })) continue;
        taken.push_back(r);
        onMap(d, i->name.Get(), r.x, r.y, ink, rim);
    }
    for (const Pin &p : pins) if (&p != top) drawPin(d, p);
    if (top) { drawPin(d, *top); drawCallout(d, *top); }
    if (flags & MAP_SCALE) drawScale(d);
    if (byWords) {
        const Rect r = byBox();
        d.dc->FillRectangle(r.d2d(), brush(night ? D2D1::ColorF(0.1f, 0.1f, 0.12f, 0.7f) : D2D1::ColorF(1, 1, 1, 0.75f)));
        d.dc->DrawTextLayout({r.x + 5, r.y + 1}, byWords.Get(), brush(ink));
    }
    d.dc->PopAxisAlignedClip();
}
void Map::drawTiles(Draw &d) {
    d.dc->FillRectangle({0, 0, size.w, size.h}, brush(night && !server.dark ? D2D1::ColorF(0x1C1F24) : kind >= 2 && server.own ? D2D1::ColorF(0x10141A) : D2D1::ColorF(0xE8EAED)));
    Store &store = Store::the();
    const double world = worldOf(at.z);
    // On its way from far off there would be very many of the ones it goes to: coarser ones do until it is near.
    int z = level();
    while (z && size.w * size.h / std::pow(world / (1 << z), 2) > 300) z--;
    const int n = 1 << z;
    const double left = at.c.x * world - size.w / 2, top = at.c.y * world - size.h / 2, side = world / n;
    // Edges lie on whole pixels, so that nothing shines through between two.
    const auto even = [&](double v) { return float(std::round(v * d.scale) / d.scale); };
    const auto was = d.dc->GetAntialiasMode();
    d.dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    const auto put = [&](Still *s, D2D1_RECT_F to, D2D1_RECT_F of) {
        if (auto *b = s->on(d.dc)) d.dc->DrawBitmap(b, to, 1, D2D1_INTERPOLATION_MODE_LINEAR, of);
    };
    for (int y = std::max(0, int(std::floor(top / side))); y <= std::min(n - 1, int(std::floor((top + size.h) / side))); y++)
        for (int x = int(std::floor(left / side)); x <= int(std::floor((left + size.w) / side)); x++) {
            const D2D1_RECT_F r{even(x * side - left), even(y * side - top), even((x + 1) * side - left), even((y + 1) * side - top)};
            const int wx = ((x % n) + n) % n;
            if (Still *s = store.at({server.address, looks(), z, wx, y})) { put(s, r, {0, 0, float(s->w), float(s->h)}); continue; }
            // Until it is there: a part of a coarser one, and finer ones on that.
            for (int up = 1; up <= std::min(z, 6); up++) if (Still *s = store.at({server.address, looks(), z - up, wx >> up, y >> up})) {
                const int parts = 1 << up;
                const float w = float(s->w) / float(parts), h = float(s->h) / float(parts), px = float(wx & (parts - 1)) * w, py = float(y & (parts - 1)) * h;
                put(s, r, {px, py, px + w, py + h});
                break;
            }
            for (int i = 0; i < 4; i++) if (Still *s = store.at({server.address, looks(), z + 1, wx * 2 + (i & 1), y * 2 + (i >> 1)})) {
                const float mx = even((x + 0.5) * side - left), my = even((y + 0.5) * side - top);
                put(s, {i & 1 ? mx : r.left, i >> 1 ? my : r.top, i & 1 ? r.right : mx, i >> 1 ? r.bottom : my}, {0, 0, float(s->w), float(s->h)});
            }
        }
    d.dc->SetAntialiasMode(was);
}
/// A round head on a point, larger when it is chosen.
Rect Map::boxOf(const Pin &p) const {
    const Point q = toView(p.at);
    const float r = picked && p.id == picked ? 19.f : 13.f;
    return {q.x - r, q.y - r * 2.45f, r * 2, r * 2.45f};
}
void Map::drawPin(Draw &d, const Pin &p) {
    const Rect b = boxOf(p);
    if (b.x > size.w || b.x + b.w < 0 || b.y > size.h || b.y + b.h < 0) return;
    const float r = b.w / 2, cx = b.x + r, cy = b.y + r;
    const D2D1_COLOR_F tint = clear(p.tint) ? D2D1::ColorF(night ? 0xFF453A : 0xFF3B30) : color(p.tint);
    Com<ID2D1PathGeometry> shape;
    Com<ID2D1GeometrySink> to;
    if (FAILED(gfx().d2dFactory->CreatePathGeometry(&shape)) || FAILED(shape->Open(&to))) return;
    const float lean = r * std::sin(0.6f), down = r * std::cos(0.6f);
    to->BeginFigure({cx, b.y + b.h}, D2D1_FIGURE_BEGIN_FILLED);
    to->AddLine({cx - lean, cy + down});
    to->AddArc(D2D1::ArcSegment({cx + lean, cy + down}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
    to->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(to->Close())) return;
    d.dc->DrawGeometry(shape.Get(), brush(D2D1::ColorF(0, 0, 0, 0.18f)), 2);
    d.dc->FillGeometry(shape.Get(), brush(tint));
    d.dc->FillEllipse(D2D1::Ellipse({cx, cy}, r * 0.38f, r * 0.38f), brush(D2D1::ColorF(1, 1, 1)));
}
void Map::drawCallout(Draw &d, const Pin &p) {
    if (!p.head) return;
    const Size a = sizeOf(p.head.Get()), b = sizeOf(p.more.Get());
    const Rect pin = boxOf(p);
    Rect r{0, 0, std::max(a.w, b.w) + 24, a.h + b.h + 16};
    // Over it, and in sight as long as the pin is.
    const float least = std::min(4.f, pin.x), most = std::max({size.w - 4 - r.w, pin.x + pin.w - r.w, least});
    r.x = std::round(std::clamp(pin.x + pin.w / 2 - r.w / 2, least, most));
    r.y = std::round(pin.y - r.h - 6 < 4 && pin.y + pin.h + 6 + r.h < size.h ? pin.y + pin.h + 6 : pin.y - r.h - 6);
    const auto box = D2D1::RoundedRect(r.d2d(), 8, 8);
    d.dc->DrawRoundedRectangle(box, brush(D2D1::ColorF(0, 0, 0, 0.18f)), 2);
    d.dc->FillRoundedRectangle(box, brush(night ? D2D1::ColorF(0x2C2C2E) : D2D1::ColorF(1, 1, 1)));
    const D2D1_COLOR_F ink = night ? D2D1::ColorF(1, 1, 1) : D2D1::ColorF(0.1f, 0.1f, 0.12f);
    d.dc->DrawTextLayout({r.x + 12, r.y + 8}, p.head.Get(), brush(ink));
    if (p.more) d.dc->DrawTextLayout({r.x + 12, r.y + 8 + a.h}, p.more.Get(), brush(D2D1_COLOR_F{ink.r, ink.g, ink.b, 0.65f}));
}
Rect Map::byBox() const {
    const Size s = sizeOf(byWords.Get());
    return {size.w - s.w - 10, size.h - s.h - 2, s.w + 10, s.h + 2};
}
void Map::drawScale(Draw &d) {
    static const bool miles = [] {
        DWORD v = 0;
        return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE | LOCALE_RETURN_NUMBER, reinterpret_cast<wchar_t *>(&v), sizeof v / sizeof(wchar_t)) && v == 1;
    }();
    const double meters = AROUND * std::cos(latOf(at.c.y) * PI / 180) / worldOf(at.z); // in a point
    double unit = miles ? 0.3048 : 1;
    const char *name = miles ? "ft" : "m";
    if (meters * 100 >= (miles ? 1609.344 : 1000)) { unit = miles ? 1609.344 : 1000; name = miles ? "mi" : "km"; }
    // The longest of 1, 2, 5, 10, 20 … that fits in a hundred points
    const double room = meters * 100 / unit, ten = std::pow(10, std::floor(std::log10(std::max(room, 1e-6))));
    const double n = room / ten >= 5 ? 5 * ten : room / ten >= 2 ? 2 * ten : ten;
    char text[32];
    snprintf(text, sizeof text, "%g %s", n, name);
    const float w = float(n * unit / meters), y = size.h - 12;
    const D2D1_COLOR_F ink = night ? D2D1::ColorF(1, 1, 1) : D2D1::ColorF(0.1f, 0.1f, 0.12f), rim = night ? D2D1::ColorF(0.1f, 0.1f, 0.12f) : D2D1::ColorF(1, 1, 1);
    for (const auto &[c, by] : {std::pair{rim, 1.5f}, {ink, 0.f}}) {
        auto *b = brush(c);
        d.dc->FillRectangle({12 - by, y - 1 - by, 12 + w + by, y + 1 + by}, b);
        d.dc->FillRectangle({12 - by, y - 5 - by, 14 + by, y + 1 + by}, b);
        d.dc->FillRectangle({10 + w - by, y - 5 - by, 12 + w + by, y + 1 + by}, b);
    }
    const auto l = words(text, 10, true);
    onMap(d, l.Get(), 17, y - 5 - sizeOf(l.Get()).h, ink, rim);
}

// What the user does

const Pin *Map::pinAt(Point p) const {
    if (const Pin *top = chosen(); top && boxOf(*top).contains(p)) return top;
    for (auto i = pins.rbegin(); i != pins.rend(); ++i) {
        Rect r = boxOf(*i);
        r = {r.x - 3, r.y - 3, r.w + 6, r.h + 6};
        if (r.contains(p)) return &*i;
    }
    return nullptr;
}
void Map::choose(uint32_t id) {
    if (id == picked) return;
    picked = id;
    redraw();
    access::changed(this);
    emit(slot, ON_MAP_PICK, float(id));
}
bool Map::press(const Press &p) {
    switch (p.phase) {
        case P_DOWN:
            if (p.button) return false;
            held = true;
            dragged = false;
            grip = last = p.at;
            lastMs = now();
            // A hand on it stops it.
            if (vx || vy || goal >= 0 || (flying && user)) { vx = vy = 0; goal = -1; flying = false; dragged = true; dirty = true; }
            return true;
        case P_MOVE: {
            if (!held || !(flags & MAP_SCROLL)) return held;
            if (!dragged && std::hypot(p.at.x - grip.x, p.at.y - grip.y) < 4) return true;
            const double ms = now(), secs = std::max((ms - lastMs) / 1000, 0.001), world = worldOf(at.z);
            if (!dragged) { dragged = true; last = p.at; }
            byUser();
            flying = false;
            const float dx = p.at.x - last.x, dy = p.at.y - last.y;
            const double share = std::min(1.0, secs * 20);
            // The speed it leaves the hand with, of the last twentieth of a second
            speedX += (dx / secs - speedX) * share;
            speedY += (dy / secs - speedY) * share;
            last = p.at;
            lastMs = ms;
            View v = at;
            v.c.x -= dx / world;
            v.c.y -= dy / world;
            move(v);
            return true;
        }
        case P_UP: case P_CANCEL: {
            if (!std::exchange(held, false)) return false;
            const double rested = now() - lastMs, sx = std::exchange(speedX, 0), sy = std::exchange(speedY, 0);
            if (dragged) {
                if (p.phase == P_UP && rested < 60 && std::hypot(sx, sy) > 80 && !reduceMotion()) { vx = sx; vy = sy; run(); }
                else settle();
                return true;
            }
            if (p.phase == P_CANCEL) return true;
            if (onBy(p.at)) { if (!server.link.empty()) openOutside(wide(server.link)); return true; }
            if (p.clicks == 2 && flags & MAP_ZOOM && !pinAt(p.at)) { zoomAt(p.at, 1, true); return true; }
            const Pin *on = pinAt(p.at);
            choose(on ? on->id : 0);
            return true;
        }
        case P_WHEEL:
            if (!(flags & MAP_ZOOM) || !p.wheel[1]) return false;
            // A notch is half of a zoom; a touchpad sends small parts of one, and those need no smoothing.
            zoomAt(p.at, p.wheel[1] / 240.0, std::abs(p.wheel[1]) >= 60);
            return true;
    }
    return false;
}
bool Map::pinch(uint32_t phase, Point p, float wider) {
    if (!phase) return flags & MAP_ZOOM;
    byUser();
    flying = false;
    vx = vy = 0;
    goal = -1;
    if (phase == P_DOWN) last = p;
    if (phase == P_MOVE && wider > 0) {
        // What was between the fingers stays there.
        const Spot s = toWorld(flags & MAP_SCROLL ? last : p);
        View v = at;
        v.z = kept({at.c, at.z + std::log2(double(wider))}).z;
        const double world = worldOf(v.z);
        v.c = {s.x - (p.x - size.w / 2) / world, s.y - (p.y - size.h / 2) / world};
        last = p;
        move(v);
    }
    if (phase & (P_UP | P_CANCEL)) settle();
    return true;
}
bool Map::key(const Key &k) {
    if (!k.down || k.mods & (M_CTRL | M_ALT | M_WIN)) return false;
    const Point middle{size.w / 2, size.h / 2};
    const float step = k.mods & M_SHIFT ? 1 : 0.25f;
    float dx = 0, dy = 0;
    switch (k.vk) {
        case VK_LEFT: dx = -step; break;
        case VK_RIGHT: dx = step; break;
        case VK_UP: dy = -step; break;
        case VK_DOWN: dy = step; break;
        case VK_OEM_PLUS: case VK_ADD: if (!(flags & MAP_ZOOM)) return false; zoomAt(middle, 1, true); return true;
        case VK_OEM_MINUS: case VK_SUBTRACT: if (!(flags & MAP_ZOOM)) return false; zoomAt(middle, -1, true); return true;
        case VK_ESCAPE: if (!picked) return false; choose(0); return true;
        default: return false;
    }
    if (!(flags & MAP_SCROLL)) return false;
    View v = flying ? to : at;
    const double world = worldOf(v.z);
    v.c.x += dx * size.w / world;
    v.c.y += dy * size.h / world;
    byUser();
    go(v, true);
    if (!flying) settle(300);
    return true;
}

// For who does not see it: a marker each, and who made the map

void Map::axAbout(uint32_t part, access::About &a) {
    if (!part) { a.role = access::R_GROUP; return; }
    if (part > pins.size()) { a.role = access::R_LINK; a.name = server.by; a.presses = true; return; }
    const Pin &p = pins[part - 1];
    a.role = access::R_BUTTON;
    a.name = p.title;
    a.more = p.detail;
    a.selected = picked && p.id == picked;
    a.presses = true;
}
std::vector<access::Piece> Map::axPieces(uint32_t part) {
    std::vector<access::Piece> all;
    if (part) return all;
    for (uint32_t i = 0; i < pins.size(); i++) all.push_back({i + 1});
    if (byWords) all.push_back({uint32_t(pins.size()) + 1});
    return all;
}
Rect Map::axPlace(uint32_t part) { return !part ? Rect{0, 0, size.w, size.h} : part > pins.size() ? byBox() : boxOf(pins[part - 1]); }
bool Map::axPress(uint32_t part) {
    if (!part) return false;
    if (part > pins.size()) return !server.link.empty() && !openOutside(wide(server.link));
    choose(pins[part - 1].id);
    return true;
}

VEIN_LOAD {
    onNative("map", [] { return new Map; }, [](Reader, float w) { return Size{w, 280}; });
}

}
}
