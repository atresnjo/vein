// Menus the app describes (desktop/menu.blood) and the menu bar. A window here has no bar of its own: Alt or F10 shows the
// menus over its top, Alt with a letter opens one, and their shortcuts work all the time.
#include "menu.h"
#include "words.h"
#include "../access/access.h"
#include "../controls/flyout.h"
#include "../drop/clipboard.h"
#include "../system/system.h"
#include "../text/layout.h"
#include <algorithm>
#include <commctrl.h>
#include <windowsx.h>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace vein::menu {

// ---- What Blood wrote

enum { E_ITEM = 1, E_MENU, E_END, E_LINE, E_HEADER, E_ROLE };
enum { E_CHECKED = 1, E_MIXED = 2, E_DISABLED = 4, E_WINDOWS = 16, E_HELP = 32, E_SETTINGS = 64 };
enum Role : uint32_t { R_ABOUT, R_SERVICES, R_HIDE, R_HIDE_OTHERS, R_SHOW_ALL, R_QUIT, R_UNDO, R_REDO, R_CUT, R_COPY, R_PASTE, R_PASTE_STYLE, R_DELETE, R_SELECT_ALL, R_MINIMIZE, R_ZOOM, R_FULL_SCREEN, R_CLOSE, R_TO_FRONT, R_RECENTS };

struct Entry {
    uint32_t kind = E_ITEM, flags = 0;
    std::string title, chord;
    int index = -1;                // among the app's items, in all submenus together
    std::vector<Entry> in;
    std::function<void()> run;     // for one that did not come from a menu of the app's
};
using Chosen = std::function<void(int)>;

static std::vector<Entry> parse(Reader &r, int &count) {
    std::vector<Entry> all;
    while (r.has() && r.at < r.end) {
        Entry e;
        e.kind = r.u32();
        e.flags = r.u32();
        e.title = r.str();
        e.chord = r.str();
        if (e.kind == E_END) break;
        if (e.kind == E_ITEM) e.index = count++;
        if (e.kind == E_MENU) e.in = parse(r, count);
        all.push_back(std::move(e));
    }
    return all;
}

// ---- What the system does itself

static void about() {
    const App &a = app();
    const std::wstring title = wide(std::string(words::own(words::About))), name = wide(a.name), version = wide(a.build.empty() ? a.version : a.version + " (" + a.build + ")");
    TASKDIALOGCONFIG c{sizeof c};
    c.hwndParent = front() ? front()->hwnd() : nullptr;
    c.hInstance = GetModuleHandleW(nullptr);
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | (rightToLeft() ? TDF_RTL_LAYOUT : 0);
    c.dwCommonButtons = TDCBF_CLOSE_BUTTON;
    c.pszWindowTitle = title.c_str();
    c.pszMainIcon = MAKEINTRESOURCEW(1);
    c.pszMainInstruction = name.c_str();
    c.pszContent = version.c_str();
    TaskDialogIndirect(&c, nullptr, nullptr, nullptr);
}
static void act(uint32_t role) {
    Window *w = front();
    auto type = [&](const char *chord) { return w && chordToFocus(*w, chord); };
    // The keyboard may be in one of the window's panels.
    for (Window *one : windows()) if (one->active()) w = one;
    switch (role) {
        case R_ABOUT: if (!tell("about")) post(about); break;
        case R_QUIT: if (!hooks().mayQuit || hooks().mayQuit()) quit(); break;
        case R_UNDO: type("cmd+z"); break;
        case R_REDO: if (!type("cmd+y")) type("cmd+shift+z"); break;
        case R_CUT: type("cmd+x"); break;
        case R_COPY: type("cmd+c"); break;
        case R_PASTE: type("cmd+v"); break;
        case R_PASTE_STYLE: type("cmd+shift+v"); break;
        case R_DELETE: type("forward"); break;
        case R_SELECT_ALL: type("cmd+a"); break;
        case R_MINIMIZE: actOnFront(0); break;
        case R_ZOOM: actOnFront(2); break;
        case R_FULL_SCREEN: actOnFront(3); break;
        case R_CLOSE: if (Window *f = front()) PostMessageW(f->hwnd(), WM_CLOSE, 0, 0); break;
    }
}
/// How a role shows, or no word when Windows has nothing like it.
static const struct { uint32_t role; words::Own word; const char *chord; bool own; } ROLES[] = {
    // `own`: its shortcut is the menu's to carry out. The others are the focus's, or Windows'.
    {R_ABOUT, words::About, "", false}, {R_QUIT, words::Exit, "alt+f4", false}, {R_UNDO, words::Undo, "cmd+z", false}, {R_REDO, words::Redo, "cmd+y", false},
    {R_CUT, words::Cut, "cmd+x", false}, {R_COPY, words::Copy, "cmd+c", false}, {R_PASTE, words::Paste, "cmd+v", false},
    {R_PASTE_STYLE, words::PastePlain, "cmd+shift+v", false}, {R_DELETE, words::Delete, "forward", false}, {R_SELECT_ALL, words::SelectAll, "cmd+a", false},
    {R_MINIMIZE, words::Minimize, "", false}, {R_ZOOM, words::Maximize, "", false}, {R_FULL_SCREEN, words::FullScreen, "f11", true}, {R_CLOSE, words::Close, "cmd+w", true},
    {R_RECENTS, words::Recents, "", false},
};

/// The files opened last. One that is gone is not looked for: it may be on a drive or a server that takes its time.
static std::vector<Item> recents() {
    std::vector<Item> all;
    for (const std::string &path : sys::recentFiles()) {
        Item i;
        i.title = path.substr(path.find_last_of("\\/") + 1);
        i.run = [path] { sys::mail("opened", sys::list({path}).b); };
        all.push_back(std::move(i));
    }
    if (all.empty()) return all;
    all.push_back(line());
    all.push_back(item(words::own(words::Clear), {}, [] { sys::forgetRecentFiles(); }));
    return all;
}
static std::vector<Item> openWindows() {
    std::vector<Item> all;
    for (Window *w : windows()) {
        if (w->panel() || !IsWindowVisible(w->hwnd())) continue;
        wchar_t name[256];
        GetWindowTextW(w->hwnd(), name, 256);
        Item i;
        i.title = *name ? narrow(name) : app().name;
        if (w == front()) i.mark = CHECK;
        i.run = [h = w->hwnd()] {
            if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
            SetForegroundWindow(h);
        };
        all.push_back(std::move(i));
    }
    return all;
}

// ---- As items

static std::string titleOf(const Entry &e) {
    if (e.kind == E_ITEM && e.title.empty() && e.flags & E_SETTINGS) return words::own(words::Settings);
    if (e.kind != E_MENU) return e.title;
    if (e.title == "app") return app().name;
    if (!e.title.empty()) return e.title;
    return words::own(e.flags & E_WINDOWS ? words::Window : e.flags & E_HELP ? words::Help : words::Edit);
}
/// Something is there for the keys of the Edit menu.
static bool editable() {
    for (Window *w : windows()) if (w->focused() && (w->active() || w == front())) return true;
    return false;
}
static std::vector<Item> built(const std::vector<Entry> &entries, const Chosen &chosen) {
    std::vector<Item> all;
    for (const Entry &e : entries) {
        if (e.kind == E_LINE) { all.push_back(line()); continue; }
        Item i = item(titleOf(e), e.chord);
        if (i.kind == LINE) { all.push_back(std::move(i)); continue; }
        if (e.kind == E_HEADER) i.kind = HEADER;
        else if (e.kind == E_ITEM) {
            i.mark = e.flags & E_MIXED ? DASH : e.flags & E_CHECKED ? CHECK : UNMARKED;
            i.off = e.flags & E_DISABLED;
            if (e.run) i.run = e.run; else i.run = [chosen, n = e.index] { if (chosen) chosen(n); };
        } else if (e.kind == E_MENU) {
            i.opens = true;
            i.off = e.flags & E_DISABLED;
            i.items = built(e.in, chosen);
            if (e.flags & E_WINDOWS) i.fill = [items = i.items] {
                auto all = items, open = openWindows();
                all.push_back(line());
                all.insert(all.end(), open.begin(), open.end());
                return all;
            };
        } else if (e.kind == E_ROLE) {
            auto *r = std::find_if(std::begin(ROLES), std::end(ROLES), [&](auto &r) { return r.role == e.flags; });
            if (r == std::end(ROLES)) continue;
            if (i.title.empty()) i.title = words::own(r->word);
            i.chord = r->chord;
            if (e.flags == R_RECENTS) {
                i.opens = true;
                i.items = recents();
                i.off = i.items.empty();
            } else i.run = [role = e.flags] { act(role); };
            if (e.flags >= R_UNDO && e.flags <= R_SELECT_ALL) i.off = !editable();
        }
        all.push_back(std::move(i));
    }
    tidy(all);
    return all;
}
std::vector<Item> read(Reader &r, const std::function<void(int n)> &chosen) {
    int count = 0;
    return built(parse(r, count), chosen);
}

// ---- The bar's menus

static uint32_t barSlot;               // 0 while the app describes none
static std::vector<Entry> described;

/// The described menus with the app's commands in them.
static std::vector<Entry> barMenus() {
    auto all = described;
    auto is = [](const Entry &top, const std::string &name) {
        if (top.title == name) return true;
        const std::string shows = titleOf(top);
        if (shows == name) return true;
        for (auto word : {words::File, words::Edit, words::Window, words::Help}) if (words::isOwn(word, name)) return words::isOwn(word, shows);
        return false;
    };
    for (const Shortcut &s : shortcuts()) {
        if (s.menu.empty()) continue;
        auto top = std::find_if(all.begin(), all.end(), [&](const Entry &e) { return e.kind == E_MENU && is(e, s.menu); });
        if (top == all.end()) {
            Entry made;
            made.kind = E_MENU;
            made.title = s.menu;
            for (auto word : {words::File, words::Edit, words::Window, words::Help}) if (s.menu == words::own(word) || words::isOwn(word, s.menu)) made.title = words::own(word);
            // File comes right after the app's own menu; others go before Window.
            const bool first = !all.empty() && all[0].title == "app";
            auto place = words::isOwn(words::File, s.menu) ? all.begin() + first
                : std::find_if(all.begin(), all.end(), [](const Entry &e) { return e.flags & (E_WINDOWS | E_HELP) || words::isOwn(words::Window, e.title) || words::isOwn(words::Help, e.title); });
            top = all.insert(place, std::move(made));
        }
        Entry e;
        e.title = s.title;
        e.chord = s.chord;
        e.flags = s.off ? uint32_t(E_DISABLED) : 0;
        e.run = [slot = s.slot, id = Ref(at(s.slot))] { if (id.get()) event(EV_TAP, slot); };
        top->in.push_back(std::move(e));
    }
    all.erase(std::remove_if(all.begin(), all.end(), [](const Entry &e) { return e.kind != E_MENU; }), all.end());
    return all;
}
static void barChosen(int n) { if (barSlot) emit(barSlot, 3301, float(n)); }

/// Carries out the item of the bar that a key is the shortcut of.
static bool pressedIn(const std::vector<Entry> &entries, const Key &k) {
    for (const Entry &e : entries) {
        if (e.kind == E_MENU) { if (!(e.flags & E_DISABLED) && pressedIn(e.in, k)) return true; continue; }
        if (e.flags & E_DISABLED && e.kind == E_ITEM) continue;
        if (e.kind == E_ITEM && !e.chord.empty() && k.is(e.chord)) { barChosen(e.index); return true; }
        if (e.kind == E_ROLE) for (auto &r : ROLES) if (r.role == e.flags && r.own && k.is(r.chord)) { if (!k.repeat) act(r.role); return true; }
    }
    return false;
}

// ---- The strip over the top of the window

class Strip final : public Node, public access::Speaks {
public:
    struct Title { std::vector<Item> items; std::function<std::vector<Item>()> fill; text::Page page; std::string name; bool off = false; float x = 0, w = 0; wchar_t letter = 0; int mark = -1; };
    std::vector<Title> titles;
    int hot = 0;
    bool open = false;
    float width = 0;
    static constexpr float HEIGHT = 36;

    explicit Strip(const std::vector<Entry> &menus) {
        std::wstring used;
        float x = 4;
        for (const Entry &e : menus) {
            Item i = std::move(built({e}, barChosen).at(0));
            Title t;
            t.name = i.title;
            t.items = std::move(i.items);
            t.fill = std::move(i.fill);
            t.off = i.off;
            text::Words w;
            w.text = wide(t.name);
            w.size = 14;
            w.lines = 1;
            // The first letter no menu before it has.
            for (size_t n = 0; n < w.text.size() && t.mark < 0; n++) {
                wchar_t c = w.text[n];
                CharLowerBuffW(&c, 1);
                if (IsCharAlphaNumericW(c) && used.find(c) == used.npos) { t.letter = c; t.mark = int(n); used += c; }
            }
            if (t.mark >= 0) { text::Span s; s.at = uint32_t(t.mark); s.length = 1; s.under = 1; w.spans.push_back(s); }
            t.page = text::set(w, 400, -1);
            t.x = x;
            t.w = t.page.used().w + 20;
            x += t.w;
            titles.push_back(std::move(t));
        }
        width = x + 4;
    }
    Rect rectOf(int n) const { const Title &t = titles[n]; return {rightToLeft() ? frame.w - t.x - t.w : t.x, 0, t.w, frame.h}; }
    int at(Point p) const {
        for (size_t n = 0; n < titles.size(); n++) { const Rect r = rectOf(int(n)); if (p.x >= r.x && p.x < r.x + r.w && p.y >= 0 && p.y < r.h) return int(n); }
        return -1;
    }
    void light(int n) { if (n != hot) { hot = n; redraw(); if (n >= 0) access::highlighted(this, uint32_t(n + 1)); } }
    bool hits(Point p) override { return p.x >= 0 && p.y >= 0 && p.x < frame.w && p.y < frame.h; }
    void draw(Draw &d) override {
        const Look l = look();
        if (l.contrast || !window() || !window()->frosted()) d.dc->FillRectangle(D2D1::RectF(0, 0, frame.w, frame.h), brush(l.solid));
        for (size_t n = 0; n < titles.size(); n++) {
            Title &t = titles[n];
            const Rect r = rectOf(int(n));
            const bool lit = int(n) == hot;
            if (lit) d.dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.x, 4, r.x + r.w, r.h - 4), 4, 4), brush(open ? l.pressed : l.hover));
            const D2D1_COLOR_F c = t.off ? l.faint : l.contrast && lit ? l.hoverText : l.text;
            const auto byte = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
            const uint32_t ink = byte(c.a) << 24 | byte(c.r) << 16 | byte(c.g) << 8 | byte(c.b);
            t.page.draw(d, {r.x + 10, (r.h - t.page.used().h) / 2}, {ink, ink});
        }
    }

    void axAbout(uint32_t part, access::About &a) override {
        if (!part) { a.role = access::R_TOOLBAR; return; }
        if (part > titles.size()) return;
        a.role = access::R_MENU_ITEM;
        a.name = titles[part - 1].name;
        a.disabled = titles[part - 1].off;
        a.popup = a.presses = true;
        a.expanded = open && hot == int(part) - 1 ? 2 : 1;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> all;
        if (!part) for (size_t n = 0; n < titles.size(); n++) all.push_back({uint32_t(n + 1), nullptr});
        return all;
    }
    Rect axPlace(uint32_t part) override { return part && part <= titles.size() ? rectOf(int(part - 1)) : Rect{0, 0, frame.w, frame.h}; }
    uint32_t axFocus() override { return uint32_t(hot + 1); }
    bool axPress(uint32_t part) override;
};
static struct { Window *panel = nullptr, *over = nullptr; Strip *strip = nullptr; bool switches = false; } bar;

static void hideBar() {
    if (!bar.strip) return;
    auto gone = std::exchange(bar, {});
    access::highlighted(nullptr);
    if (gone.strip->open) close();
    putAway(gone.strip);
    closePanel(gone.panel);
}
static bool showBar(Window *host) {
    hideBar();
    if (!host || !host->open()) return false;
    auto menus = barMenus();
    if (menus.empty()) return false;
    controls::flyout::close(); // it hears the keys, too
    bar.over = host;
    bar.strip = new Strip(menus);
    bar.panel = openPanel(host, false, true);
    const float dots = host->scale(), room = host->size().w, width = std::min(bar.strip->width, room);
    // Under the title bar, so that the window's buttons and what the app has there stay.
    const POINT at = host->screen({rightToLeft() ? room - width : 0, host->titleBar()});
    putIn(bar.strip, bar.panel->root());
    bar.strip->setFrame({0, 0, width, Strip::HEIGHT}, false);
    placePanel(bar.panel, {at.x, at.y, at.x + LONG(std::lround(width * dots)), at.y + LONG(std::lround(Strip::HEIGHT * dots))}, dots);
    access::highlighted(bar.strip, 1);
    return true;
}
static void unfold(int n, bool byKey);
static int beside(int n, int by) { const int all = int(bar.strip->titles.size()); return (n + by + all) % all; }
/// Goes on to the next menu, or the one before, and opens it when one was open.
static bool sideways(int by) {
    if (!bar.strip) return false;
    const int n = beside(std::max(bar.strip->hot, 0), rightToLeft() ? -by : by);
    if (bar.strip->open) unfold(n, true); else bar.strip->light(n);
    return true;
}
static int titleAt(POINT p) {
    RECT r;
    if (!bar.panel || !GetWindowRect(bar.panel->hwnd(), &r) || !PtInRect(&r, p)) return -2;
    return bar.strip->at(bar.panel->fromScreen(p));
}
static void unfold(int n, bool byKey) {
    Strip &s = *bar.strip;
    if (n < 0 || n >= int(s.titles.size()) || s.titles[n].off) { if (n >= 0) s.light(n); return; }
    bar.switches = true; // the one that closes for this takes nothing along
    close();
    bar.switches = false;
    s.hot = n;
    s.open = true;
    s.redraw();
    const Rect r = s.rectOf(n);
    const POINT a = bar.panel->screen({r.x, r.y}), b = bar.panel->screen({r.x + r.w, r.y + r.h});
    Where at{bar.panel, {a.x, a.y, b.x, b.y}};
    at.byKey = byKey;
    at.closed = [] { if (bar.strip) { bar.strip->open = false; if (!bar.switches) hideBar(); } };
    at.sideways = sideways;
    at.beyond = [](UINT msg, POINT p) {
        const int n = titleAt(p);
        if (n < 0 || !bar.strip) return false;
        if (msg == WM_MOUSEMOVE) { if (n != bar.strip->hot) unfold(n, false); return true; }
        if (msg == WM_LBUTTONDOWN && n != bar.strip->hot) { unfold(n, false); return true; }
        return msg == WM_LBUTTONUP;
    };
    open(s.titles[n].fill ? s.titles[n].fill() : s.titles[n].items, std::move(at));
}
bool Strip::axPress(uint32_t part) {
    post([n = int(part) - 1, me = this] { if (bar.strip == me) unfold(n, true); });
    return true;
}
static int lettered(const Key &k) {
    if (!bar.strip) return -1;
    const size_t plus = k.chord.rfind('+');
    const std::wstring c = wide(plus == k.chord.npos || k.chord.size() == 1 ? k.chord : k.chord.substr(plus + 1));
    if (c.size() == 1) for (size_t n = 0; n < bar.strip->titles.size(); n++) if (bar.strip->titles[n].letter == c[0]) return int(n);
    return -1;
}

static bool barKey(Window &w, const Key &k) {
    if (isOpen()) return false;
    const bool f = k.vk >= VK_F1 && k.vk <= VK_F24;
    if (bar.strip) {
        const bool right = rightToLeft();
        if (k.vk == VK_ESCAPE || k.vk == VK_F10) hideBar();
        else if (k.vk == VK_LEFT || k.vk == VK_RIGHT) sideways((k.vk == VK_RIGHT) != right ? 1 : -1);
        else if (k.vk == VK_TAB) bar.strip->light(beside(std::max(bar.strip->hot, 0), k.mods & M_SHIFT ? -1 : 1));
        else if (k.vk == VK_DOWN || k.vk == VK_UP || k.vk == VK_RETURN || k.vk == VK_SPACE) unfold(std::max(bar.strip->hot, 0), true);
        else if (const int n = lettered(k); n >= 0) unfold(n, true);
        else if (f || k.mods & (M_CTRL | M_ALT | M_WIN)) { hideBar(); return false; }
        return true;
    }
    if (!f && !(k.mods & (M_CTRL | M_ALT))) return false;
    // A command of the app with the same keys comes first.
    const auto commands = shortcuts();
    if (std::any_of(commands.begin(), commands.end(), [&](const Shortcut &s) { return !s.off && !s.chord.empty() && k.is(s.chord); })) return false;
    if (barSlot && pressedIn(described, k)) return true;
    // Alt with the letter of a menu, unless what has the focus uses it.
    if (k.mods != M_ALT || f || k.chord.size() <= 4 || k.repeat || scripted()) return false;
    if (described.empty() && std::none_of(commands.begin(), commands.end(), [](const Shortcut &s) { return !s.menu.empty(); })) return false;
    if (keyToFocus(w, k)) return true;
    if (!showBar(hostOf(&w))) return false;
    const int n = lettered(k);
    if (n < 0) { hideBar(); return false; }
    unfold(n, true);
    return true;
}
bool barShows() { return bar.strip; }
/// Alt went down and something else with it. Windows only hears of the keys that the app leaves to it, and takes Alt+Left for Alt
/// alone where the app goes back with it.
static bool mixed;
void altUsed() { mixed = true; }
static bool barMessage(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    switch (msg) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            if (wp == VK_MENU) { if (!(lp & 0x40000000)) mixed = false; }
            else mixed = GetKeyState(VK_MENU) & 0x8000;
            break;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
            if (GetKeyState(VK_MENU) & 0x8000) mixed = true;
            break;
    }
    if (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_KEYMENU && !lp && !isOpen()) {
        // Alt or F10 alone.
        result = 0;
        if (std::exchange(mixed, false)) return true;
        if (bar.strip) { hideBar(); return true; }
        return showBar(hostOf(&w));
    }
    if (!bar.strip || isOpen()) return false;
    switch (msg) {
        case WM_MOUSEMOVE: if (&w == bar.panel) { bar.strip->light(bar.strip->at({GET_X_LPARAM(lp) / w.scale(), GET_Y_LPARAM(lp) / w.scale()})); result = 0; return true; } break;
        case WM_LBUTTONDOWN:
            if (&w == bar.panel) { unfold(bar.strip->at({GET_X_LPARAM(lp) / w.scale(), GET_Y_LPARAM(lp) / w.scale()}), false); result = 0; return true; }
            hideBar();
            break;
        case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: if (&w != bar.panel) hideBar(); break;
        case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) post(hideBar); break;
        case WM_MOVE: case WM_SIZE: case WM_DPICHANGED: if (&w == bar.over) post(hideBar); break;
    }
    return false;
}

VEIN_LOAD {
    onSource("menu bar", [](uint32_t slot, Reader r) -> Stop {
        int count = 0;
        barSlot = slot;
        described = parse(r, count);
        // What shows is what was there when it opened; the next time it is the new one.
        return [slot] { if (barSlot == slot) { barSlot = 0; described.clear(); } };
    });
    hooks().key = barKey;
    hooks().message = barMessage;
    hooks().closing = [](Window &w) { if (bar.strip && &w == bar.over) hideBar(); };
}
}
