// `date`: a day, a time, both, a month or a duration, as a field of parts in the order of the user's region, with a calendar.
#include "button.h"
#include "entry.h"
#include "flyout.h"
#include "../overlay/words.h"
#include <algorithm>
#include <cmath>

namespace vein::controls {

// ---- Days and times

struct Civil { int y = 1970, mo = 1, d = 1, h = 0, mi = 0, s = 0; };
static const int64_t EPOCH = 116444736000000000; // of Unix, on Windows' clock, in its 100 nanoseconds
static int daysIn(int y, int mo) { static const int ALL[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}; return mo == 2 && (y % 4 == 0 && (y % 100 || y % 400 == 0)) ? 29 : ALL[std::clamp(mo, 1, 12) - 1]; }
/// 0 is Monday.
static int weekday(int y, int mo, int d) {
    static const int T[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (mo < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + T[mo - 1] + d + 6) % 7;
}
/// In the user's time zone; a duration has none.
static Civil civilOf(int64_t ms, bool timer) {
    if (timer) { const int64_t s = std::clamp<int64_t>(ms / 1000, 0, 359999); return {1970, 1, 1, int(s / 3600), int(s / 60 % 60), int(s % 60)}; }
    ULARGE_INTEGER t;
    t.QuadPart = ULONGLONG(std::clamp<int64_t>(ms, -11644473600000 + 86400000, 253402214400000) * 10000 + EPOCH);
    const FILETIME f{t.LowPart, t.HighPart};
    SYSTEMTIME utc, own;
    if (!FileTimeToSystemTime(&f, &utc)) return {};
    if (!SystemTimeToTzSpecificLocalTimeEx(nullptr, &utc, &own)) own = utc;
    return {own.wYear, own.wMonth, own.wDay, own.wHour, own.wMinute, own.wSecond};
}
static int64_t msOf(Civil c, bool timer) {
    if (timer) return int64_t(c.h * 3600 + c.mi * 60 + c.s) * 1000;
    c.y = std::clamp(c.y, 1602, 9998);
    c.d = std::clamp(c.d, 1, daysIn(c.y, c.mo));
    SYSTEMTIME own{WORD(c.y), WORD(c.mo), 0, WORD(c.d), WORD(c.h), WORD(c.mi), WORD(c.s), 0}, utc;
    if (!TzSpecificLocalTimeToSystemTimeEx(nullptr, &own, &utc)) utc = own;
    FILETIME f;
    if (!SystemTimeToFileTime(&utc, &f)) return 0;
    return (int64_t(uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - EPOCH) / 10000;
}
static int64_t rightNow() { FILETIME f; GetSystemTimeAsFileTime(&f); return (int64_t(uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - EPOCH) / 10000; }
static Civil daysLater(Civil c, int days) {
    c.d += days;
    while (c.d < 1) { if (--c.mo < 1) { c.mo = 12; c.y--; } c.d += daysIn(c.y, c.mo); }
    while (c.d > daysIn(c.y, c.mo)) { c.d -= daysIn(c.y, c.mo); if (++c.mo > 12) { c.mo = 1; c.y++; } }
    return c;
}
static Civil monthsLater(Civil c, int by) {
    const int m = c.y * 12 + c.mo - 1 + by;
    c.y = std::clamp(m / 12, 1602, 9998); c.mo = m % 12 + 1; c.d = std::min(c.d, daysIn(c.y, c.mo));
    return c;
}

static std::wstring region(LCTYPE what) {
    static std::wstring tag;
    tag = wide(localeTag());
    wchar_t s[128];
    if (GetLocaleInfoEx(tag.empty() ? LOCALE_NAME_USER_DEFAULT : tag.c_str(), what, s, 128) || GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, what, s, 128)) return s;
    return {};
}
static int firstDay() { const std::wstring s = region(LOCALE_IFIRSTDAYOFWEEK); return s.empty() ? 0 : std::clamp(int(s[0] - L'0'), 0, 6); }
static std::string monthName(int mo, bool brief) { return narrow(region((brief ? LOCALE_SABBREVMONTHNAME1 : LOCALE_SMONTHNAME1) + LCTYPE(mo - 1))); }
static std::string longDate(const Civil &c) {
    const SYSTEMTIME t{WORD(c.y), WORD(c.mo), 0, WORD(c.d), 0, 0, 0, 0};
    const std::wstring tag = wide(localeTag());
    wchar_t s[128];
    return GetDateFormatEx(tag.empty() ? LOCALE_NAME_USER_DEFAULT : tag.c_str(), DATE_LONGDATE, &t, nullptr, s, 128, nullptr) ? narrow(s) : "";
}

// ---- What the app says

struct DateArgs {
    enum { COMPACT, FIELD, GRAPHICAL, WHEELS };
    enum { DAY, TIME, BOTH, MONTH, TIMER };
    int64_t ms = 0, min = 0, max = 0;
    uint32_t look = 0, parts = 0;
    int minutes = 1;
    bool seconds = false, off = false;
    VeinColor tint{};
    static int64_t wide64(Reader &r) { const uint64_t lo = r.u32(); return int64_t(lo | uint64_t(r.u32()) << 32); }
    static DateArgs read(Reader r) {
        DateArgs a;
        a.ms = wide64(r); a.look = r.u32(); a.parts = r.u32(); a.min = wide64(r); a.max = wide64(r);
        a.minutes = std::clamp(int(r.u32()), 1, 30); a.seconds = r.flag(); a.off = r.flag(); a.tint = r.color();
        return a;
    }
    bool timer() const { return parts == TIMER; }
    bool dated() const { return parts == DAY || parts == BOTH || parts == MONTH; }
    /// What is less than a second stays as it was.
    int64_t whole(int64_t v) const { return kept(v + (ms % 1000 + 1000) % 1000); }
    int64_t kept(int64_t v) const { return min || max ? std::clamp(v, min, std::max(min, max)) : v; }
    /// Whether a stretch of days has one in it that can be chosen.
    bool has(const Civil &from, const Civil &to) const {
        if (!min && !max) return true;
        Civil a = from, b = to;
        a.h = a.mi = a.s = 0; b.h = 23; b.mi = b.s = 59;
        return msOf(b, false) >= min && msOf(a, false) <= max;
    }
};

// ---- The calendar

class Calendar final : public Control {
public:
    static constexpr float CELL = 40, EDGE = 8, HEAD = 40, WEEK = 30, WIDE = 7 * CELL + 2 * EDGE, HIGH = HEAD + WEEK + 6 * CELL + 2 * EDGE;
    enum { DAYS, MONTHS, YEARS };
    enum { TITLE, BACK, ON, FIRST };
    /// A day was chosen: the last thing that is done.
    std::function<void(Civil)> chose;
    bool beside = false; // in a flyout: the focus stays with the field
    bool takesKeys() override { return !beside; }

    void set(const DateArgs &a) {
        args_ = a;
        off = a.off;
        const Civil c = civilOf(a.ms, false);
        if (!known || c.y != at.y || c.mo != at.mo || c.d != at.d) { cursor = c; if (!known || view == DAYS) { page = c; page.d = 1; } }
        at = c;
        if (!known) view = a.parts == DateArgs::MONTH ? MONTHS : DAYS;
        known = true;
        today = civilOf(rightNow(), false);
        begins = firstDay();
        fill_();
    }
    int columns() const { return view == DAYS ? 7 : 4; }
    int cells() const { return view == DAYS ? 42 : 16; }
    Rect cell(int i) const {
        const float w = view == DAYS ? CELL : (WIDE - 2 * EDGE) / 4, h = view == DAYS ? CELL : (HIGH - 2 * EDGE - HEAD) / 4, top = EDGE + HEAD + (view == DAYS ? WEEK : 0);
        const int c = columns();
        const float left = (drawn.w - WIDE) / 2 + EDGE + float(i % c) * w;
        return turned({left, top + float(i / c) * h, w, h});
    }
    Rect head(int part) const {
        const float x = (drawn.w - WIDE) / 2 + EDGE;
        return turned(part == TITLE ? Rect{x, EDGE, 5 * CELL - 4, HEAD - 4} : Rect{x + CELL * (part == BACK ? 5 : 6), EDGE, CELL, HEAD - 4});
    }
    /// The first day a cell stands for.
    Civil first(int i) const {
        if (view == DAYS) return daysLater(page, i - lead());
        if (view == MONTHS) return monthsLater({page.y, 1, 1}, i);
        return {page.y / 10 * 10 - 3 + i, 1, 1};
    }
    Civil last(Civil c) const { if (view == DAYS) return c; if (view == YEARS) c.mo = 12; c.d = daysIn(c.y, c.mo); return c; }
    Civil start(Civil c) const { if (view != DAYS) c.d = 1; if (view == YEARS) c.mo = 1; return c; }
    bool allows(const Civil &c) const { return args_.has(start(c), last(c)); }
    bool allowed(int i) const { return allows(first(i)); }
    int partAt(Point p) override {
        for (int i : {TITLE, BACK, ON}) if (head(i).contains(p)) return i;
        for (int i = 0; i < cells(); i++) if (cell(i).contains(p)) return allowed(i) ? FIRST + i : -1;
        return -1;
    }
    bool repeats(int part) override { return part == BACK || part == ON; }
    void turn(int by) {
        page = view == DAYS ? monthsLater(page, by) : monthsLater(page, by * (view == MONTHS ? 12 : 120));
        page.d = 1;
        fill_();
        access::changed(this);
    }
    void go(int to) { view = to; over = -1; fill_(); access::changed(this); }
    void act(int part, uint32_t) override {
        if (part == TITLE) { if (view < YEARS) go(view + 1); return; }
        if (part == BACK || part == ON) { turn(part == ON ? 1 : -1); return; }
        const int i = part - FIRST;
        if (i < 0 || i >= cells() || !allowed(i)) return;
        pick(first(i));
    }
    void pick(Civil c) {
        if (view == YEARS) { page = {c.y, page.mo, 1}; cursor.y = c.y; go(MONTHS); return; }
        if (view == MONTHS && args_.parts != DateArgs::MONTH) { page = c; cursor = {c.y, c.mo, std::min(cursor.d, daysIn(c.y, c.mo))}; go(DAYS); return; }
        if (view == MONTHS) c.d = std::min(at.d, daysIn(c.y, c.mo));
        c.h = at.h; c.mi = at.mi; c.s = at.s;
        if (chose) chose(c);
    }
    int chosen() override { return -1; }
    bool key(const Key &k) override {
        if (off || !k.down) return false;
        if (k.mods == M_CTRL && (k.vk == VK_UP || k.vk == VK_DOWN)) {
            if (k.vk == VK_UP && view < YEARS) go(view + 1);
            if (k.vk == VK_DOWN && view > (args_.parts == DateArgs::MONTH ? MONTHS : DAYS)) { page = {cursor.y, cursor.mo, 1}; go(view - 1); }
            return true;
        }
        if (k.mods) return false;
        const int side = rtl() ? -1 : 1;
        auto move = [&](int by) {
            const Civil to = view == DAYS ? daysLater(cursor, by) : monthsLater(cursor, by * (view == MONTHS ? 1 : 12));
            if (to.y < 1602 || to.y > 9998 || !allows(to)) return;
            cursor = to;
            keys = true;
            page = {to.y, to.mo, 1};
            fill_();
            tellCursor();
        };
        switch (k.vk) {
            case VK_LEFT: move(-side); return true;
            case VK_RIGHT: move(side); return true;
            case VK_UP: move(-columns()); return true;
            case VK_DOWN: move(columns()); return true;
            case VK_PRIOR: turnCursor(-1); return true;
            case VK_NEXT: turnCursor(1); return true;
            case VK_HOME: if (view == DAYS) move(1 - cursor.d); return true;
            case VK_END: if (view == DAYS) move(daysIn(cursor.y, cursor.mo) - cursor.d); return true;
            case VK_RETURN: case VK_SPACE: if (!k.repeat && allows(cursor)) pick(cursor); return true;
        }
        return false;
    }
    /// The ring is around the day the keys are on.
    Rect ringed() override { const int i = cursorCell(); return i < 0 ? Rect{} : inset(cell(i), 4); }
    float round() override { return view == DAYS ? 16 : 4; }
    bool press(const Press &p) override {
        if (p.phase == P_WHEEL) {
            wheel += float(p.wheel[1]);
            if (std::abs(wheel) >= 120) { turn(wheel > 0 ? -1 : 1); wheel = 0; }
            return true;
        }
        return Control::press(p);
    }
    void draw(Draw &d) override {
        const Palette &p = palette();
        for (int i : {TITLE, BACK, ON}) {
            const Look l = look(SUBTLE, i == TITLE && view == YEARS ? REST : how(i));
            fill(d, inset(head(i), 2), 4, fade(i, l.fill));
            if (i != TITLE) glyph(d, i == BACK ? glyphs::CARET_UP : glyphs::CARET_DOWN, head(i), 12, off ? p.off : l.ink);
            else title.draw(d, {head(i).x + 10, head(i).y, head(i).w - 20, head(i).h}, off ? p.off : l.ink, START, rtl());
        }
        if (view == DAYS) for (int i = 0; i < 7; i++) { const Rect c = cell(i); names[i].draw(d, {c.x, EDGE + HEAD, c.w, WEEK}, off ? p.off : p.text, MIDDLE); }
        const Argb accent = accentOr(args_.tint);
        const int marked = cursorCell();
        for (int i = 0; i < int(labels.size()); i++) {
            const Civil c = first(i);
            const Rect b = cell(i), in = view == DAYS ? inset(b, 2) : inset(b, 4);
            const float r = view == DAYS ? in.h / 2 : 4;
            auto same_ = [&](const Civil &o) { return c.y == o.y && (view == YEARS || c.mo == o.mo) && (view != DAYS || c.d == o.d); };
            const bool isToday = same_(today), isAt = same_(at), within = view == DAYS ? c.mo == page.mo : view == MONTHS || c.y / 10 == page.y / 10;
            const State s = off || !allowed(i) ? OFF : how(FIRST + i);
            Argb ink = s == OFF ? p.off : s == PRESSED ? p.second : within ? p.text : p.second;
            if (isToday) { fill(d, in, r, s == OFF ? p.accentOff : look(ACCENT, s, p.plain ? 0 : argb(args_.tint)).fill); ink = s == OFF ? p.onAccentOff : look(ACCENT, s, p.plain ? 0 : argb(args_.tint)).ink; }
            else if (s == HOVER || s == PRESSED) { const Look l = look(SUBTLE, s); fill(d, in, r, l.fill); if (p.plain) ink = l.ink; }
            if (isAt) {
                if (isToday) stroke(d, inset(in, 2), r - 2, ink); else { stroke(d, in, r, s == OFF ? p.accentOff : accent); if (s != OFF && !p.plain) ink = accent; }
            }
            // In a flyout the keys are here although the focus is not.
            if (i == marked && keys && !(state & S_FOCUSED)) ring(d, inset(b, 4), round());
            labels[size_t(i)].draw(d, b, ink, MIDDLE);
        }
    }
    void axAbout(uint32_t part, access::About &a) override {
        a.disabled = off;
        if (!part) { a.role = access::R_CALENDAR; a.name = title.text(); a.rows = cells() / columns(); a.cols = columns(); return; }
        a.role = access::R_BUTTON;
        a.presses = true;
        const int p = int(part) - 1;
        if (p == TITLE) { a.name = title.text(); return; }
        if (p == BACK || p == ON) { a.name = words::own(p == BACK ? words::Previous : words::Next); return; }
        const int i = p - FIRST;
        const Civil c = first(i);
        a.name = view == DAYS ? longDate(c) : view == MONTHS ? monthName(c.mo, false) + " " + std::to_string(c.y) : std::to_string(c.y);
        a.selected = c.y == at.y && (view == YEARS || c.mo == at.mo) && (view != DAYS || c.d == at.d);
        a.disabled = off || !allowed(i);
        a.row = i / columns(); a.col = i % columns();
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        if (!part) for (int i = 0; i < FIRST + cells(); i++) out.push_back({uint32_t(i + 1)});
        return out;
    }
    Rect axPlace(uint32_t part) override { const int p = int(part) - 1; return p < FIRST ? head(p) : cell(p - FIRST); }
    uint32_t axFocus() override { const int i = cursorCell(); return i < 0 ? 0 : uint32_t(FIRST + i + 1); }
    bool axPress(uint32_t part) override { if (off || !part) return false; act(int(part) - 1, 0); return true; }
private:
    /// How many days of the month before stand in front.
    int lead() const { return (weekday(page.y, page.mo, 1) - begins + 7) % 7; }
    int cursorCell() const {
        for (int i = 0; i < cells(); i++) { const Civil c = first(i); if (c.y == cursor.y && (view == YEARS || c.mo == cursor.mo) && (view != DAYS || c.d == cursor.d)) return i; }
        return -1;
    }
    void turnCursor(int by) {
        const Civil to = monthsLater(cursor, by * (view == DAYS ? 1 : view == MONTHS ? 12 : 120));
        if (!allows(to)) return;
        cursor = to; keys = true; page = {to.y, to.mo, 1};
        fill_();
        tellCursor();
    }
    void tellCursor() { access::changed(this); if (state & S_FOCUSED) access::focusMoved(this); else access::highlighted(this, axFocus()); }
    void fill_() {
        labels.clear();
        for (int i = 0; i < cells(); i++) {
            const Civil c = first(i);
            labels.emplace_back(view == DAYS ? std::to_string(c.d) : view == MONTHS ? monthName(c.mo, true) : std::to_string(c.y));
        }
        const int decade = page.y / 10 * 10;
        title.set(view == DAYS ? narrow(monthTitle()) : view == MONTHS ? std::to_string(page.y) : std::to_string(decade) + " \u2013 " + std::to_string(decade + 9), {.weight = 600});
        for (int i = 0; i < 7; i++) names[i].set(narrow(region(LOCALE_SSHORTESTDAYNAME1 + LCTYPE((begins + i) % 7))), {.size = 12, .weight = 600});
        redraw();
    }
    std::wstring monthTitle() const {
        const SYSTEMTIME t{WORD(page.y), WORD(page.mo), 0, 1, 0, 0, 0, 0};
        const std::wstring tag = wide(localeTag());
        wchar_t s[128];
        return GetDateFormatEx(tag.empty() ? LOCALE_NAME_USER_DEFAULT : tag.c_str(), DATE_YEARMONTH, &t, nullptr, s, 128, nullptr) ? s : L"";
    }
    DateArgs args_;
    Civil at, page, cursor, today;
    int view = DAYS, begins = 0;
    bool known = false, keys = false;
    float wheel = 0;
    Label title, names[7];
    std::vector<Label> labels;
};

// ---- The field

class DateField final : public Control {
public:
    enum Unit { YEAR, MONTH, DAY, HOUR, MINUTE, SECOND, HALF, WORDS };
    static constexpr int SPIN_UP = 100, SPIN_DOWN = 101, OPEN = 102; // parts beside the units
    static constexpr float SPOT = 28, ARROWS = 24;
    struct Bit { Unit unit; int digits; std::wstring words; Label label; float x = 0, w = 0; };
    std::function<void(int64_t)> chose;

    void set(const DateArgs &a) {
        if (!known || a.parts != args_.parts || a.seconds != args_.seconds || lang != localeTag()) {
            bits = shape(a);
            lang = localeTag();
            unit = -1;
            for (int i = 0; i < int(bits.size()) && unit < 0; i++) if (bits[size_t(i)].unit != WORDS) unit = i;
        }
        if (a.off && !off) flyout::gone(*this);
        args_ = a;
        off = a.off;
        known = true;
        show();
        if (auto *c = static_cast<Calendar *>(flyout::on(*this))) c->set(a);
    }
    static bool calendar(const DateArgs &a) { return a.look == DateArgs::COMPACT && a.dated(); }
    static bool arrows(const DateArgs &a) { return a.look == DateArgs::WHEELS || (a.look != DateArgs::FIELD && !a.dated()) || (a.look == DateArgs::GRAPHICAL); }
    static float tail(const DateArgs &a) { return (calendar(a) ? SPOT : 0) + (arrows(a) ? ARROWS : 0); }
    /// What the user's region makes of it, one bit for each unit and the words between.
    static std::vector<Bit> shape(const DateArgs &a) {
        std::wstring time = region(LOCALE_STIMEFORMAT);
        if (time.empty()) time = L"HH:mm:ss";
        if (a.timer()) time = L"HH:mm:ss";
        else if (!a.seconds) {
            // Without the seconds and what stands in front of them.
            if (const size_t s = time.find(L's'); s != time.npos) { size_t from = s, end = s; while (end < time.size() && time[end] == L's') end++; while (from && time[from - 1] != L'm') from--; time.erase(from, end - from); }
        }
        std::wstring day = region(a.parts == DateArgs::MONTH ? LOCALE_SYEARMONTH : LOCALE_SSHORTDATE);
        if (day.empty()) day = a.parts == DateArgs::MONTH ? L"yyyy-MM" : L"yyyy-MM-dd";
        const std::wstring all = a.parts == DateArgs::DAY || a.parts == DateArgs::MONTH ? day : a.parts == DateArgs::BOTH ? day + L"  " + time : time;
        std::vector<Bit> out;
        auto words = [&](std::wstring_view s) { if (out.empty() || out.back().unit != WORDS) out.push_back({WORDS, 0, L"", {}}); out.back().words += s; };
        for (size_t i = 0; i < all.size();) {
            const wchar_t c = all[i];
            if (c == L'\'') { for (i++; i < all.size() && all[i] != L'\''; i++) words(std::wstring_view(&all[i], 1)); i++; continue; }
            size_t n = 1;
            while (i + n < all.size() && all[i + n] == c) n++;
            switch (c) {
                case L'y': out.push_back({YEAR, 4, L"", {}}); break;
                case L'M': out.push_back({MONTH, int(n), L"", {}}); break;
                case L'd': if (n <= 2) out.push_back({DAY, int(n), L"", {}}); break; // the name of the day follows from the rest
                case L'H': out.push_back({HOUR, int(n), L"24", {}}); break;
                case L'h': out.push_back({HOUR, int(n), L"12", {}}); break;
                case L'm': out.push_back({MINUTE, 2, L"", {}}); break;
                case L's': out.push_back({SECOND, 2, L"", {}}); break;
                case L't': out.push_back({HALF, 0, L"", {}}); break;
                case L'g': break;
                default: words(std::wstring_view(all).substr(i, n));
            }
            i += n;
        }
        while (!out.empty() && out.back().unit == WORDS && out.back().words.find_first_not_of(L" ,.") == std::wstring::npos) out.pop_back();
        while (!out.empty() && out.front().unit == WORDS && out.front().words.find_first_not_of(L" ,.") == std::wstring::npos) out.erase(out.begin());
        return out;
    }
    static std::string textOf(const Bit &b, const Civil &c) {
        auto number = [](int n, int digits) { std::string s = std::to_string(n); while (int(s.size()) < digits) s.insert(0, 1, '0'); return s; };
        switch (b.unit) {
            case YEAR: return number(c.y, 4);
            case MONTH: return b.digits > 2 ? monthName(c.mo, b.digits == 3) : number(c.mo, b.digits);
            case DAY: return number(c.d, b.digits);
            case HOUR: return number(b.words == L"12" ? (c.h + 11) % 12 + 1 : c.h, b.digits);
            case MINUTE: return number(c.mi, 2);
            case SECOND: return number(c.s, 2);
            case HALF: return narrow(region(c.h < 12 ? LOCALE_S1159 : LOCALE_S2359));
            case WORDS: return narrow(b.words);
        }
        return {};
    }
    static float gapOf(const Bit &b) { return b.unit == WORDS ? 0 : 3; }
    /// Wide enough for any day and time.
    static Size natural(const DateArgs &a, float room) {
        float w = 2 * 9 + tail(a);
        for (const Bit &b : shape(a)) {
            float most = 0;
            if (b.unit == MONTH && b.digits > 2) for (int m = 1; m <= 12; m++) most = std::max(most, Label(monthName(m, b.digits == 3)).size().w);
            else if (b.unit == HALF) for (int h : {1, 13}) most = std::max(most, Label(textOf(b, {1970, 1, 1, h, 0, 0})).size().w);
            else most = Label(b.unit == YEAR ? "0000" : b.unit == WORDS ? narrow(b.words) : "00", {.digits = true}).size().w;
            w += most + 2 * gapOf(b);
        }
        return {std::min(std::ceil(w), room), metrics(2).height};
    }
    void show() {
        const Civil c = civilOf(args_.ms, args_.timer());
        float x = 9;
        for (int i = 0; i < int(bits.size()); i++) {
            Bit &b = bits[size_t(i)];
            b.label.set(i == unit && !typed.empty() ? typed : textOf(b, c), {.digits = true});
            b.x = x;
            b.w = b.label.size().w + 2 * gapOf(b);
            x += b.w;
        }
        end = x;
        redraw();
    }
    /// Digits run from left to right also where words do not; all of them stand at the other side then.
    float shift() const { return rtl() ? std::max(drawn.w - 9 - end, tail(args_)) : 0; }
    Rect at(int part) const {
        const float cal = calendar(args_) ? SPOT : 0;
        if (part == OPEN) return turned({drawn.w - SPOT - 2, 0, SPOT, drawn.h});
        if (part == SPIN_UP || part == SPIN_DOWN) return turned({drawn.w - ARROWS - 2 - cal, part == SPIN_UP ? 2 : drawn.h / 2, ARROWS, drawn.h / 2 - 2});
        const Bit &b = bits[size_t(part)];
        return {b.x + shift(), 0, b.w, drawn.h};
    }
    int partAt(Point p) override {
        if (!all().contains(p)) return -1;
        if (calendar(args_) && at(OPEN).contains(p)) return OPEN;
        if (arrows(args_)) for (int i : {SPIN_UP, SPIN_DOWN}) if (at(i).contains(p)) return i;
        // The unit nearest to it.
        int best = -1;
        float far_ = 1e9f;
        for (int i = 0; i < int(bits.size()); i++) if (bits[size_t(i)].unit != WORDS) {
            const Rect r = at(i);
            const float by = std::max({r.x - p.x, p.x - r.x - r.w, 0.f});
            if (by < far_) { far_ = by; best = i; }
        }
        return best;
    }
    bool repeats(int part) override { return part == SPIN_UP || part == SPIN_DOWN; }
    bool down(const Press &) override {
        if (over < 0 || over >= 100) return false;
        if (typed.empty()) choose(over); else later([this, to = over] { if (to < int(bits.size())) choose(to); });
        return false;
    }
    void act(int part, uint32_t) override {
        if (part == OPEN) { drop(); return; }
        if (part == SPIN_UP || part == SPIN_DOWN) step(part == SPIN_UP ? 1 : -1);
    }
    int chosen() override { return -1; }
    Rect ringed() override { return {}; }
    bool types() override { return !off; }
    void focus(bool on, Focused how) override {
        inside_ = on;
        if (!on) flyout::gone(*this);
        Control::focus(on, how);
        if (on && how != Focused::Clicked) for (int i = 0; i < int(bits.size()); i++) { const int j = how == Focused::Previous ? int(bits.size()) - 1 - i : i; if (bits[size_t(j)].unit != WORDS) { choose(j); break; } }
        // While a batch is applied it may be on its way out: then nobody is told.
        if (!on) { if (busy()) later([this] { if (!inside_) commit(); }); else commit(); }
    }
    void drop() {
        if (flyout::on(*this)) { flyout::close(); return; }
        auto *c = new Calendar;
        c->dir = rtl() ? 2 : 1;
        c->beside = true;
        c->set(args_);
        c->chose = [this, me = Ref(this)](Civil day) {
            if (!me) return;
            flyout::close();
            give(msOf(day, false));
        };
        flyout::open(*this, c, {Calendar::WIDE, Calendar::HIGH}, true);
    }
    bool key(const Key &k) override {
        if (off || !k.down) return false;
        if (calendar(args_) && ((k.vk == VK_F4 && !k.mods) || (k.vk == VK_DOWN && k.mods == M_ALT) || (k.vk == VK_SPACE && !k.mods))) { commit(); drop(); return true; }
        if (k.mods) return false;
        switch (k.vk) {
            case VK_LEFT: beside(-1); return true;
            case VK_RIGHT: beside(1); return true;
            case VK_UP: step(1); return true;
            case VK_DOWN: step(-1); return true;
            case VK_HOME: case VK_END: extreme(k.vk == VK_END); return true;
            case VK_BACK: case VK_DELETE: typed.clear(); show(); return true;
            case VK_ESCAPE: if (typed.empty()) return false; typed.clear(); show(); return true;
            case VK_RETURN: if (typed.empty()) return false; commit(); return true;
        }
        return false;
    }
    bool message(UINT msg, WPARAM w, LPARAM, LRESULT &) override {
        if (msg != WM_CHAR || off || unit < 0) return false;
        wchar_t c = wchar_t(w);
        // Digits of any script.
        if (c > 0x7F) { int n = -1; wchar_t f[2]; if (FoldStringW(MAP_FOLDDIGITS, &c, 1, f, 2) && f[0] >= L'0' && f[0] <= L'9') n = f[0] - L'0'; if (n >= 0) c = wchar_t(L'0' + n); }
        const Bit &b = bits[size_t(unit)];
        if (c >= L'0' && c <= L'9') { if (b.unit != HALF) digit(c); return true; }
        if (b.unit == HALF) {
            for (bool pm : {false, true}) {
                const std::wstring s = region(pm ? LOCALE_S2359 : LOCALE_S1159);
                if (s.empty() || CompareStringOrdinal(s.c_str(), 1, &c, 1, TRUE) != CSTR_EQUAL) continue;
                Civil v = now_();
                if ((v.h >= 12) != pm) { v.h = (v.h + 12) % 24; give(v); }
                break;
            }
            return true;
        }
        // What stands between the units goes on to the next.
        if (unit + 1 < int(bits.size()) && bits[size_t(unit + 1)].unit == WORDS && bits[size_t(unit + 1)].words.find(c) != std::wstring::npos && c != L' ') beside(1);
        return c >= L' ';
    }
    void draw(Draw &d) override {
        const Palette &p = palette();
        const State s = off ? OFF : inside_ || open ? PRESSED : over >= 0 ? HOVER : REST;
        const Argb accent = accentOr(args_.tint);
        fieldPlate(d, all(), s, inside_, accent, fade(0, p.field[s]));
        const Rect keep = turned({4, 0, drawn.w - 4 - tail(args_), drawn.h});
        d.dc->PushAxisAlignedClip(keep.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
        for (int i = 0; i < int(bits.size()); i++) {
            Bit &b = bits[size_t(i)];
            const bool lit = i == unit && inside_ && !off;
            const Rect r = at(i);
            if (lit) fill(d, {r.x, drawn.h / 2 - 11, r.w, 22}, 3, accent);
            b.label.draw(d, {r.x + gapOf(b), 0, r.w + 2, r.h}, off ? p.off : lit ? p.plain ? p.onAccent : args_.tint.light || args_.tint.dark ? readsOn(accent) : p.onAccent : p.text);
        }
        d.dc->PopAxisAlignedClip();
        auto spot = [&](int part, wchar_t mark, float size) {
            const Look l = look(SUBTLE, how(part));
            const Rect r = at(part);
            fill(d, part == OPEN ? inset(r, 3) : r, 3, fade(part, l.fill));
            glyph(d, mark, r, size, off ? p.off : how(part) == REST && !p.plain ? p.second : l.ink);
        };
        if (arrows(args_)) { spot(SPIN_UP, glyphs::UP, 8); spot(SPIN_DOWN, glyphs::DOWN, 8); }
        if (calendar(args_)) spot(OPEN, glyphs::CALENDAR, 14);
    }

    void axAbout(uint32_t part, access::About &a) override {
        a.disabled = off;
        const Civil c = now_();
        if (!part) {
            a.role = calendar(args_) ? access::R_COMBO : access::R_GROUP;
            for (const Bit &b : bits) a.value += textOf(b, c);
            if (calendar(args_)) { a.expanded = open ? 2 : 1; a.popup = true; }
            return;
        }
        const int i = int(part) - 1;
        if (i == OPEN) { a.role = access::R_BUTTON; a.name = words::own(words::More); a.presses = a.popup = true; return; }
        if (i >= int(bits.size())) return;
        const Bit &b = bits[size_t(i)];
        static const char *const NAMES[7][11] = {
            {"Year", "年", "年", "年", "년", "Jahr", "Année", "Año", "Ano", "Год", "Anno"},
            {"Month", "月", "月", "月", "월", "Monat", "Mois", "Mes", "Mês", "Месяц", "Mese"},
            {"Day", "日", "日", "日", "일", "Tag", "Jour", "Día", "Dia", "День", "Giorno"},
            {"Hour", "時", "小时", "小時", "시", "Stunde", "Heure", "Hora", "Hora", "Часы", "Ora"},
            {"Minute", "分", "分钟", "分鐘", "분", "Minute", "Minute", "Minuto", "Minuto", "Минуты", "Minuto"},
            {"Second", "秒", "秒", "秒", "초", "Sekunde", "Seconde", "Segundo", "Segundo", "Секунды", "Secondo"},
            {"AM/PM", "午前/午後", "上午/下午", "上午/下午", "오전/오후", "AM/PM", "AM/PM", "a. m./p. m.", "AM/PM", "AM/PM", "AM/PM"}};
        a.role = access::R_SPIN;
        a.name = NAMES[b.unit][std::min(speaks(), 10u)];
        a.value = textOf(b, c);
        a.steps = !off;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        if (part) return out;
        for (int i = 0; i < int(bits.size()); i++) if (bits[size_t(i)].unit != WORDS) out.push_back({uint32_t(i + 1)});
        if (calendar(args_)) out.push_back({uint32_t(OPEN + 1)});
        return out;
    }
    Rect axPlace(uint32_t part) override { const int i = int(part) - 1; return i == OPEN || i < int(bits.size()) ? at(i) : Rect{}; }
    uint32_t axFocus() override { return uint32_t(unit + 1); }
    void axGo(uint32_t part) override { if (part && part <= bits.size()) choose(int(part) - 1); }
    bool axPress(uint32_t part) override { if (off || int(part) - 1 != OPEN) return false; drop(); return true; }
    bool axExpand(uint32_t, bool on) override { if (off || !calendar(args_)) return false; if (on != (flyout::on(*this) != nullptr)) drop(); return true; }
    bool axStep(uint32_t part, int by) override { if (off || !part || part > bits.size()) return false; const Ref me(this); choose(int(part) - 1); if (me) step(by); return true; }
private:
    Civil now_() const { return civilOf(args_.ms, args_.timer()); }
    void give(const Civil &c) { give(msOf(c, args_.timer())); }
    void give(int64_t ms) {
        ms = args_.whole(ms);
        if (ms != args_.ms && chose) chose(ms);
    }
    void choose(int to) {
        if (to == unit) return;
        const Ref me(this);
        commit();
        if (!me) return;
        unit = to;
        typed.clear();
        show();
        access::focusMoved(this);
    }
    void beside(int by) { for (int i = unit + by; i >= 0 && i < int(bits.size()); i += by) if (bits[size_t(i)].unit != WORDS) { choose(i); return; } const Ref me(this); commit(); }
    static int around(int v, int least, int most) { const int n = most - least + 1; return least + ((v - least) % n + n) % n; }
    void step(int by) {
        if (unit < 0) return;
        typed.clear();
        Civil c = now_();
        switch (bits[size_t(unit)].unit) {
            case YEAR: c.y += by; break;
            case MONTH: c.mo = around(c.mo + by, 1, 12); break;
            case DAY: c.d = around(c.d + by, 1, daysIn(c.y, c.mo)); break;
            case HOUR: c.h = around(c.h + by, 0, args_.timer() ? 99 : 23); break;
            case MINUTE: { const int m = args_.minutes; c.mi = around(by > 0 ? c.mi / m * m + m : (c.mi + m - 1) / m * m - m, 0, 59); break; }
            case SECOND: c.s = around(c.s + by, 0, 59); break;
            case HALF: c.h = (c.h + 12) % 24; break;
            case WORDS: return;
        }
        show();
        give(c);
    }
    void extreme(bool most) {
        if (unit < 0) return;
        Civil c = now_();
        switch (bits[size_t(unit)].unit) {
            case MONTH: c.mo = most ? 12 : 1; break;
            case DAY: c.d = most ? daysIn(c.y, c.mo) : 1; break;
            case HOUR: c.h = most ? 23 : 0; break;
            case MINUTE: c.mi = most ? 59 : 0; break;
            case SECOND: c.s = most ? 59 : 0; break;
            default: return;
        }
        typed.clear();
        show();
        give(c);
    }
    /// The most a unit can be, for how many digits it waits for.
    int most() const {
        const Bit &b = bits[size_t(unit)];
        switch (b.unit) { case YEAR: return 9999; case MONTH: return 12; case DAY: return 31; case HOUR: return args_.timer() ? 99 : b.words == L"12" ? 12 : 23; default: return 59; }
    }
    void digit(wchar_t c) {
        typed += char(c);
        const int v = atoi(typed.c_str()), top = most();
        if (v > top) typed.assign(1, char(c));
        show();
        access::changed(this);
        const size_t digits = top > 999 ? 4 : 2;
        if (typed.size() < digits && atoi(typed.c_str()) * 10 <= top) return;
        // Full: on to the next, and what it makes goes to the app.
        const int was = unit;
        const Ref me(this);
        commit();
        if (!me || unit != was) return;
        for (int i = unit + 1; i < int(bits.size()); i++) if (bits[size_t(i)].unit != WORDS) { choose(i); break; }
    }
    void commit() {
        if (typed.empty() || unit < 0) return;
        int v = atoi(typed.c_str());
        const bool brief = typed.size() <= 2;
        typed.clear();
        Civil c = now_();
        const Bit &b = bits[size_t(unit)];
        switch (b.unit) {
            // Two digits are of the years around this one.
            case YEAR: if (brief) { const int now = civilOf(rightNow(), false).y; v += now / 100 * 100; if (v > now + 49) v -= 100; } c.y = v; break;
            case MONTH: if (v) c.mo = v; break;
            case DAY: if (v) c.d = v; break;
            case HOUR: c.h = b.words == L"12" ? v % 12 + (c.h >= 12 ? 12 : 0) : v; break;
            case MINUTE: c.mi = v; break;
            case SECOND: c.s = v; break;
            default: break;
        }
        c.d = std::min(c.d, daysIn(c.y, c.mo));
        show();
        give(c);
    }
    DateArgs args_;
    std::vector<Bit> bits;
    std::string typed, lang;
    int unit = -1;
    float end = 0; // of the words
    bool known = false, inside_ = false;
};

/// The app's node: a field, a calendar, or both with the time below.
struct DatePicker final : Node, access::Speaks {
    DateField *field = nullptr;
    Calendar *calendar = nullptr;
    static constexpr float GAP = 8;
    static bool shows(const DateArgs &a) { return a.look == DateArgs::GRAPHICAL && a.dated(); }
    static bool fields(const DateArgs &a) { return !shows(a) || a.parts == DateArgs::BOTH; }
    /// Under a calendar only the time is a field.
    static DateArgs rest(DateArgs a) { if (shows(a)) a.parts = DateArgs::TIME; return a; }
    static Size natural(Reader r, float room) {
        const DateArgs a = DateArgs::read(r);
        const Size f = fields(a) ? DateField::natural(rest(a), room) : Size{};
        if (!shows(a)) return f;
        return {std::max(Calendar::WIDE, f.w), Calendar::HIGH + (f.h ? GAP + f.h : 0)};
    }
    template <class T> void have(T *&t, bool on) {
        if (on == (t != nullptr)) return;
        if (!on) { putAway(t); t = nullptr; return; }
        t = new T;
        putIn(t, this);
        seat(t);
    }
    void tell(int64_t ms) { Bytes b; b.u32(uint32_t(uint64_t(ms))); b.u32(uint32_t(uint64_t(ms) >> 32)); emit(slot, ON_VALUE, 0, b); }
    void args(Reader r) override {
        const DateArgs a = DateArgs::read(r);
        have(calendar, shows(a));
        have(field, fields(a));
        if (calendar) { calendar->chose = [this, a](Civil c) { const int64_t ms = a.whole(msOf(c, false)); if (ms != a.ms) tell(ms); }; calendar->set(a); }
        if (field) { field->chose = [this](int64_t ms) { tell(ms); }; field->set(rest(a)); }
        lay();
    }
    void setPaint(const VeinPaint &p) override { VeinPaint own = p; own.bg = own.hover = own.border = {}; own.borderWidth = own.radius = 0; Node::setPaint(own); }
    void setFrame(Rect r, bool animate) override { Node::setFrame(r, animate); lay(); }
    void lay() {
        if (calendar) { calendar->dir = dir; calendar->setFrame({(frame.w - Calendar::WIDE) / 2, 0, Calendar::WIDE, Calendar::HIGH}, false); }
        if (!field) return;
        field->dir = dir;
        const float h = metrics(2).height;
        field->setFrame(calendar ? Rect{Calendar::EDGE, Calendar::HIGH + GAP, std::max(frame.w - 2 * Calendar::EDGE, 1.f), h} : Rect{0, 0, frame.w, frame.h}, false);
    }
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_GROUP; }
};

VEIN_LOAD { onNative("date", [] { return new DatePicker; }, DatePicker::natural); }
}
