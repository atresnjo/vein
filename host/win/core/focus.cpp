// The keyboard: which node has it, Tab, the chords views listen for, typed text, and pressing with a key.
#include "core.h"
#pragma comment(lib, "user32.lib")

namespace vein {

// ---- Chords, as `View.keys` writes them

struct Chord { uint32_t mods = 0; std::string key, written; };
static std::string lowered(std::string s) { for (char &c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static Chord parse(std::string_view s) {
    Chord c;
    c.written = std::string(s);
    bool cmd = false, ctrl = false;
    for (;;) {
        size_t plus = s.find('+');
        if (plus == s.npos || plus == 0) break; // "+" itself is a key, and so in "cmd++"
        std::string one = lowered(std::string(s.substr(0, plus)));
        if (one == "cmd") cmd = true;
        else if (one == "ctrl") ctrl = true;
        else if (one == "shift") c.mods |= M_SHIFT;
        else if (one == "alt" || one == "option") c.mods |= M_ALT;
        else if (one == "win") c.mods |= M_WIN;
        else break;
        s.remove_prefix(plus + 1);
    }
    // Ctrl stands for both; where an app tells them apart, the two are Ctrl and Alt.
    if (cmd || ctrl) c.mods |= M_CTRL;
    if (cmd && ctrl) c.mods |= M_ALT;
    // Letters of every script without their case.
    std::wstring w = wide(s);
    if (w.size() == 1) CharLowerBuffW(w.data(), 1);
    c.key = narrow(w);
    return c;
}
static std::vector<Chord> parseAll(std::string_view s) {
    std::vector<Chord> all;
    while (!s.empty()) {
        // A comma ends one, but the first character of a key is never an end.
        size_t cut = s.find(',', s[0] == ',' ? 1 : 0);
        if (cut != s.npos && cut > 0 && s[cut - 1] == '+') cut = s.find(',', cut + 1); // "cmd+,"
        auto one = s.substr(0, cut);
        s.remove_prefix(cut == s.npos ? s.size() : cut + 1);
        while (!one.empty() && one.front() == ' ') one.remove_prefix(1);
        if (!one.empty()) all.push_back(parse(one));
    }
    return all;
}
/// The ways a pressed key can be written: "shift+1" and "!".
using Ways = std::vector<Chord>;
static const char *named(UINT vk) {
    switch (vk) {
        case VK_UP: return "up"; case VK_DOWN: return "down"; case VK_LEFT: return "left"; case VK_RIGHT: return "right";
        case VK_RETURN: return "return"; case VK_SPACE: return "space"; case VK_ESCAPE: return "esc"; case VK_TAB: return "tab";
        case VK_BACK: return "delete"; case VK_DELETE: return "forward"; case VK_HOME: return "home"; case VK_END: return "end";
        case VK_PRIOR: return "pageup"; case VK_NEXT: return "pagedown";
    }
    static const char *const F[] = {"f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23", "f24"};
    return vk >= VK_F1 && vk <= VK_F24 ? F[vk - VK_F1] : nullptr;
}
static uint32_t allMods() { return mods() | ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000 ? uint32_t(M_WIN) : 0u); }
static std::wstring typed(UINT vk, UINT scan, bool shift, bool altGr) {
    BYTE down[256] = {};
    if (shift) down[VK_SHIFT] = 0x80;
    if (altGr) down[VK_CONTROL] = down[VK_MENU] = 0x80;
    wchar_t out[8];
    // Bit 2: the keyboard's own state, a dead key's for one, stays as it is.
    int n = ToUnicodeEx(vk, scan, down, out, 8, 4, GetKeyboardLayout(0));
    return n > 0 ? std::wstring(out, size_t(n)) : n < 0 ? std::wstring(out, 1) : std::wstring();
}
static Ways waysOf(UINT vk, UINT scan, uint32_t m) {
    Ways all;
    if (const char *name = named(vk)) { all.push_back({m, name, {}}); return all; }
    // The right Alt key of many layouts comes as Ctrl and Alt, and types.
    if ((m & (M_CTRL | M_ALT)) == (M_CTRL | M_ALT) && !typed(vk, scan, m & M_SHIFT, true).empty()) return all;
    auto add = [&](uint32_t m, std::wstring key) {
        if (key.empty() || key[0] < ' ') return;
        CharLowerBuffW(key.data(), DWORD(key.size()));
        std::string s = narrow(key);
        for (auto &c : all) if (c.mods == m && c.key == s) return;
        all.push_back({m, s, {}});
    };
    std::wstring plain = typed(vk, scan, false, false);
    add(m, plain);
    if (m & M_SHIFT) add(m & ~uint32_t(M_SHIFT), typed(vk, scan, true, false) == plain ? std::wstring() : typed(vk, scan, true, false));
    // "shift+1" came first; a letter with Shift is only that.
    if (m & M_SHIFT && plain.size() == 1 && IsCharAlphaW(plain[0]) && all.size() > 1) all.resize(1);
    // Where the keys carry another script, a chord with a letter goes by the key's place.
    if (plain.empty() || plain[0] > 127) if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) add(m, std::wstring(1, wchar_t(vk)));
    return all;
}
/// Whether the key writes a character, by itself or with the right Alt key.
static bool writes(UINT vk, UINT scan, uint32_t m) {
    const uint32_t both = M_CTRL | M_ALT;
    if (m & M_WIN || (m & both && (m & both) != both)) return false;
    const std::wstring s = typed(vk, scan, m & M_SHIFT, m & both);
    return !s.empty() && s[0] >= ' ' && s[0] != 0x7F;
}
static const Chord *match(const std::vector<Chord> &wanted, const Ways &ways) {
    for (auto &w : wanted) for (auto &way : ways) if (w.mods == way.mods && w.key == way.key) return &w;
    return nullptr;
}
static std::string written(const Ways &ways, UINT vk) {
    if (ways.empty()) return {};
    const Chord &c = ways.front();
    std::string s;
    if (c.mods & M_CTRL) s += "ctrl+";
    if (c.mods & M_ALT) s += "alt+";
    if (c.mods & M_SHIFT) s += "shift+";
    if (c.mods & M_WIN) s += "win+";
    return s + c.key;
}

bool Key::is(std::string_view chord) const { return match(parseAll(chord), waysOf(vk, scan, mods)) != nullptr; }
Key keyFor(std::string_view chord) {
    const Chord c = parse(chord);
    Key k{0, 0, true, false, c.mods, {}};
    for (UINT vk = 1; vk < 256 && !k.vk; vk++) if (const char *name = named(vk); name && c.key == name) k.vk = vk;
    const std::wstring w = wide(c.key);
    if (!k.vk && w.size() == 1) if (SHORT s = VkKeyScanW(w[0]); s != -1) { k.vk = LOBYTE(s); if (HIBYTE(s) & 1) k.mods |= M_SHIFT; }
    // On a keyboard of another script the key at the letter's place.
    if (!k.vk && w.size() == 1 && ((w[0] >= 'a' && w[0] <= 'z') || (w[0] >= '0' && w[0] <= '9'))) k.vk = w[0] >= 'a' ? w[0] - 32 : w[0];
    k.scan = MapVirtualKeyW(k.vk, MAPVK_VK_TO_VSC);
    k.chord = written(waysOf(k.vk, k.scan, k.mods), k.vk);
    return k;
}

// ---- What nodes ask

struct FocusStop : Extra {
    bool stop = false, automatic = false, trap = false;
    std::vector<Ref> back; // what had the focus when a trap came, then what the traps around that one took it from
    HWND window = nullptr;
    void gone(Node &n) override;
};
struct Keys : Extra { std::vector<Chord> down, up; bool text = false; };
struct Within : Extra { bool asks = false; };

static bool viaKeys;
struct Restore { HWND window; bool key; std::vector<Ref> back; };
static std::vector<Restore> restores; // traps that went
static struct Held { UINT vk = 0; Ref node; } pressed; // a box held down by Space or Return
struct Down { UINT vk; Ways ways; };
static std::vector<Down> downs;
static bool modifiersDown, swallow;

bool focusShows() { return viaKeys; }
void clicked() {
    if (!viaKeys) return;
    viaKeys = false;
    for (Window *w : windows()) setState(w->focused(), S_FOCUSED, false);
}
bool canFocus(Node &n) { return n.focusable() || n.get<FocusStop>(); }
bool takesRows(Node &n, Win &w) {
    // ListBox, Tree, Table, List, Grid. A long list scrolls itself: it has the focus, and its content the role.
    const uint64_t rows = 1ull << 15 | 1ull << 23 | 1ull << 25 | 1ull << 39 | 1ull << 42;
    uint32_t role = n.role;
    if (isScroll(&n) && !role) for (Node *c : n.inside()->children) if (c->role) { role = c->role; break; }
    if (role > 63 || !(rows >> role & 1)) return false;
    Node *now = w.focusedNode.get();
    return !now || now == &n || !isIn(now, &n);
}

// ---- Who has it

static void lightWithin(Node *was, Node *now) {
    auto turn = [](Node *n, bool on) {
        if (hasLooks(*n) || n->get<Within>()) setState(n, S_WITHIN, on);
        if (Within *e = n->get<Within>(); e && e->asks) emit(n->slot, 7301, on);
    };
    for (Node *n = was; n; n = n->outward()) if (!isIn(now, n)) turn(n, false);
    for (Node *n = now; n; n = n->outward()) if (!isIn(was, n)) turn(n, true);
}
void setFocus(Win &w, Node *n, Focused how) {
    if (n && !n->live()) return;
    if (n && !canFocus(*n)) {
        // Blood may name what is around a field: the first in it that takes the keyboard.
        std::vector<Node *> all{n};
        Node *found = nullptr;
        for (size_t i = 0; i < all.size() && !found; i++) {
            if (all[i]->hidden) continue;
            if (canFocus(*all[i])) { found = all[i]; break; }
            Node *in = all[i]->inside();
            all.insert(all.end(), in->children.begin(), in->children.end());
        }
        if (!(n = found)) return;
    }
    const bool keys = how == Focused::Next || how == Focused::Previous;
    if (keys) viaKeys = true; else if (how == Focused::Clicked) viaKeys = false;
    // The window first: a node may hand the keyboard on to a window of its own.
    if (n && GetFocus() != w.window && !scripted()) SetFocus(w.window);
    Node *was = w.focusedNode.get();
    if (was == n) { setState(n, S_FOCUSED, viaKeys); if (n && keys) n->focus(true, how); return; }
    if (pressed.vk) { setState(pressed.node.get(), S_PRESSED, false); pressed = {}; }
    w.focusedNode = Ref(n);
    if (hooks().focused) hooks().focused(w);
    const Ref to(n), left(was);
    lightWithin(was, n);
    // With each of these the app may take it away.
    if ((was = left.get())) { setState(was, S_FOCUSED, false); was->focus(false, how); }
    if ((was = left.get()) && was->get<FocusStop>()) emit(was->slot, 1, 0);
    n = to.get();
    if (!n || w.focusedNode.id != to.id) return;
    setState(n, S_FOCUSED, viaKeys);
    n->focus(true, how);
    if (n->get<FocusStop>()) emit(n->slot, 1, keys ? 2 : 1);
    if (keys) if (Node *still = to.get()) scrollIntoView(still);
}
void windowFocus(Win &w, bool on) {
    if (w.key == on) return;
    w.key = on;
    // The pointer stays where it is: a menu that takes the keyboard does not take it from what it opened from.
    if (!on) { releaseKeys(); cancelPressIn(w); }
    if (hooks().focused) hooks().focused(w);
    Node *n = w.focusedNode.get();
    if (!n) return;
    setState(n, S_FOCUSED, on && viaKeys);
    n->focus(on, Focused::Told);
}
void focusGone(Node &n) {
    // Hearing of it, a part may close a panel.
    for (Window *one : std::vector<Window *>(windows())) {
        auto &w = static_cast<Win &>(*one);
        Node *f = w.focusedNode.get();
        if (!f || !isIn(f, &n)) continue;
        if (n.hidden) { setFocus(w, nullptr, Focused::Told); continue; }
        // It leaves for good, and nobody is there to hear of it but what is around it.
        if (pressed.node.id == f->id) pressed = {};
        lightWithin(f, n.outward());
        f->focus(false, Focused::Told);
        w.focusedNode = {};
        if (hooks().focused) hooks().focused(w);
    }
}
void FocusStop::gone(Node &) {
    if (!trap || !window) return;
    Win *w = winOf(window);
    restores.push_back({window, w && w->key, back});
}
void focusLeaves(Node &n) {
    focusGone(n);
    FocusStop *s = n.get<FocusStop>();
    if (!s || !s->trap) return;
    s->gone(n);
    s->trap = false;
    s->window = nullptr;
}
void focusCommitted() {
    for (Restore &r : std::exchange(restores, {})) {
        Node *n = nullptr;
        for (size_t i = 0; i < r.back.size() && !n; i++) if ((n = r.back[i].get()) && n->leaving) n = nullptr;
        auto *w = n ? static_cast<Win *>(n->window()) : nullptr;
        if (!w) continue;
        // Unless it is somewhere else by now.
        if (w->window != r.window && !r.key) continue;
        if (Node *now = w->focusedNode.get(); now && now != n) continue;
        setFocus(*w, n, Focused::Told);
    }
}

// ---- Tab

static bool traps(Node *n) { FocusStop *s = n->get<FocusStop>(); return n->floats & FLOATS_MODAL || (s && s->trap); }
/// In the order of the tree, and what floats after the node it is open on. A root of that is in the list too: Tab goes on from
/// it while nothing in it has the focus.
static void collect(Node *n, std::vector<Node *> &all, bool root = true) {
    if (n->hidden || n->leaving || (n->floats && !root)) return;
    FocusStop *s = n->get<FocusStop>();
    if (n->floats || (s ? s->stop : n->focusable())) all.push_back(n);
    // A window's toolbar is over its content in more than one way.
    Node *bar = n->host ? n->host->toolbar() : nullptr;
    if (bar) collect(bar, all, false);
    for (Node *c : inReadingOrder(n)) if (c != bar) collect(c, all, false);
    if (hooks().plates) for (Node *plate : hooks().plates(*n)) collect(plate, all);
}
static Node *trapIn(Node *n) {
    // One that is there keeps Tab inside, also before the focus came to it; the last in the tree is on top.
    if (n->hidden || n->leaving) return nullptr;
    auto &all = n->inside()->children;
    for (size_t i = all.size(); i-- > 0;) if (Node *t = trapIn(all[i])) return t;
    FocusStop *s = n->get<FocusStop>();
    return s && s->trap ? n : nullptr;
}
static Node *plateIn(Node *n) {
    if (n->floats) return n;
    for (Node *c : n->children) if (Node *p = plateIn(c)) return p;
    return nullptr;
}
static bool moveFocus(Win &w, Node *from, bool forward) {
    Win *host = hostWin(&w);
    if (!host) host = &w;
    Node *stage = hooks().stage ? hooks().stage(w) : nullptr, *root = nullptr;
    if (!from) {
        root = trapIn(stage && stage->window() == &w ? stage : w.content);
        if (w.floats) from = plateIn(w.content);
    }
    for (Node *n = from; n && !root; n = n->outward()) if (traps(n)) root = n;
    if (stage && !(root && isIn(root, stage))) root = stage;
    if (!root) root = host->content;
    std::vector<Node *> all;
    collect(root, all);
    const int n = int(all.size());
    int i = int(std::find(all.begin(), all.end(), from) - all.begin());
    if (i == n) {
        i = forward ? -1 : 0;
        // From one that is no stop itself Tab goes to the first one in it.
        if (from) for (int j = 0; j < n; j++) if (isIn(all[j], from)) { i = forward ? j - 1 : j; break; }
    }
    for (int k = 0; k < n; k++) {
        i = (i + (forward ? 1 : n - 1)) % n;
        Node *to = all[i];
        if (to->floats && !(to->get<FocusStop>() && to->get<FocusStop>()->stop)) continue;
        auto *in = static_cast<Win *>(to->window());
        if (!in || !in->window) continue;
        const Ref goes(to);
        // Going into a panel, its window keeps the focus for when that closes; one that is left forgets it.
        if (in != &w && !isIn(to, w.content)) setFocus(w, nullptr, Focused::Told);
        if (Node *still = goes.get()) setFocus(*in, still, forward ? Focused::Next : Focused::Previous);
        return true;
    }
    return stage || (root->get<FocusStop>() && root->get<FocusStop>()->trap);
}
void focusNext(Node *from, bool forward) {
    Win *w = from ? static_cast<Win *>(from->window()) : nullptr;
    if (!from) for (Window *one : windows()) if (one->active()) w = static_cast<Win *>(one);
    if (!w && !from) w = static_cast<Win *>(front());
    if (w) moveFocus(*w, from ? from : w->focusedNode.get(), forward);
}

// ---- Commands: shortcuts of the app that no view has to have the focus for

class Command final : public Node {
public:
    std::vector<Chord> chords;
    std::string menu, title;
    bool off = false;
    Command();
    ~Command() override;
    void setText(const VeinText &t) override {
        std::string_view data(reinterpret_cast<const char *>(t.data), t.dataLen); // menu, line feed, shortcut
        size_t cut = data.find('\n');
        chords.clear();
        menu = std::string(data.substr(0, cut));
        title.assign(reinterpret_cast<const char *>(t.text), t.textLen);
        if (cut != data.npos && cut + 1 < data.size()) chords.push_back(parse(data.substr(cut + 1)));
    }
    void setValue(uint32_t, bool disabled) override { off = disabled; }
};
static std::vector<Command *> commands;
Command::Command() { commands.push_back(this); }
Command::~Command() { commands.erase(std::remove(commands.begin(), commands.end(), this), commands.end()); }
std::vector<Shortcut> shortcuts() {
    std::vector<Shortcut> all;
    for (Command *c : commands) if (c->live()) all.push_back({c->slot, c->menu, c->title, c->chords.empty() ? std::string() : c->chords[0].written, c->off});
    return all;
}
static bool runCommand(const Ways &ways, bool modified) {
    for (Command *c : commands) {
        if (c->off || !c->live()) continue;
        const Chord *m = match(c->chords, ways);
        if (!m || bool(m->mods & ~uint32_t(M_SHIFT)) != modified) continue;
        event(EV_TAP, c->slot);
        return true;
    }
    return false;
}

// ---- Keys

static bool hears(Node *n, const Ways &ways) {
    Keys *k = n->get<Keys>();
    const Chord *m = k ? match(k->down, ways) : nullptr;
    if (!m) return false;
    std::string said = m->written;
    emit(n->slot, 2, 0, said);
    return true;
}
static Node *textAround(Node *n) { for (; n; n = n->outward()) if (Keys *k = n->get<Keys>(); k && k->text) return n; return nullptr; }
static bool toFocus(Win &w, const Key &k, const Ways &ways) {
    Node *f = w.focusedNode.get();
    if (!f) return (hooks().selected && hooks().selected(w, k)) || hears(w.content, ways);
    Node *start = f;
    if (f->focusable()) {
        // Text being edited: only what it asks for itself comes before its own keys.
        if (hears(f, ways)) return true;
        if (f->key(k)) return true;
        if (f->types() && writes(k.vk, k.scan, k.mods)) return false;
        start = f->outward();
    }
    if (hooks().selected && hooks().selected(w, k)) return true;
    for (Node *n = start; n; n = n->outward()) if (hears(n, ways)) return true;
    return false;
}
bool keyToFocus(Window &w, const Key &k) { return toFocus(static_cast<Win &>(w), k, waysOf(k.vk, k.scan, k.mods)); }
bool chordToFocus(Window &w, std::string_view chord) { const Key k = keyFor(chord); return k.vk && keyToFocus(w, k); }
/// Asks the app for the context menu around `n`.
static bool menuByKey(Node *n) {
    for (; n; n = n->outward()) if (n->paint.flags & F_MENU) {
        const Ref asked(n);
        event(EV_MENU, n->slot);
        if (Node *still = asked.get(); still && hooks().menu) hooks().menu(*still, true);
        return true;
    }
    return false;
}
/// Whether anything used the key.
static bool keyDown(Win &w, UINT vk, UINT scan, bool repeat) {
    const uint32_t m = allMods();
    Ways ways = waysOf(vk, scan, m);
    if (!repeat) {
        downs.erase(std::remove_if(downs.begin(), downs.end(), [&](auto &d) { return d.vk == vk; }), downs.end());
        downs.push_back({vk, ways});
    }
    const Key key{vk, scan, true, repeat, m, written(ways, vk)};
    if (hooks().key && hooks().key(w, key)) return true;
    if (runCommand(ways, true)) return true;
    if (toFocus(w, key, ways)) return true;
    Node *f = w.focusedNode.get();
    if (f && f->types() && writes(vk, scan, m)) return false;
    if (vk == VK_TAB && !(m & ~uint32_t(M_SHIFT))) return moveFocus(w, f, !(m & M_SHIFT));
    const bool types = f && textAround(f) && !(m & (M_CTRL | M_ALT | M_WIN));
    if ((vk == VK_SPACE || vk == VK_RETURN) && !m && f && f->paint.flags & F_PRESS && !(types && vk == VK_SPACE)) {
        if (repeat || pressed.vk) return true;
        viaKeys = true;
        setState(f, S_FOCUSED | S_PRESSED, true);
        pressed = {vk, Ref(f)};
        return true;
    }
    if (vk == VK_APPS || (vk == VK_F10 && m == M_SHIFT)) {
        return menuByKey(f);
    }
    if (hooks().unused && hooks().unused(w, {vk, scan, true, repeat, m, written(ways, vk)})) return true;
    if (runCommand(ways, false)) return true;
    if (types && vk == VK_SPACE) return false;
    if (f && f->focusable()) return false;
    return scrollKey(w, vk, m);
}
static bool keyUp(Win &w, UINT vk, UINT scan) {
    Ways ways;
    for (size_t i = 0; i < downs.size(); i++) if (downs[i].vk == vk) { ways = std::move(downs[i].ways); downs.erase(downs.begin() + i); break; }
    if (pressed.vk == vk) {
        Node *n = std::exchange(pressed, {}).node.get();
        if (n) { setState(n, S_PRESSED, false); if (n->paint.flags & F_PRESS) event(EV_TAP, n->slot); }
        return true;
    }
    Node *f = w.focusedNode.get();
    if (f && f->focusable() && f->key({vk, scan, false, false, allMods(), written(ways, vk)})) return true;
    if (ways.empty()) return false;
    for (Node *n = f; n; n = n->outward()) if (Keys *k = n->get<Keys>()) if (const Chord *m = match(k->up, ways)) { std::string said = m->written; emit(n->slot, 5000, 0, said); return true; }
    return false;
}
bool keyTo(Window &w, UINT vk, UINT scan, bool down, bool repeat) { return down ? keyDown(static_cast<Win &>(w), vk, scan, repeat) : keyUp(static_cast<Win &>(w), vk, scan); }
void releaseKeys() {
    downs.clear();
    if (pressed.vk) { setState(pressed.node.get(), S_PRESSED, false); pressed = {}; }
    if (std::exchange(modifiersDown, false)) event(EV_CHANGE, 0, 4);
}
static void checkModifiers() {
    const bool now = (GetKeyState(VK_CONTROL) | GetKeyState(VK_MENU)) & 0x8000;
    if (std::exchange(modifiersDown, now) && !now) event(EV_CHANGE, 0, 4);
}
static bool character(Win &w, UINT msg, WPARAM wp, LPARAM lp) {
    static wchar_t high;
    const wchar_t c = wchar_t(wp);
    Node *f = w.focusedNode.get();
    LRESULT ignored;
    if (f && f->message(msg, wp, lp, ignored)) return true;
    if (IS_HIGH_SURROGATE(c)) { high = c; return true; }
    std::wstring s;
    if (IS_LOW_SURROGATE(c)) { if (!high) return true; s += high; }
    high = 0;
    s += c;
    if (c < ' ' || c == 0x7F) return true;
    if (Node *n = textAround(f)) emit(n->slot, 2, 0, "text:" + narrow(s));
    return true;
}
bool keyMessage(Win &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    result = 0;
    const UINT scan = HIWORD(lp) & 0x1FF;
    switch (msg) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN: {
            checkModifiers();
            swallow = false;
            if (wp == VK_PROCESSKEY) return false; // the input method has it
            if (wp == VK_SHIFT || wp == VK_CONTROL || wp == VK_MENU || wp == VK_LWIN || wp == VK_RWIN || wp == VK_PACKET) return false;
            const bool used = keyDown(w, UINT(wp), scan, lp & 0x40000000);
            // Its character is in the queue already.
            swallow = used;
            return used;
        }
        case WM_KEYUP: case WM_SYSKEYUP: { const bool used = keyUp(w, UINT(wp), scan); checkModifiers(); return used; }
        case WM_CHAR: if (std::exchange(swallow, false)) return true; return character(w, msg, wp, lp);
        case WM_SYSCHAR: return std::exchange(swallow, false) || wp != ' '; // the bell for a letter with no menu, else
    }
    // The input method, and what else only text cares for.
    if ((msg >= WM_IME_STARTCOMPOSITION && msg <= WM_IME_KEYLAST) || (msg >= WM_IME_SETCONTEXT && msg <= WM_IME_KEYUP) || msg == WM_INPUTLANGCHANGE || msg == WM_DEADCHAR || msg == WM_UNICHAR)
        if (Node *f = w.focusedNode.get()) return f->message(msg, wp, lp, result);
    return false;
}

VEIN_LOAD {
    onKind(K_COMMAND, [](uint32_t, uint32_t) -> Node * { return new Command; });
    onFacet(3, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) {
            FocusStop *s = n->get<FocusStop>();
            if (!s) return;
            s->gone(*n);
            n->drop<FocusStop>();
            if (Window *w = n->window(); w && w->focused() == n && !n->focusable()) w->focus(nullptr);
            return;
        }
        auto &s = n->ensure<FocusStop>();
        const bool was = s.automatic, trapped = s.trap;
        s.stop = r.flag(); s.automatic = r.flag(); s.trap = r.flag();
        const bool wants = s.automatic && !was, traps = s.trap && !trapped;
        if (wants || traps) afterCommit([ref = Ref(n), wants, traps] {
            Node *n = ref.get();
            Window *w = n ? n->window() : nullptr;
            FocusStop *s = n ? n->get<FocusStop>() : nullptr;
            if (!w || !s) return;
            if (traps && !s->window) {
                s->window = w->hwnd();
                // It may have opened in a panel, from what has the focus under that.
                Node *f = w->focused();
                for (Window *over = w->owner(); !f && over; over = over->owner()) f = over->focused();
                if (f && !isIn(f, n)) {
                    s->back = {Ref(f)};
                    for (Node *t = f->outward(); t; t = t->outward()) if (FocusStop *o = t->get<FocusStop>(); o && o->trap) { s->back.insert(s->back.end(), o->back.begin(), o->back.end()); break; }
                }
            }
            if (wants) w->focus(n);
        });
    });
    onFacet(4, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        auto &k = n->ensure<Keys>();
        k.down = parseAll(r.str());
        k.text = false;
        for (size_t i = 0; i < k.down.size();) if (k.down[i].written == "text") { k.text = true; k.down.erase(k.down.begin() + i); } else i++;
    });
    onFacet(400, [](uint32_t, Node *n, Reader r) { if (n) n->ensure<Keys>().up = parseAll(r.str()); });
    onFacet(641, [](uint32_t, Node *n, Reader r) { if (n) n->ensure<Within>().asks = r.flag(); });
    onCall("tab", [](uint32_t, Reader r) { const bool back = r.flag(); afterCommit([=] { post([=] { focusNext(nullptr, !back); }); }); });
    onCall("blur", [](uint32_t, Reader) { afterCommit([] { post([] { if (Window *w = front()) w->focus(nullptr); }); }); });
}
}
