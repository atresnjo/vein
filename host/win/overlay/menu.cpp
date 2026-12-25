// Drawing the menus, and what the pointer and the keyboard do in them. bar.cpp reads what the app described.
#include "menu.h"
#include "words.h"
#include "../access/access.h"
#include "../picture/picture.h"
#include "../text/layout.h"
#include <algorithm>
#include <shellscalingapi.h>
#include <windowsx.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shcore.lib")

namespace vein::menu {

// ---- The look

static bool contrast() {
    HIGHCONTRASTW h{sizeof h};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof h, &h, 0) && h.dwFlags & HCF_HIGHCONTRASTON;
}
Look look() {
    Look l{};
    l.contrast = contrast();
    if (l.contrast) {
        auto of = [](int which) { const COLORREF c = GetSysColor(which); return D2D1::ColorF(GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f); };
        l.text = l.second = l.danger = l.rule = of(COLOR_WINDOWTEXT);
        l.faint = of(COLOR_GRAYTEXT);
        l.hover = l.pressed = of(COLOR_HIGHLIGHT);
        l.hoverText = of(COLOR_HIGHLIGHTTEXT);
        l.solid = of(COLOR_WINDOW);
        return l;
    }
    l.text = l.hoverText = color({0xE4000000, 0xFFFFFFFF});
    l.second = color({0x9E000000, 0xC5FFFFFF});
    l.faint = color({0x5C000000, 0x5DFFFFFF});
    l.danger = color({0xFFC42B1C, 0xFFFF99A4});
    l.hover = color({0x09000000, 0x0FFFFFFF});
    l.pressed = color({0x06000000, 0x0AFFFFFF});
    l.rule = color({0x0F000000, 0x15FFFFFF});
    l.solid = color({0xFFF9F9F9, 0xFF2C2C2C});
    return l;
}

// ---- Items

Item item(std::string_view title, std::string_view chord, std::function<void()> run) {
    if (title == "-") return line();
    Item i;
    const size_t cut = title.find('|');
    if (cut != title.npos) i.symbol = title.substr(0, cut);
    i.title = title.substr(cut == title.npos ? 0 : cut + 1);
    i.chord = chord;
    i.run = std::move(run);
    return i;
}
void tidy(std::vector<Item> &items) {
    std::vector<Item> kept;
    for (Item &i : items) {
        if (i.kind == LINE && (kept.empty() || kept.back().kind == LINE)) continue;
        // A header with nothing but a line or another header under it.
        if (i.kind != ITEM && !kept.empty() && kept.back().kind == HEADER) kept.pop_back();
        if (i.kind == LINE && (kept.empty() || kept.back().kind == LINE)) continue;
        kept.push_back(std::move(i));
    }
    while (!kept.empty() && kept.back().kind != ITEM) kept.pop_back();
    items = std::move(kept);
}
RECT anchorOf(const Node &n) {
    Window *w = n.window();
    if (!w) return {};
    const Matrix m = n.toWindow();
    RECT all{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
    for (Point p : {Point{0, 0}, Point{n.frame.w, 0}, Point{0, n.frame.h}, Point{n.frame.w, n.frame.h}}) {
        const POINT q = w->screen({p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32});
        all = {std::min(all.left, q.x), std::min(all.top, q.y), std::max(all.right, q.x), std::max(all.bottom, q.y)};
    }
    return all;
}
RECT anchorAtPointer() {
    const POINT p = pointerAt();
    return {p.x, p.y, p.x, p.y};
}

// ---- One list of items, in a panel

// In points, as the flyouts of Windows 11 have them for a mouse.
static const float EDGE = 2, SIDE = 4, ROW = 32, INSET = 2, HEAD = 30, RULE = 5, PAD = 11, GLYPHS = 28, BETWEEN = 24, ARROW = 12, NARROWEST = 96, WIDEST = 456, ZONE = 20;

static text::Page setLine(const std::string &s, float size, uint32_t weight, float room) {
    text::Words w;
    w.text = wide(s);
    std::replace(w.text.begin(), w.text.end(), L'\n', L' ');
    w.size = size;
    w.weight = weight;
    w.lines = 1;
    return text::set(w, room, -1);
}
static void inked(text::Page &p, Draw &d, Point at, D2D1_COLOR_F c) {
    const auto byte = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    // A system color has no alpha at all; one that is all clear is nothing to draw.
    const uint32_t argb = byte(c.a) << 24 | byte(c.r) << 16 | byte(c.g) << 8 | byte(c.b);
    if (argb >> 24) p.draw(d, at, {argb, argb});
}
static void stroke(Draw &d, std::initializer_list<Point> through, D2D1_COLOR_F c, float width = 1.25f) {
    static Com<ID2D1StrokeStyle> round;
    if (!round) gfx().d2dFactory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
    const Point *last = nullptr;
    for (const Point &p : through) { if (last) d.dc->DrawLine({last->x, last->y}, {p.x, p.y}, brush(c), width, round.Get()); last = &p; }
}

class View final : public Node, public access::Speaks {
public:
    struct Row { float y = 0, h = 0; text::Page title, keys; };
    std::vector<Item> items;
    std::vector<Row> rows;
    float full = 0;           // the height of all rows
    float scroll = 0;
    int hot = -1, down = -1;  // highlighted, and pressed
    bool rtl = false;

    void measure(float least) {
        rows.assign(items.size(), {});
        marks = symbols = false;
        float title = 0, keys = 0, arrow = 0, y = EDGE;
        for (Item &i : items) { marks |= i.mark != UNMARKED; symbols |= !i.symbol.empty(); }
        lead = PAD + (marks ? GLYPHS : 0) + (symbols ? GLYPHS : 0);
        for (size_t n = 0; n < items.size(); n++) if (items[n].kind == ITEM) {
            rows[n].keys = setLine(words::keys(items[n].chord), 12, 400, WIDEST);
            if (!items[n].chord.empty()) keys = std::max(keys, rows[n].keys.used().w);
            if (items[n].opens) arrow = ARROW;
        }
        const float after = (keys > 0 ? BETWEEN + keys : 0) + (arrow > 0 ? BETWEEN + arrow : 0) + PAD;
        for (size_t n = 0; n < items.size(); n++) {
            Row &r = rows[n];
            const Item &i = items[n];
            r.y = y;
            r.h = i.kind == ITEM ? ROW : i.kind == LINE ? RULE : HEAD;
            y += r.h;
            if (i.kind == LINE) continue;
            const bool head = i.kind == HEADER;
            r.title = setLine(i.title, head ? 12.f : 14.f, head ? 600 : 400, WIDEST - 2 * SIDE - (head ? 2 * PAD : lead + after));
            title = std::max(title, r.title.used().w + (head ? 2 * PAD - lead - after : 0));
        }
        full = y + EDGE;
        width = std::ceil(std::max(least, std::clamp(2 * SIDE + lead + title + after, NARROWEST, WIDEST)));
    }
    float wide_() const { return width; }
    Rect rowRect(int n) const { return {0, rows[n].y - scroll, frame.w, rows[n].h}; }
    bool takes(int n) const { return n >= 0 && n < int(items.size()) && items[n].kind == ITEM && !items[n].off; }
    int at(Point p) const {
        if (p.x < 0 || p.x >= frame.w || p.y < 0 || p.y >= frame.h) return -1;
        for (size_t n = 0; n < rows.size(); n++) if (p.y + scroll >= rows[n].y && p.y + scroll < rows[n].y + rows[n].h) return int(n);
        return -1;
    }
    bool scrolls() const { return full > frame.h + 0.5f; }
    void scrollBy(float by) {
        const float to = std::clamp(scroll + by, 0.f, std::max(0.f, full - frame.h));
        if (to == scroll) return;
        scroll = to;
        redraw();
    }
    void light(int n) {
        if (hot == n) return;
        hot = n;
        redraw();
        if (n >= 0) access::highlighted(this, uint32_t(n + 1));
    }
    void show(int n) {
        if (n < 0) return;
        const float room = scrolls() ? ZONE : 0;
        if (rows[n].y - scroll < room) scrollBy(rows[n].y - scroll - room);
        else if (rows[n].y + rows[n].h - scroll > frame.h - room) scrollBy(rows[n].y + rows[n].h - scroll - frame.h + room);
    }

    bool hits(Point p) override { return p.x >= 0 && p.y >= 0 && p.x < frame.w && p.y < frame.h; }
    void draw(Draw &d) override {
        const Look l = look();
        Window *w = window();
        if (l.contrast || !w || !w->frosted()) {
            const Rect all{0, 0, frame.w, frame.h};
            d.dc->FillRoundedRectangle(D2D1::RoundedRect(all.d2d(), 8, 8), brush(l.solid));
            d.dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, all.w - 0.5f, all.h - 0.5f), 7.5f, 7.5f), brush(l.rule), 1);
        }
        const bool more = scrolls();
        const float above = more && scroll > 0.5f ? ZONE : 0, below = more && scroll < full - frame.h - 0.5f ? ZONE : 0;
        d.dc->PushAxisAlignedClip(D2D1::RectF(0, above, frame.w, frame.h - below), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (size_t n = 0; n < items.size(); n++) {
            const Rect r = rowRect(int(n));
            if (r.y + r.h > above && r.y < frame.h - below) drawRow(d, l, int(n), r);
        }
        d.dc->PopAxisAlignedClip();
        const float x = frame.w / 2;
        if (above) stroke(d, {{x - 4, 12}, {x, 8}, {x + 4, 12}}, l.second);
        if (below) stroke(d, {{x - 4, frame.h - 12}, {x, frame.h - 8}, {x + 4, frame.h - 12}}, l.second);
    }

    // For assistive technology: part n + 1 is item n.
    void axAbout(uint32_t part, access::About &a) override {
        if (!part) { a.role = access::R_MENU; a.rows = int64_t(items.size()); return; }
        if (part > items.size()) return;
        const Item &i = items[part - 1];
        a.name = i.title;
        a.role = i.kind == LINE ? access::R_SEPARATOR : i.kind == HEADER ? access::R_TEXT : i.mark == DOT ? access::R_MENU_RADIO : i.mark ? access::R_MENU_CHECK : access::R_MENU_ITEM;
        a.hint = words::keys(i.chord);
        a.disabled = i.off;
        a.checked = i.mark == UNMARKED ? 0 : i.mark == DASH ? 3 : 2;
        a.popup = i.opens;
        a.expanded = !i.opens ? 0 : isUnfolded(int(part - 1)) ? 2 : 1;
        a.presses = i.kind == ITEM && !i.off;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> all;
        if (!part) for (size_t n = 0; n < items.size(); n++) all.push_back({uint32_t(n + 1), nullptr});
        return all;
    }
    Rect axPlace(uint32_t part) override { return part && part <= rows.size() ? rowRect(int(part - 1)) : Rect{0, 0, frame.w, frame.h}; }
    uint32_t axFocus() override { return uint32_t(hot + 1); }
    void axGo(uint32_t part) override { if (takes(int(part) - 1)) { light(int(part) - 1); show(hot); } }
    bool axPress(uint32_t part) override;
    bool isUnfolded(int n) const;

private:
    float width = 0, lead = 0;
    bool marks = false, symbols = false;

    void drawRow(Draw &d, const Look &l, int n, Rect r) {
        const Item &i = items[n];
        Row &row = rows[n];
        auto flip = [&](float x, float w) { return rtl ? frame.w - x - w : x; };
        if (i.kind == LINE) {
            // As wide as the menu, a pixel high.
            const float thick = std::max(1.f, std::round(d.scale)) / d.scale, y = std::round((r.y + r.h / 2) * d.scale) / d.scale;
            d.dc->FillRectangle(D2D1::RectF(0, y, frame.w, y + thick), brush(l.rule));
            return;
        }
        const Size t = row.title.used();
        if (i.kind == HEADER) { inked(row.title, d, {flip(SIDE + PAD, t.w), r.y + (r.h - t.h) / 2 + 2}, l.second); return; }
        const bool lit = n == hot && !i.off;
        if (lit) d.dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(SIDE, r.y + INSET, frame.w - SIDE, r.y + r.h - INSET), 4, 4), brush(n == down ? l.pressed : l.hover));
        const D2D1_COLOR_F ink = i.off ? l.faint : l.contrast && lit ? l.hoverText : i.danger ? l.danger : l.text;
        const D2D1_COLOR_F soft = i.off ? l.faint : l.contrast && lit ? l.hoverText : l.second;
        const float mid = r.y + r.h / 2;
        float x = SIDE + PAD;
        if (marks) {
            const float c = flip(x, 16) + 8;
            if (i.mark == CHECK) stroke(d, {{c - 5, mid}, {c - 1.5f, mid + 3.5f}, {c + 5, mid - 3.5f}}, ink);
            else if (i.mark == DASH) stroke(d, {{c - 4, mid}, {c + 4, mid}}, ink);
            else if (i.mark == DOT) d.dc->FillEllipse(D2D1::Ellipse({c, mid}, 2.5f, 2.5f), brush(ink));
            x += GLYPHS;
        }
        if (symbols) {
            if (!i.symbol.empty()) pics::drawSymbol(d, i.symbol, {flip(x, 16), mid - 8, 16, 16}, 14, 400, ink, rtl);
            x += GLYPHS;
        }
        inked(row.title, d, {flip(x, t.w), mid - t.h / 2}, ink);
        float end = frame.w - SIDE - PAD;
        if (i.opens) {
            const float c = flip(end - ARROW, ARROW) + ARROW / 2, way = rtl ? -1.f : 1.f;
            stroke(d, {{c - 2 * way, mid - 4}, {c + 2 * way, mid}, {c - 2 * way, mid + 4}}, soft);
            end -= ARROW + BETWEEN;
        }
        if (!i.chord.empty()) { const Size k = row.keys.used(); inked(row.keys, d, {flip(end - k.w, k.w), mid - k.h / 2}, soft); }
    }
};

// ---- What is open

struct Level {
    Window *panel;
    View *view;
    int from;                      // the row of the level before that it came from
    RECT place{};
};
static std::vector<Level> levels;  // the menu, its submenu, and so on
static Where where;
static Timer waits;                // a submenu that opens, or closes, when the pointer stays
static std::pair<int, int> waitsAt; // for which level and row
static Timer rolls;                // the pointer rests on the arrow of a menu that is too tall
static POINT last;                 // where the pointer was
static bool armed;                 // the button that opened it is held, and has gone on into it
static uint32_t held;              // which one it was: MK_LBUTTON or MK_RBUTTON

bool View::isUnfolded(int n) const {
    for (size_t l = 1; l < levels.size(); l++) if (levels[l - 1].view == this && levels[l].from == n) return true;
    return false;
}
bool isOpen() { return !levels.empty(); }

static void shut(size_t from) {
    cancel(waits); waits = 0;
    cancel(rolls); rolls = 0;
    while (levels.size() > from) {
        Level l = levels.back();
        levels.pop_back();
        putAway(l.view);
        closePanel(l.panel);
    }
}
static void finish(std::function<void()> then) {
    if (levels.empty()) return;
    access::highlighted(nullptr);
    shut(0);
    auto closed = std::move(where.closed);
    where = {};
    armed = false;
    if (closed) closed();
    if (then) then();
}
void close() { finish({}); }

static float dotsAt(HMONITOR m) {
    if (where.over) return where.over->scale();
    UINT x = 96, y = 96;
    GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &x, &y);
    return x / 96.f;
}
/// Makes and places one level. `row` is the item it belongs to, on the screen; null for the menu itself.
static void add(std::vector<Item> items, const RECT *row, int from) {
    Window *over = levels.empty() ? where.over : levels.back().panel;
    const RECT a = row ? *row : where.anchor;
    HMONITOR m = MonitorFromRect(&a, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(m, &info);
    RECT room = info.rcWork;
    if (scripted() && where.over) GetWindowRect(hostOf(where.over) ? hostOf(where.over)->hwnd() : where.over->hwnd(), &room);
    const float dots = dotsAt(m);
    auto px = [&](float points) { return LONG(std::lround(points * dots)); };

    auto *v = new View;
    v->rtl = where.rtl;
    v->items = std::move(items);
    v->measure(row ? 0 : where.width);
    const LONG w = std::min(px(v->wide_()), room.right - room.left), tall = px(v->full);
    LONG h = std::min(tall, room.bottom - room.top - 2 * px(8)), x, y;
    const bool aside = row || where.side == AFTER;
    if (aside) {
        // Beside it, over its edge a little; on the other side when there is no room.
        const LONG lap = row ? px(SIDE) : 0, right = a.right - lap, left = a.left - w + lap;
        const bool fitsRight = right + w <= room.right, fitsLeft = left >= room.left;
        x = where.rtl ? (fitsLeft || !fitsRight ? left : right) : (fitsRight || !fitsLeft ? right : left);
        y = a.top - (row ? px(EDGE) : 0);
    } else {
        const LONG gap = a.right > a.left && where.side != ON ? px(4) : 0;
        const bool atEnd = where.end != where.rtl;
        x = atEnd ? a.right - w : a.left;
        // A menu at a point goes to its other side instead of over it.
        if (a.right == a.left) {
            if (!atEnd && x + w > room.right) x = a.left - w;
            else if (atEnd && x < room.left) x = a.right;
        }
        if (where.side == ON) {
            const int on = std::clamp(where.on, 0, int(v->rows.size()) - 1);
            y = (a.top + a.bottom) / 2 - px(v->rows[on].y + v->rows[on].h / 2);
        } else {
            const LONG under = room.bottom - a.bottom - gap, above = a.top - gap - room.top;
            const bool up = where.side == ABOVE ? above >= h || above > under : under < h && above > under;
            // What does not fit on either side covers the anchor when that is only a point, and scrolls else.
            if (a.bottom > a.top) h = std::min(h, std::max(up ? above : under, px(3 * ROW)));
            y = up ? a.top - gap - h : a.bottom + gap;
        }
    }
    x = std::clamp(x, room.left, std::max(room.left, room.right - w));
    y = std::clamp(y, room.top, std::max(room.top, room.bottom - h));

    Level l{openPanel(over, false, true), v, from, {x, y, x + w, y + h}};
    putIn(v, l.panel->root());
    v->setFrame({0, 0, w / dots, h / dots}, false);
    levels.push_back(l);
    if (!row && where.side == ON) { v->light(where.on); v->show(where.on); }
    placePanel(l.panel, l.place, dots);
    access::changed(v);
}
static int step(View &v, int from, int by) {
    const int n = int(v.items.size());
    for (int k = 0; k < n; k++) {
        from = from < 0 ? (by > 0 ? 0 : n - 1) : (from + by + n) % n;
        if (v.takes(from)) return from;
    }
    return -1;
}

void open(std::vector<Item> items, Where at) {
    close();
    tidy(items);
    // The menu has the pointer from here on, also when a button is still held. The app hears of it, and may close the window.
    if (!items.empty()) cancelPress();
    if (items.empty() || (at.over && !at.over->open())) { if (at.closed) at.closed(); return; }
    where = std::move(at);
    GetCursorPos(&last);
    held = GetKeyState(VK_RBUTTON) & 0x8000 ? MK_RBUTTON : GetKeyState(VK_LBUTTON) & 0x8000 ? MK_LBUTTON : 0;
    armed = false;
    add(std::move(items), nullptr, -1);
    View &v = *levels[0].view;
    if (where.byKey) { v.light(step(v, -1, 1)); v.show(v.hot); }
    // One without a window has the keyboard itself, and hears so that the user went elsewhere.
    if (!where.over && !scripted()) { SetForegroundWindow(levels[0].panel->hwnd()); SetFocus(levels[0].panel->hwnd()); }
}
void change(std::vector<Item> items) {
    if (levels.empty()) return;
    tidy(items);
    if (items.empty()) { close(); return; }
    shut(1);
    View &v = *levels[0].view;
    const int hot = v.hot;
    v.items = std::move(items);
    v.measure(std::max(where.width, v.frame.w));
    v.hot = v.takes(hot) ? hot : -1;
    const float dots = levels[0].panel->scale();
    RECT &r = levels[0].place;
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &info);
    r.right = std::min(info.rcWork.right, r.left + LONG(std::lround(v.wide_() * dots)));
    r.bottom = std::min(info.rcWork.bottom, r.top + LONG(std::lround(v.full * dots)));
    v.setFrame({0, 0, (r.right - r.left) / dots, (r.bottom - r.top) / dots}, false);
    v.scroll = std::clamp(v.scroll, 0.f, std::max(0.f, v.full - v.frame.h));
    placePanel(levels[0].panel, r, dots);
    v.redraw();
    access::changed(&v);
}

// ---- Choosing

static void openRow(size_t level, int n, bool byKey) {
    View &v = *levels[level].view;
    if (!v.takes(n) || !v.items[n].opens) return;
    if (levels.size() > level + 1 && levels[level + 1].from == n) {
        if (byKey) { View &sub = *levels[level + 1].view; if (sub.hot < 0) sub.light(step(sub, -1, 1)); }
        return;
    }
    shut(level + 1);
    auto items = v.items[n].fill ? v.items[n].fill() : v.items[n].items;
    tidy(items);
    if (items.empty()) return;
    v.light(n);
    const float dots = levels[level].panel->scale();
    const RECT &p = levels[level].place;
    const Rect r = v.rowRect(n);
    const RECT row{p.left, p.top + LONG(std::lround(r.y * dots)), p.right, p.top + LONG(std::lround((r.y + r.h) * dots))};
    add(std::move(items), &row, n);
    if (byKey) { View &sub = *levels.back().view; sub.light(step(sub, -1, 1)); sub.show(sub.hot); }
}
static void choose(size_t level, int n, bool byKey) {
    View &v = *levels[level].view;
    if (!v.takes(n)) return;
    if (v.items[n].opens) { openRow(level, n, byKey); return; }
    finish(v.items[n].run);
}
bool View::axPress(uint32_t part) {
    for (size_t l = 0; l < levels.size(); l++) if (levels[l].view == this && takes(int(part) - 1)) {
        // It answers before the menu goes.
        post([l, n = int(part) - 1, view = this] { if (l < levels.size() && levels[l].view == view) choose(l, n, true); });
        return true;
    }
    return false;
}

// ---- The pointer

static int levelAt(POINT p) {
    for (size_t l = levels.size(); l-- > 0;) if (PtInRect(&levels[l].place, p)) return int(l);
    return -1;
}
static Point inLevel(int l, POINT p) {
    const float dots = levels[l].panel->scale();
    return {(p.x - levels[l].place.left + 0.5f) / dots, (p.y - levels[l].place.top + 0.5f) / dots};
}
/// Highlights what the pointer is on, and has submenus follow it after the moment the user set for that.
static void hover(POINT p) {
    const int l = levelAt(p);
    if (l < 0) {
        // The rows that lead to an open submenu stay lit; the last list forgets.
        levels.back().view->light(-1);
        cancel(waits); waits = 0;
        cancel(rolls); rolls = 0;
        return;
    }
    View &v = *levels[l].view;
    const Point at = inLevel(l, p);
    // Over an arrow at its end a tall menu goes on by itself.
    const int roll = !v.scrolls() ? 0 : at.y < ZONE && v.scroll > 0 ? -1 : at.y >= v.frame.h - ZONE && v.scroll < v.full - v.frame.h ? 1 : 0;
    if (!roll) { cancel(rolls); rolls = 0; }
    else if (!rolls) rolls = every(16, [l, roll] { if (l < int(levels.size())) levels[l].view->scrollBy(roll * 5.f); });
    const int n = roll ? -1 : v.at(at), lit = v.takes(n) ? n : -1;
    if (waits && (waitsAt.first != l || waitsAt.second != lit)) { cancel(waits); waits = 0; }
    v.light(lit);
    // In a submenu, the rows it came from are lit again.
    for (int k = l; k > 0; k--) levels[k - 1].view->light(levels[k].from);
    const bool under = levels.size() > size_t(l) + 1, opens = lit >= 0 && v.items[lit].opens;
    if (under) levels.back().view->light(-1);
    if (waits || (under ? levels[l + 1].from == lit : !opens)) return;
    UINT ms = 400;
    SystemParametersInfoW(SPI_GETMENUSHOWDELAY, 0, &ms, 0);
    waitsAt = {l, lit};
    waits = after(ms, [l, lit, view = &v] {
        waits = 0;
        if (l >= int(levels.size()) || levels[l].view != view || view->hot != lit) return;
        if (lit >= 0 && view->items[lit].opens) openRow(l, lit, false); else shut(l + 1);
    });
}
static bool pointed(UINT msg, WPARAM wp, POINT p, LRESULT &result) {
    const int l = levelAt(p);
    if (l < 0 && where.beyond && where.beyond(msg, p)) return true;
    if (levels.empty()) return true;
    switch (msg) {
        case WM_MOUSEMOVE: {
            // Windows says so when nothing moved, too: what the keys lit stays.
            if (p.x == last.x && p.y == last.y) return true;
            const int far_ = std::max(std::abs(p.x - last.x), std::abs(p.y - last.y));
            last = p;
            if (held && wp & held && l >= 0 && far_) armed = true;
            hover(p);
            if (l >= 0 && wp & (MK_LBUTTON | MK_RBUTTON)) { View &v = *levels[l].view; if (v.down != v.hot) { v.down = v.hot; v.redraw(); } }
            return true;
        }
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
            // The press that closes it does nothing else.
            if (l < 0) { close(); return true; }
            last = p;
            armed = true;
            held = 0;
            if (View &v = *levels[l].view; msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
                const int n = v.at(inLevel(l, p));
                v.light(v.takes(n) ? n : -1);
                v.down = v.hot;
                v.redraw();
                if (v.takes(n) && v.items[n].opens) openRow(l, n, false);
            }
            return true;
        case WM_LBUTTONUP: case WM_RBUTTONUP: {
            for (Level &one : levels) if (one.view->down >= 0) { one.view->down = -1; one.view->redraw(); }
            const bool may = std::exchange(armed, false);
            held = 0;
            // Letting go of what opened it is no choice.
            if (may && l >= 0) { const int n = levels[l].view->at(inLevel(l, p)); if (levels[l].view->takes(n) && !levels[l].view->items[n].opens) choose(l, n, false); }
            return true;
        }
        case WM_MOUSEWHEEL: if (l >= 0) levels[l].view->scrollBy(-GET_WHEEL_DELTA_WPARAM(wp) / float(WHEEL_DELTA) * 3 * ROW); return true;
        case WM_MOUSEHWHEEL: result = TRUE; return true;
    }
    return true;
}

// ---- The keyboard

/// Back from a submenu to the item it came from.
static void fold(size_t level) {
    shut(level);
    View &v = *levels.back().view;
    if (v.hot >= 0) access::highlighted(&v, uint32_t(v.hot + 1));
}
static bool typed(const Key &k) {
    if (levels.empty() || !k.down) return false;
    if (k.vk == VK_F4 && k.mods & M_ALT) { close(); return false; }
    const size_t deep = levels.size() - 1;
    View &v = *levels[deep].view;
    const bool plain = !(k.mods & (M_CTRL | M_ALT | M_WIN));
    auto go = [&](int n) { if (n >= 0) { cancel(waits); waits = 0; v.light(n); v.show(n); } };
    const UINT into = where.rtl ? VK_LEFT : VK_RIGHT, out = where.rtl ? VK_RIGHT : VK_LEFT;
    if (k.vk == VK_DOWN) go(step(v, v.hot, 1));
    else if (k.vk == VK_UP) go(step(v, v.hot, -1));
    else if (k.vk == VK_HOME || k.vk == VK_PRIOR) go(step(v, -1, 1));
    else if (k.vk == VK_END || k.vk == VK_NEXT) go(step(v, -1, -1));
    else if (k.vk == VK_TAB) go(step(v, v.hot, k.mods & M_SHIFT ? -1 : 1));
    else if (k.vk == into) { if (v.takes(v.hot) && v.items[v.hot].opens) openRow(deep, v.hot, true); else if (where.sideways) where.sideways(1); }
    else if (k.vk == out) { if (deep) fold(deep); else if (where.sideways) where.sideways(-1); }
    else if (k.vk == VK_ESCAPE) { if (deep) fold(deep); else close(); }
    else if (k.vk == VK_RETURN || k.vk == VK_SPACE) { if (!k.repeat) choose(deep, v.hot, true); }
    else if (k.vk == VK_F10 || k.vk == VK_APPS) { if (!k.repeat) close(); } // still held, it may be what opened the menu
    else if (plain && !k.repeat) {
        // The items that start with the letter: the only one is chosen, of several the next is lit.
        std::wstring c = wide(k.chord.substr(k.chord.rfind('+') == k.chord.npos || k.chord.size() == 1 ? 0 : k.chord.rfind('+') + 1));
        if (c.size() != 1) return true;
        std::vector<int> all;
        for (size_t n = 0; n < v.items.size(); n++) {
            const std::wstring t = wide(v.items[n].title);
            if (v.takes(int(n)) && !t.empty() && CompareStringOrdinal(t.c_str(), 1, c.c_str(), 1, TRUE) == CSTR_EQUAL) all.push_back(int(n));
        }
        if (all.size() == 1) { v.light(all[0]); choose(deep, all[0], true); }
        else if (!all.empty()) { auto next = std::upper_bound(all.begin(), all.end(), v.hot); go(next == all.end() ? all[0] : *next); }
    }
    return true;
}

/// Whether the window is the menu's own, or one under it.
static bool ours(HWND h) {
    if (!h) return false;
    Window *w = Window::of(h);
    for (Level &l : levels) if (l.panel == w && w) return true;
    return w && where.over && hostOf(w) == hostOf(where.over);
}
static bool heard(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    if (levels.empty()) return false;
    const bool panel = std::any_of(levels.begin(), levels.end(), [&](Level &l) { return l.panel == &w; });
    result = 0;
    switch (msg) {
        case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN: case WM_XBUTTONDOWN: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ClientToScreen(w.hwnd(), &p);
            if (msg == WM_MOUSEMOVE && panel) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, w.hwnd(), 0}; TrackMouseEvent(&t); }
            return pointed(msg, wp, p, result);
        }
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: return pointed(msg, wp, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, result);
        case WM_MOUSELEAVE: { POINT p; GetCursorPos(&p); if (panel && levelAt(p) < 0) hover(p); return panel; }
        case WM_SETCURSOR: if (LOWORD(lp) != HTCLIENT) return false; SetCursor(LoadCursorW(nullptr, IDC_ARROW)); result = TRUE; return true;
        // The title bar still does what it does.
        case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: case WM_NCMBUTTONDOWN: close(); return false;
        // Alt and F10 close it, and do not open the bar of menus at once.
        case WM_SYSKEYDOWN: case WM_SYSKEYUP: if (wp == VK_MENU) { if (msg == WM_SYSKEYDOWN && !(lp & 0x40000000)) close(); return true; } return false;
        case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE && !ours(reinterpret_cast<HWND>(lp))) post(close); return false;
        case WM_ACTIVATEAPP: if (!wp) post(close); return false;
        case WM_CAPTURECHANGED: held = 0; return false;
        case WM_MOVE: case WM_SIZE: case WM_DPICHANGED: if (!panel && where.over && &w == hostOf(where.over)) post(close); return false;
        case WM_DISPLAYCHANGE: post(close); return false;
        case WM_SETTINGCHANGE: case WM_THEMECHANGED: for (Level &l : levels) l.view->redraw(); return false;
    }
    return false;
}

VEIN_LOAD {
    hooks().message = heard;
    hooks().key = [](Window &, const Key &k) { return typed(k); };
    hooks().closing = [](Window &w) {
        for (size_t l = 0; l < levels.size(); l++) if (levels[l].panel == &w) return; // it is `shut` that closes it
        if (where.over && (&w == where.over || &w == hostOf(where.over))) close();
    };
}
}
