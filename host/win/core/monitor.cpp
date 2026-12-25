// The performance monitor: what frames cost while the app runs. All that measures runs only while it is on.
//
// A frame is a turn of the frame clock in which a window drew something new. Its cost is what the main thread worked since the
// turn before. The panel is one of the host's own over the window in front, and is not counted itself.
#include "core.h"
#include "../access/access.h"
#include <array>
#include <dwmapi.h>
#include <psapi.h>
#pragma comment(lib, "dwmapi.lib")

namespace vein {

enum { OFF, HIDDEN, PILL, PANEL };
static const uint32_t FRAMES = 120, ON_MONITOR = 6950;
/// The first frames and rounds fill caches, and are not counted.
static const int WARM = 4;

namespace {
/// The last numbers, the oldest first.
struct Numbers {
    uint32_t count = 0, next = 0;
    std::array<double, FRAMES> v{};
    void add(double n) { v[next] = n; next = (next + 1) % FRAMES; count = std::min(count + 1, FRAMES); }
    double at(uint32_t i) const { return v[(next + FRAMES - count + i) % FRAMES]; }
    double mean() const { double all = 0; for (uint32_t i = 0; i < count; i++) all += at(i); return count ? all / count : 0; }
};
/// Milliseconds.
struct Spread { double mean = 0, p50 = 0, p95 = 0, most = 0; };
Spread spread(const Numbers &r) {
    if (!r.count) return {};
    std::vector<double> v;
    for (uint32_t i = 0; i < r.count; i++) v.push_back(r.at(i));
    std::sort(v.begin(), v.end());
    return {r.mean(), v[(r.count - 1) / 2], v[size_t(std::ceil(r.count * 0.95)) - 1], v.back()};
}
/// `fps`, `most`, `hz`: frames shown in the last second, those the main thread could keep up with, refreshes; 0 unknown.
/// `dropped`, `cpu`: shares, of the frames those longer than a refresh, and of one core, -1 unknown. `rounds`, `bytes`: of
/// Vein in the last second, and of operations in one. `tick`, `gap`: between turns of the clock, and between shown frames.
/// `main`, `own`: a frame's work on the main thread, and Vein's part of it. `blood`, `apply`: of one round.
struct Readings {
    double fps = 0, most = 0, hz = 0, dropped = 0, cpu = -1, rounds = 0, bytes = 0;
    uint64_t memory = 0;
    size_t views = 0;
    Spread tick, gap, main, own, blood, apply;
    std::vector<double> frames; // the last frames' work, the newest last
};
}

static struct {
    uint32_t mode = OFF;
    std::vector<uint32_t> hearing;
    Ticket ticket = 0;
    Timer timer = 0;
    // Milliseconds. `since`: at work since, 0 while it waits.
    double since = 0, worked = 0, own = 0, last = 0, hz = 0, cpu = 0, cpuAt = 0, share = -1;
    bool drew = false;
    int coldFrames = 0, coldRounds = 0;
    uint32_t beats = 0;
    Numbers frameAt, frame, frameOwn, ticks, roundAt, blood, apply, sizes;
} meter;

// ---- Measuring

Working::Working(bool loop) {
    if (meter.mode == OFF) return;
    // A loop inside of another call (a dialog, the frame dragged by hand) waited most of the time until now.
    if (meter.since && !loop) return;
    meter.since = now();
    mine = true;
}
Working::~Working() {
    if (!mine || !meter.since) return;
    meter.worked += now() - meter.since;
    meter.since = 0;
}
static double cpuTime() {
    FILETIME made, ended, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) return 0;
    auto ms = [](FILETIME f) { return double(uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 1e4; };
    return ms(kernel) + ms(user);
}
/// What the Task Manager shows as an app's memory.
static uint64_t footprint() {
    PROCESS_MEMORY_COUNTERS_EX2 m{};
    m.cb = sizeof m;
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&m), sizeof m)) return m.PrivateWorkingSetSize;
    PROCESS_MEMORY_COUNTERS_EX old{};
    old.cb = sizeof old;
    return GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&old), sizeof old) ? old.PrivateUsage : 0;
}
static double refreshes() {
    DWM_TIMING_INFO t{};
    t.cbSize = sizeof t;
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &t)) && t.rateRefresh.uiNumerator && t.rateRefresh.uiDenominator) return double(t.rateRefresh.uiNumerator) / t.rateRefresh.uiDenominator;
    return 0;
}
static bool turned(double) {
    const double t = now();
    // A longer pause is no late turn.
    if (meter.last && t - meter.last < 100) meter.ticks.add(t - meter.last);
    const double cost = meter.worked + (meter.since ? t - meter.since : 0), own = std::exchange(meter.own, 0);
    meter.last = t;
    meter.worked = 0;
    if (meter.since) meter.since = t;
    if (!std::exchange(meter.drew, false)) return true;
    if (meter.coldFrames > 0) { meter.coldFrames--; return true; }
    meter.frameAt.add(t);
    meter.frame.add(cost);
    meter.frameOwn.add(own);
    return true;
}
static void heard(std::string_view, uint64_t blood, uint64_t apply, uint64_t bytes) {
    if (meter.mode == OFF) return;
    meter.own += double(blood + apply) / 1e6;
    if (!bytes) return;
    if (meter.coldRounds > 0) { meter.coldRounds--; return; }
    meter.roundAt.add(now());
    meter.blood.add(double(blood) / 1e6);
    meter.apply.add(double(apply) / 1e6);
    meter.sizes.add(double(bytes));
}
static Readings reading() {
    Readings r;
    const double t = now(), refresh = 1000 / (meter.hz > 0 ? meter.hz : 60);
    double first = 0;
    uint32_t shown = 0, late = 0;
    Numbers gaps;
    for (uint32_t i = 0; i < meter.frameAt.count; i++) {
        const double at = meter.frameAt.at(i), cost = meter.frame.at(i);
        if (t - at <= 1000 && !shown++) first = at;
        if (cost > refresh) late++;
        if (i) gaps.add(at - meter.frameAt.at(i - 1));
        r.frames.push_back(cost);
    }
    for (uint32_t i = 0; i < meter.roundAt.count; i++) if (t - meter.roundAt.at(i) <= 1000) r.rounds++;
    r.main = spread(meter.frame);
    // Over the time from the first to now, so that an app that came to rest reads low.
    r.fps = shown > 1 && t > first ? (shown - 1) * 1000 / (t - first) : 0;
    r.hz = meter.hz;
    r.most = r.main.mean > 0 ? 1000 / r.main.mean : 0;
    if (r.hz > 0) r.most = std::min(r.most, r.hz);
    r.dropped = meter.frame.count ? double(late) / meter.frame.count : 0;
    r.cpu = meter.share;
    r.bytes = meter.sizes.mean();
    r.memory = footprint();
    r.views = nodeCount();
    r.tick = spread(meter.ticks); r.gap = spread(gaps); r.own = spread(meter.frameOwn); r.blood = spread(meter.blood); r.apply = spread(meter.apply);
    return r;
}

// ---- The panel, at the top right of the window in front

static std::wstring as(const wchar_t *format, double n) { wchar_t s[32]; swprintf_s(s, format, n); return s; }
static void setMonitor(uint32_t wanted);

namespace {
class Face final : public Node, public access::Speaks {
public:
    Readings r;
    bool pill = false;
    Com<IDWriteTextLayout> text;

    Face() { corners[0] = corners[1] = corners[2] = corners[3] = 8; smooth = false; }
    static double refresh(const Readings &r) { return 1000 / (r.hz > 0 ? r.hz : 60); }
    static D2D1_COLOR_F tone(double ms, double refresh) {
        return ms <= refresh / 2 ? D2D1_COLOR_F{0.30f, 0.85f, 0.45f, 1} : ms <= refresh ? D2D1_COLOR_F{0.98f, 0.75f, 0.25f, 1} : D2D1_COLOR_F{0.98f, 0.35f, 0.33f, 1};
    }
    std::wstring rate() const { return as(L"%.0f FPS", r.fps); }
    std::wstring lines() const {
        auto row = [](const wchar_t *name, const Spread &s) { return name + as(L"%6.2f", s.mean) + as(L"  p95 %6.2f  ", s.p95); };
        return as(L"%4.0f FPS   ", r.fps) + as(L"max %.0f \u00B7 ", r.most) + (r.hz > 0 ? as(L"%.0f Hz", r.hz) : L"-") + L"\n"
            + row(L"TICK ", r.tick) + as(L"gap %.1f\n", r.gap.p95) + row(L"MAIN ", r.main) + as(L"drop %.0f%%\n", r.dropped * 100)
            + row(L"VEIN ", r.own) + as(L"%.0f/s\n", r.rounds) + row(L"BLOOD", r.blood) + L"\n" + row(L"APPLY", r.apply) + as(L"%.1f KB\n", r.bytes / 1000)
            + L"CPU " + (r.cpu < 0 ? std::wstring(L"-") : as(L"%.0f%%", r.cpu * 100)) + as(L"  MEM %.0f MB", double(r.memory) / 1e6) + L"  VIEWS " + std::to_wstring(r.views);
    }
    /// Takes the readings, and answers the size they need.
    Size take(Readings now, bool pilled) {
        r = std::move(now);
        pill = pilled;
        text.Reset();
        Com<IDWriteTextFormat> font;
        const std::wstring s = pill ? rate() : lines();
        gfx().dwrite->CreateTextFormat(L"Consolas", nullptr, pill ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, pill ? 13.f : 11.5f, L"", &font);
        if (font) gfx().dwrite->CreateTextLayout(s.data(), UINT32(s.size()), font.Get(), 2000, 2000, &text);
        DWRITE_TEXT_METRICS m{};
        if (text) text->GetMetrics(&m);
        const float w = std::ceil(m.widthIncludingTrailingWhitespace), h = std::ceil(m.height);
        const Size size = pill ? Size{w + 20, h + 8} : Size{std::max(w + 2 * PAD, 262.f), h + BARS + PAD * 3};
        for (float &c : corners) c = pill ? size.h / 2 : 8;
        redraw();
        return size;
    }
    void draw(Draw &d) override {
        if (auto g = outline()) d.dc->FillGeometry(g.Get(), brush(D2D1_COLOR_F{0.07f, 0.07f, 0.08f, 0.86f}));
        const double each = refresh(r);
        if (text) d.dc->DrawTextLayout(pill ? D2D1_POINT_2F{10, 4} : D2D1_POINT_2F{PAD, PAD}, text.Get(), brush(pill ? tone(r.main.p95, each) : D2D1_COLOR_F{0.92f, 0.93f, 0.95f, 1}));
        if (pill) return;
        // The last frames' work, the newest at the right, on twice a refresh; the line is one.
        const Rect g{PAD, drawn.h - PAD - BARS, drawn.w - PAD * 2, BARS};
        d.dc->FillRectangle(g.d2d(), brush(D2D1_COLOR_F{1, 1, 1, 0.08f}));
        const float step = g.w / FRAMES;
        for (size_t i = 0; i < r.frames.size(); i++) {
            const float h = std::clamp(float(r.frames[i] / each) * BARS / 2, 1.f, BARS), x = g.x + float(FRAMES - r.frames.size() + i) * step;
            d.dc->FillRectangle({x, g.y + g.h - h, x + step - 0.5f, g.y + g.h}, brush(tone(r.frames[i], each)));
        }
        d.dc->FillRectangle({g.x, g.y + g.h / 2, g.x + g.w, g.y + g.h / 2 + 1}, brush(D2D1_COLOR_F{1, 1, 1, 0.45f}));
    }
    bool hits(Point p) override { return Rect{0, 0, frame.w, frame.h}.contains(p); }
    void turn() { setMonitor(pill ? PANEL : PILL); }
    bool press(const Press &p) override {
        if (p.phase == P_UP && hits(p.at)) post([] { if (meter.mode >= PILL) setMonitor(meter.mode == PILL ? PANEL : PILL); });
        return p.phase == P_DOWN;
    }
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_BUTTON; a.name = "Performance monitor"; a.value = narrow(rate()); a.presses = true; }
    bool axPress(uint32_t) override { turn(); return true; }
private:
    static constexpr float PAD = 8, BARS = 36;
};
}
static struct { Window *panel = nullptr, *over = nullptr; Face *face = nullptr; Size size; } shows;

static void closeFace() {
    if (!shows.panel) return;
    Window *was = std::exchange(shows.panel, nullptr);
    shows.over = nullptr;
    putAway(std::exchange(shows.face, nullptr));
    closePanel(was);
}
static void placeFace() {
    if (!shows.panel) return;
    if (!shows.over->open()) { hidePanel(shows.panel); return; }
    const float k = shows.over->scale();
    const POINT corner = shows.over->screen({shows.over->size().w - shows.size.w - 10, shows.over->titleBar() + 10});
    placePanel(shows.panel, {corner.x, corner.y, corner.x + LONG(std::ceil(shows.size.w * k)), corner.y + LONG(std::ceil(shows.size.h * k))}, k);
}
static void showFace(const Readings &r) {
    Window *w = front();
    if (meter.mode < PILL || scripted() || !w) { closeFace(); return; }
    if (shows.over != w) closeFace();
    if (!shows.panel) {
        shows.over = w;
        shows.panel = openPanel(w, false, false);
        putIn(shows.face = new Face, shows.panel->root());
        seat(shows.face); // a press finds it by its slot
    }
    shows.size = shows.face->take(r, meter.mode == PILL);
    shows.face->setFrame({0, 0, shows.size.w, shows.size.h}, false);
    placeFace();
}
void windowDrew(Window &w) { frameShown(); if (&w != shows.panel) meter.drew = true; }

// ---- On and off

/// Tells who listens how the monitor shows, and what it read, which may be nothing yet.
static std::string told(const Readings *r) {
    Bytes b;
    b.u32(meter.mode);
    b.u32(r != nullptr);
    if (!r) return b.b;
    for (double n : {r->fps, r->hz, r->dropped, r->main.mean, r->own.mean, r->own.p95}) b.f32(float(n));
    b.u32(uint32_t(r->memory)); b.u32(uint32_t(r->memory >> 32));
    return b.b;
}
static void report(const Readings *r) {
    const auto all = meter.hearing;
    if (all.empty()) return;
    const std::string body = told(r);
    for (uint32_t slot : all) emit(slot, ON_MONITOR, 0, body);
}
static void beat() {
    const double t = now(), hz = refreshes();
    if (hz > 0) meter.hz = hz;
    const bool second = ++meter.beats % 2 == 0;
    if (second) {
        const double cpu = cpuTime();
        if (t > meter.cpuAt) meter.share = (cpu - meter.cpu) / (t - meter.cpuAt);
        meter.cpu = cpu; meter.cpuAt = t;
    }
    const Readings r = reading();
    showFace(r);
    if (!second) return;
    // Milliseconds as mean/median/95th percentile/longest.
    auto four = [](const Spread &s) { char all[96]; sprintf_s(all, "%.2f/%.2f/%.2f/%.2f", s.mean, s.p50, s.p95, s.most); return std::string(all); };
    log("fps %.0f/%.0f frame %s gap %s over %.0f%% own %s rounds %.0f blood %s apply %s bytes %.0f cpu %.0f%% mem %.1f MB views %zu", r.fps, r.hz, four(r.main).c_str(), four(r.gap).c_str(), r.dropped * 100,
        four(r.own).c_str(), r.rounds, four(r.blood).c_str(), four(r.apply).c_str(), r.bytes, r.cpu * 100, double(r.memory) / 1e6, r.views);
    report(&r);
}
static void setMonitor(uint32_t wanted) {
    const uint32_t mode = std::min(wanted, uint32_t(PANEL)), was = meter.mode;
    if (mode == was) return;
    meter.mode = mode;
    if (mode == OFF) {
        stopFrames(std::exchange(meter.ticket, 0));
        cancel(std::exchange(meter.timer, 0));
        meter.since = 0;
        closeFace();
        report(nullptr);
        return;
    }
    if (was == OFF) {
        for (Numbers *r : {&meter.frameAt, &meter.frame, &meter.frameOwn, &meter.ticks, &meter.roundAt, &meter.blood, &meter.apply, &meter.sizes}) *r = {};
        meter.worked = meter.own = meter.last = 0;
        meter.share = -1;
        meter.drew = false;
        meter.coldFrames = meter.coldRounds = WARM;
        meter.beats = 0;
        meter.hz = refreshes();
        meter.cpu = cpuTime(); meter.cpuAt = now();
        // The clock runs on while it measures: its turns close the frames.
        meter.ticket = frames(turned);
        meter.timer = every(500, beat);
    }
    const Readings r = reading();
    showFace(r);
    report(meter.beats > 1 ? &r : nullptr);
}

VEIN_LOAD {
    onCall("monitor", [](uint32_t request, Reader r) { const uint32_t mode = r.u32(); post([=] { setMonitor(mode); reply(request, 0); }); });
    onSource("monitor", [](uint32_t slot, Reader) -> Stop {
        meter.hearing.push_back(slot);
        emit(slot, ON_MONITOR, 0, told(nullptr));
        return [slot] { meter.hearing.erase(std::remove(meter.hearing.begin(), meter.hearing.end(), slot), meter.hearing.end()); };
    });
    hooks().round = heard;
    hooks().closing = [](Window &w) { if (&w == shows.over) closeFace(); };
    hooks().message = [](Window &w, UINT msg, WPARAM, LPARAM, LRESULT &) {
        // After the message, when the window has its new size.
        if (&w == shows.over && (msg == WM_WINDOWPOSCHANGED || msg == WM_SHOWWINDOW)) post(placeFace);
        return false;
    };
    atLaunch([] {
        const std::string how = variable("VEIN_FPS");
        uint32_t mode = how.empty() || how == "0" || how == "false" ? OFF : how == "collapsed" ? PILL : how == "hidden" ? HIDDEN : PANEL;
        if (std::wstring(GetCommandLineW()).find(L" --fps") != std::wstring::npos) mode = PANEL;
        // Once the loop runs, and with it the first window is there.
        if (mode) post([=] { setMonitor(mode); });
        return true;
    });
}
}
