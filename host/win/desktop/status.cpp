// Adapted from other work and changed; see THIRD_PARTY.md.
// `desktop.status_menu` and its like: icons in the notification area of the taskbar. There is room for a picture alone, so an
// item's title is what the pointer reads on it, and stands in the icon only when it is very short.
#include "desktop.h"
#include "../overlay/menu.h"
#include "../picture/picture.h"
#include <shellscalingapi.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shcore.lib")

namespace vein::desk {

namespace {
enum { ON_MENU = 3301, ON_STATUS = 3302 };
enum { OPENS = 1, TEMPLATE = 2, SHOWS = 8 };
constexpr UINT KEY_SELECT = NIN_SELECT | NINF_KEY;

/// The taskbar has a look of its own, apart from that of windows.
bool darkBar() {
    DWORD light = 0, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return !light;
}
D2D1_COLOR_F inkOfBar() {
    HIGHCONTRASTW h{sizeof h};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof h, &h, 0) && h.dwFlags & HCF_HIGHCONTRASTON) {
        const COLORREF c = GetSysColor(COLOR_WINDOWTEXT);
        return {GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f, 1};
    }
    return darkBar() ? D2D1::ColorF(D2D1::ColorF::White) : D2D1::ColorF(D2D1::ColorF::Black);
}
UINT dotsAt(POINT p) {
    UINT x = 96, y = 96;
    GetDpiForMonitor(MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY), MDT_EFFECTIVE_DPI, &x, &y);
    return x;
}
UINT sent() { static const UINT m = sys::ownMessage(); return m; }

/// The node draws nothing in the window it is described in. What a popover hangs from lies in a panel of the item's own, a
/// pixel at the icon that takes no press.
class StatusItem final : public Node {
public:
    StatusItem() { hidden = true; all().push_back(this); }
    static std::vector<StatusItem *> &all() { static auto &all = *new std::vector<StatusItem *>; return all; }

    Node *inside() override { return under; }
    void args(Reader r) override {
        const std::string wasKey = std::exchange(key, std::string(r.str()));
        const std::string face = title + '\0' + image;
        title = r.str();
        const std::string tip(r.str());
        image = r.str();
        const VeinColor wasTint = std::exchange(tint, r.color());
        const uint32_t was = std::exchange(flags, r.u32());
        menu.assign(reinterpret_cast<const char *>(r.at), r.at && r.at < r.end ? size_t(r.end - r.at) : 0);
        if (scripted()) return;
        if (id && key != wasKey) remove();
        const size_t bar = title.find('|');
        symbol = bar == title.npos ? "" : title.substr(0, bar);
        text = bar == title.npos ? title : title.substr(bar + 1);
        words = wide(text.empty() ? tip.empty() ? app().name : tip : tip.empty() ? text : text + "\n" + tip);
        if (!icon || face != title + '\0' + image || memcmp(&wasTint, &tint, sizeof tint) || (was ^ flags) & TEMPLATE) paint();
        put();
        if (menuOpen) menu::change(items());
        if ((was ^ flags) & SHOWS || (flags & SHOWS && !panel)) shows(flags & SHOWS);
        else if (flags & SHOWS) place();
    }
    void gone() override {
        if (menuOpen) menu::close();
        watch(false);
        remove();
        if (icon) DestroyIcon(std::exchange(icon, nullptr));
        all().erase(std::remove(all().begin(), all().end(), this), all().end());
        // The core destroys `under` with this node, and the panel's end what is in the panel.
        if (panel) {
            auto &in = panel->root()->children;
            in.erase(std::remove(in.begin(), in.end(), under), in.end());
            under->parent = nullptr;
            closePanel(std::exchange(panel, nullptr));
        }
    }

    // ---- The icon

    void paint() {
        const int side = GetSystemMetricsForDpi(SM_CXSMICON, dotsAt({0, 0}));
        const D2D1_COLOR_F plain = inkOfBar();
        const uint32_t c = argb(tint, darkBar());
        const D2D1_COLOR_F ink = c >> 24 ? D2D1::ColorF(c & 0xFFFFFF, (c >> 24) / 255.f) : plain;
        HICON made = nullptr;
        if (!image.empty()) made = iconOfFile(file(image), side, flags & TEMPLATE ? &ink : nullptr);
        const Rect box{0, 0, float(side), float(side)};
        if (!made && !symbol.empty()) made = iconDrawn(side, [&](Draw &d) { pics::drawSymbol(d, symbol, box, side * 0.9f, 400, ink, rightToLeft()); });
        if (const std::wstring w = wide(text); !made && !w.empty() && w.size() <= 3) made = iconDrawn(side, [&](Draw &d) { lettersIn(d, w, box, side * 0.75f, ink); });
        if (!made) made = iconOfApp(side);
        if (HICON old = std::exchange(icon, made)) DestroyIcon(old);
    }
    NOTIFYICONDATAW data() const {
        NOTIFYICONDATAW d{sizeof d};
        d.hWnd = sys::ear();
        d.uID = id;
        return d;
    }
    /// Adds it, or brings it up to date.
    void put(int tries = 0) {
        // Windows remembers by the number where the user wants it.
        if (!id) {
            uint32_t hash = 2166136261u;
            for (unsigned char c : key) hash = (hash ^ c) * 16777619u;
            id = (hash ^ hash >> 16) & 0xFFFF;
            while (!id || std::any_of(all().begin(), all().end(), [&](StatusItem *o) { return o != this && o->id == id; })) id = (id + 1) & 0xFFFF;
        }
        NOTIFYICONDATAW d = data();
        d.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        d.uCallbackMessage = sent();
        d.hIcon = icon;
        wcsncpy_s(d.szTip, words.c_str(), _TRUNCATE);
        if (added && Shell_NotifyIconW(NIM_MODIFY, &d)) return;
        added = Shell_NotifyIconW(NIM_ADD, &d);
        if (added) {
            d.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &d);
        } else if (tries < 5) after(1000, [r = Ref(this), tries] { if (auto *i = static_cast<StatusItem *>(r.get()); i && !i->added) i->put(tries + 1); }); // the taskbar is busy, or not there yet
    }
    void remove() {
        if (!id) return;
        NOTIFYICONDATAW d = data();
        if (std::exchange(added, false)) Shell_NotifyIconW(NIM_DELETE, &d);
        id = 0;
    }
    RECT place_() const {
        NOTIFYICONIDENTIFIER which{sizeof which};
        which.hWnd = sys::ear();
        which.uID = id;
        RECT r;
        if (SUCCEEDED(Shell_NotifyIconGetRect(&which, &r)) && r.right > r.left) return r;
        return menu::anchorAtPointer();
    }
    /// The taskbar may be at the top of the screen, too.
    static bool low(const RECT &r) {
        MONITORINFO m{sizeof m};
        return !GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &m) || r.top + r.bottom > m.rcMonitor.top + m.rcMonitor.bottom;
    }

    // ---- Presses

    std::vector<menu::Item> items() {
        Reader r{reinterpret_cast<const uint8_t *>(menu.data()), reinterpret_cast<const uint8_t *>(menu.data() + menu.size())};
        return menu::read(r, [me = Ref(this)](int n) { if (Node *i = me.get()) emit(i->slot, ON_MENU, float(n)); });
    }
    /// A press on the icon first takes the keyboard from what is open there, which closes that. The same press does not open
    /// it again.
    void closed() {
        const RECT r = place_();
        POINT p;
        if (!GetCursorPos(&p) || !PtInRect(&r, p)) return;
        closedAt = now();
        swallows = GetAsyncKeyState(VK_LBUTTON) & 0x8000;
    }
    void heard(UINT what) {
        const bool byKey = what == KEY_SELECT || (what == WM_CONTEXTMENU && !(GetAsyncKeyState(VK_RBUTTON) & 0x8000) && !pointed());
        switch (what) {
            case WM_LBUTTONDOWN: if (now() - closedAt > 300) swallows = false; return;
            case NIN_SELECT: case WM_CONTEXTMENU: if (std::exchange(swallows, false) || now() - closedAt < 600) return; break;
            case KEY_SELECT: if (now() - std::exchange(keyedAt, now()) < 200) return; break; // Enter comes twice
            default: return;
        }
        const bool other = what == WM_CONTEXTMENU || GetKeyState(VK_CONTROL) & 0x8000;
        if (flags & OPENS || other) if (auto all = items(); !all.empty()) { open(std::move(all), byKey); return; }
        if (!(flags & OPENS)) emit(slot, ON_STATUS, 1);
    }
    bool pointed() const { const RECT r = place_(); POINT p; return GetCursorPos(&p) && PtInRect(&r, p); }
    void open(std::vector<menu::Item> all, bool byKey) {
        menu::Where at;
        at.anchor = place_();
        at.side = low(at.anchor) ? menu::ABOVE : menu::BELOW;
        at.byKey = byKey;
        at.closed = [me = Ref(this), byKey] {
            auto *i = static_cast<StatusItem *>(me.get());
            if (!i) return;
            i->menuOpen = false;
            i->closed();
            // Back to the icon, from where the arrow keys go on.
            if (NOTIFYICONDATAW d = i->data(); byKey) Shell_NotifyIconW(NIM_SETFOCUS, &d);
        };
        menu::open(std::move(all), std::move(at));
        menuOpen = menu::isOpen();
    }

    // ---- The popover

    void place() {
        const RECT r = place_();
        const LONG x = (r.left + r.right) / 2, y = low(r) ? r.top : r.bottom;
        placePanel(panel, {x, y, x + 1, y + 1}, dotsAt({x, y}) / 96.f);
    }
    void shows(bool on) {
        watch(on);
        if (!on) { closed(); return; }
        if (!panel) { panel = openPanel(nullptr, true, false); putIn(under, panel->root()); }
        place();
        // It has the keyboard, once it is there.
        post([me = Ref(this)] { if (auto *i = static_cast<StatusItem *>(me.get())) i->key_(3); });
    }
    void key_(int tries) {
        if (!(flags & SHOWS)) return;
        for (Window *w : windows()) if (w->panel() && w->owner() == panel && w->open()) {
            if (w->active()) return;
            SetForegroundWindow(w->hwnd());
            SetFocus(w->hwnd());
            return;
        }
        if (tries) after(30, [me = Ref(this), tries] { if (auto *i = static_cast<StatusItem *>(me.get())) i->key_(tries - 1); });
    }
    /// The user went to another app. One that did not get the keyboard does not hear of that by itself.
    void watch(bool on) {
        if (!on) { if (hook) UnhookWinEvent(std::exchange(hook, nullptr)); return; }
        if (!hook) hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, [](HWINEVENTHOOK h, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
            for (StatusItem *i : std::vector<StatusItem *>(all())) if (i->hook == h) emit(i->slot, ON_STATUS, 2);
        }, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    /// A press somewhere in this app.
    void pressedIn(Window &w) {
        Window *base = &w;
        while (base->owner()) base = base->owner();
        if (flags & SHOWS && base != panel) emit(slot, ON_STATUS, 2);
    }

    UINT id = 0;
    bool added = false;
private:
    Node *under = new Node;
    Window *panel = nullptr;
    HICON icon = nullptr;
    HWINEVENTHOOK hook = nullptr;
    std::string key, title, symbol, text, image, menu;
    std::wstring words;
    VeinColor tint{};
    uint32_t flags = 0;
    bool menuOpen = false, swallows = false;
    double closedAt = -1e9, keyedAt = -1e9;
};

void again(bool lost) {
    for (StatusItem *i : StatusItem::all()) {
        if (!i->id) continue;
        if (lost) i->added = false;
        i->paint();
        i->put();
    }
}
}

VEIN_LOAD {
    onNative("status item", [] { return new StatusItem; }, [](Reader, float) { return Size{}; });
    sys::onMessage(sent(), [](WPARAM, LPARAM l) -> std::optional<LRESULT> {
        for (StatusItem *i : std::vector<StatusItem *>(StatusItem::all())) if (i->id == HIWORD(l)) { i->heard(LOWORD(l)); break; }
        return 0;
    });
    // Explorer started again, and knows none of them.
    sys::onMessage(RegisterWindowMessageW(L"TaskbarCreated"), [](WPARAM, LPARAM) -> std::optional<LRESULT> { again(true); return std::nullopt; });
    for (UINT m : {WM_SETTINGCHANGE, WM_THEMECHANGED, WM_SYSCOLORCHANGE, WM_DISPLAYCHANGE, WM_DPICHANGED}) sys::onMessage(m, [m](WPARAM, LPARAM l) -> std::optional<LRESULT> {
        static bool soon;
        // Of the settings only the colors matter, and several of these come at once.
        if (StatusItem::all().empty() || soon || (m == WM_SETTINGCHANGE && (!l || wcscmp(reinterpret_cast<const wchar_t *>(l), L"ImmersiveColorSet")))) return std::nullopt;
        soon = true;
        after(100, [] { soon = false; again(false); });
        return std::nullopt;
    });
    hooks().message = [](Window &w, UINT m, WPARAM, LPARAM, LRESULT &) {
        if (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_MBUTTONDOWN || m == WM_NCLBUTTONDOWN || m == WM_NCRBUTTONDOWN)
            for (StatusItem *i : std::vector<StatusItem *>(StatusItem::all())) i->pressedIn(w);
        return false;
    };
    // Else they stay until the pointer goes over them.
    atEnd([] { for (StatusItem *i : StatusItem::all()) i->remove(); });
}
}
