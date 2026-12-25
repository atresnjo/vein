// VEIN_SCRIPT drives an app by the keys in its source, off the screen, with the verbs the Mac has. What only a part can do to
// its own nodes, that part adds with `onVerb`.
#include "core.h"
#include "../access/access.h"
#include "../drop/clipboard.h"
#include "../system/system.h"
#include <windowsx.h>

namespace vein {

using Verb = std::function<void(const std::vector<std::string> &)>;
static auto &verbs() { static auto &all = *new std::unordered_map<std::string, Verb>; return all; }
void onVerb(std::string_view name, Verb fn) { verbs()[std::string(name)] = std::move(fn); }

static std::vector<std::string> lines;
static size_t line;
static void step();

static std::string rest(const std::string &s, int skip) {
    size_t at = 0;
    for (; skip && at != s.npos; skip--) { at = s.find(' ', at); if (at != s.npos) at++; }
    return at == s.npos ? std::string() : s.substr(at);
}

// ---- What it measures

static double cpuMs() {
    FILETIME made, ended, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) return 0;
    auto ms = [](FILETIME f) { return double(uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 1e4; };
    return ms(kernel) + ms(user);
}
/// Milliseconds since the process began.
static double age() {
    FILETIME made, ended, kernel, user, t;
    GetSystemTimePreciseAsFileTime(&t);
    if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) return 0;
    return double(int64_t(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime) - int64_t(uint64_t(made.dwHighDateTime) << 32 | made.dwLowDateTime)) / 1e4;
}
static struct { uint64_t batches = 0, blood = 0, bloodWorst = 0, apply = 0, applyWorst = 0, bytes = 0; double cpu = 0, wall = 0, first = 0; } spent;
static uint32_t canvases;
void canvasDrawn() { canvases++; }
void frameShown() { if (!spent.first) spent.first = age(); }
static std::string stats() {
    const double each = double(std::max<uint64_t>(spent.batches, 1)) * 1e3;
    char s[512];
    sprintf_s(s, "{\"batches\":%llu,\"blood_avg_us\":%.1f,\"blood_worst_us\":%.1f,\"apply_avg_us\":%.1f,\"apply_worst_us\":%.1f,\"op_bytes\":%llu,\"views\":%zu,\"canvases_drawn\":%u,\"cpu_ms\":%.1f,\"wall_ms\":%.0f,\"first_frame_ms\":%.0f}\n",
        spent.batches, double(spent.blood) / each, double(spent.bloodWorst) / 1e3, double(spent.apply) / each, double(spent.applyWorst) / 1e3, spent.bytes, nodeCount(), canvases, cpuMs() - spent.cpu, age() - spent.wall, spent.first);
    return s;
}
/// Goes through the tree of a window in the order it is read.
static void each(Node &n, const std::function<void(Node &)> &fn) {
    fn(n);
    if (Node *in = n.inside(); in && in != &n) each(*in, fn);
    for (size_t i = 0; i < n.children.size(); i++) each(*n.children[i], fn);
}
/// Scrolls the tallest scroll view a fixed distance per tick and lets `stats` report the cost.
static void bench(int ticks, float points) {
    Node *tallest = nullptr;
    if (Win *w = mainWindow()) each(*w->content, [&](Node &n) { if (isScroll(&n) && (!tallest || scrolled(&n).content.h > scrolled(tallest).content.h)) tallest = &n; });
    if (!tallest || ticks <= 0) { post(step); return; }
    frames([r = Ref(tallest), ticks, points, done = 0](double) mutable {
        Node *n = r.get();
        if (!n || done >= ticks) { post(step); return false; }
        scrollTo(n, {scrolled(n).at.x, float(++done) * points}, false);
        return true;
    });
}

// ---- What it does as the user would. Messages to the window, as they come from the keyboard and the mouse.

static void failed(const std::string &why) { sayPlainly("script: " + why + "\n"); }
/// What has the keyboard, a panel of the app's before the window it is over.
static Win *window() {
    for (Window *w : windows()) if (Win *one = winOf(w->hwnd()); one && one->key && one->focusedNode.get()) return one;
    if (Win *w = mainWindow(); w && w->visible) return w;
    for (Window *w : windows()) if (!w->panel() && w->open()) return winOf(w->hwnd());
    return mainWindow();
}
static access::Words *wordsOf(Node *n) { auto *s = access::speaker(n); return s ? s->axWords() : nullptr; }
static access::Words *text() { Win *w = window(); return w ? wordsOf(w->focused()) : nullptr; }
/// The words of a line from the `from`th on, as they were written.
static std::string joined(const std::vector<std::string> &w, size_t from) {
    std::string s;
    for (size_t i = from; i < w.size(); i++) { if (i > from) s += ' '; s += w[i]; }
    return s;
}
static std::string replaced(std::string s, std::string_view what, std::string_view by) {
    for (size_t at = 0; (at = s.find(what, at)) != s.npos; at += by.size()) s.replace(at, what.size(), by);
    return s;
}
static int number(const std::vector<std::string> &w, size_t i, int none = 0) { return i < w.size() ? atoi(w[i].c_str()) : none; }

/// The keyboard with these keys held, for as long as it lives: `GetKeyState` asks this and not the hand on the real one.
namespace { struct KeysHeld {
    BYTE before[256] = {}, keys[256] = {};
    explicit KeysHeld(uint32_t mods) {
        GetKeyboardState(before);
        memcpy(keys, before, sizeof keys);
        for (int vk : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN, VK_CAPITAL}) keys[vk] = 0;
        if (mods & M_SHIFT) keys[VK_SHIFT] = keys[VK_LSHIFT] = 0x80;
        if (mods & M_CTRL) keys[VK_CONTROL] = keys[VK_LCONTROL] = 0x80;
        if (mods & M_ALT) keys[VK_MENU] = keys[VK_LMENU] = 0x80;
        if (mods & M_WIN) keys[VK_LWIN] = 0x80;
        SetKeyboardState(keys);
    }
    ~KeysHeld() { SetKeyboardState(before); }
}; }
/// A key goes down and up, and what it types follows it, as `TranslateMessage` would have it.
static void strike(Win &w, UINT vk, uint32_t mods) {
    KeysHeld held(mods);
    const HWND h = w.window;
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX), down = mods & M_ALT && !(mods & M_CTRL) ? WM_SYSKEYDOWN : WM_KEYDOWN;
    const LPARAM about = LPARAM(1 | (scan & 0xFF) << 16 | (scan & 0xFF00 ? 1 : 0) << 24 | (down == WM_SYSKEYDOWN ? 1 : 0) << 29);
    SendMessageW(h, down, vk, about);
    if (!IsWindow(h)) return;
    wchar_t typed[8];
    const int n = ToUnicode(vk, scan, held.keys, typed, 8, 4); // 4: a dead key before it is left alone
    for (int i = 0; i < n && IsWindow(h); i++) SendMessageW(h, down == WM_KEYDOWN ? WM_CHAR : WM_SYSCHAR, typed[i], about);
    if (IsWindow(h)) SendMessageW(h, down == WM_KEYDOWN ? WM_KEYUP : WM_SYSKEYUP, vk, about | LPARAM(3u << 30));
}
static void type(const std::vector<std::string> &w) {
    const std::wstring all = wide(replaced(replaced(joined(w, 1), "\\n", "\r"), "\\s", " "));
    for (wchar_t c : all) {
        Win *win = window();
        if (!win) return;
        const SHORT key = VkKeyScanW(c);
        // What this keyboard has no key for comes as an input method sends it.
        if (key == -1 || HIBYTE(key) & 6) SendMessageW(win->window, WM_CHAR, c, 1);
        else strike(*win, LOBYTE(key), HIBYTE(key) & 1 ? M_SHIFT : 0);
    }
}
static void press(Win &w, Point p, UINT msg) { SendMessageW(w.window, msg, msg == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(int(std::lround(p.x * w.dots)), int(std::lround(p.y * w.dots)))); }
static Point through(Node &n, Point p) { return vein::through(n.toWindow(), p); }

/// `focus 0`: the first text that can be edited. `focus VeinCodeView 0`: the first view of that class, which on Windows is the
/// component, field or area that stands for it.
static void focus(const std::vector<std::string> &w) {
    Win *win = window();
    if (!win) return;
    const bool any = w.size() < 3;
    std::string kind = any ? "" : w[1];
    static const std::pair<const char *, const char *> CLASSES[] = {{"VeinField", "field"}, {"VeinAreaView", "area"}, {"VeinCodeView", "code"}, {"VeinTermView", "terminal"}, {"VeinRichView", "rich"}, {"VeinTerminal", "terminal"}};
    for (auto &[mac, own] : CLASSES) if (kind == mac) kind = own;
    std::vector<Node *> all;
    each(*win->content, [&](Node &n) {
        if (any) { auto *t = wordsOf(&n); if (t && t->edits()) all.push_back(&n); }
        else if (kind == n.component || (kind == "field" && n.kind == K_FIELD) || (kind == "area" && n.kind == K_AREA)) all.push_back(&n);
    });
    const int i = number(w, any ? 1 : 2);
    if (i >= 0 && size_t(i) < all.size()) win->focus(all[size_t(i)], Focused::Told);
    else failed("no " + (any ? std::string("text view") : w[1]) + " " + std::to_string(i) + " of " + std::to_string(all.size()));
}
static uint32_t placeIn(access::Words &t, int at) { const int n = int(t.length()); return uint32_t(std::clamp(at < 0 ? n + at + 1 : at, 0, n)); }
static void select(const std::vector<std::string> &w) {
    access::Words *t = text();
    if (!t) { failed("no text has the focus"); return; }
    const uint32_t a = placeIn(*t, number(w, 1)), b = placeIn(*t, number(w, 2, number(w, 1)));
    if (!t->select({std::min(a, b), std::max(a, b) - std::min(a, b)})) failed("the text cannot be selected");
}
/// A press on the focused text at a character, let go at once, so many times in a row, with keys: `click 12 2 cmd`.
static void click(const std::vector<std::string> &w) {
    Win *win = window();
    Node *n = win ? win->focused() : nullptr;
    access::Words *t = wordsOf(n);
    if (!t) { failed("no text has the focus"); return; }
    const uint32_t at = std::min(uint32_t(std::max(number(w, 1), 0)), t->length());
    // The edge of the character before the end, where there is none at it.
    const bool last = at == t->length() && at > 0;
    const auto boxes = t->rects({last ? at - 1 : at, 1});
    if (boxes.empty()) { failed("the character does not show"); return; }
    const Rect r = boxes.front();
    const Point p = through(*n, {last ? r.x + r.w - 1 : r.x + 1, r.y + r.h / 2});
    KeysHeld held(w.size() > 3 && w[3] == "cmd" ? M_CTRL : 0);
    forgetClicks();
    for (int i = std::max(number(w, 2, 1), 1); i > 0 && IsWindow(win->window); i--) { press(*win, p, WM_LBUTTONDOWN); press(*win, p, WM_LBUTTONUP); }
}
/// `pull NAME 120 0`: a press in the middle of the view with that test id, a drag by so many points right and down in eight
/// steps, and the release.
static void pull(const std::vector<std::string> &w) {
    Win *win = window();
    Node *found = nullptr;
    if (win && w.size() > 1) each(*win->content, [&](Node &n) { if (!found && access::aboutOf(&n).test == w[1]) found = &n; });
    if (!found) { failed("nothing has the test id " + (w.size() > 1 ? w[1] : "")); return; }
    const Point p = through(*found, {found->frame.w / 2, found->frame.h / 2});
    const float dx = float(number(w, 2)), dy = float(number(w, 3));
    KeysHeld held(0);
    press(*win, p, WM_LBUTTONDOWN);
    for (int i = 1; i <= 8 && IsWindow(win->window); i++) press(*win, {p.x + dx * float(i) / 8, p.y + dy * float(i) / 8}, WM_MOUSEMOVE);
    if (IsWindow(win->window)) press(*win, {p.x + dx, p.y + dy}, WM_LBUTTONUP);
}
/// `link Read more`: a click on the link with these words.
static void link(const std::vector<std::string> &w) {
    const std::string words = joined(w, 1);
    Win *win = window();
    std::optional<Point> at;
    if (win) each(*win->content, [&](Node &n) {
        auto *s = access::speaker(&n);
        if (!s || at) return;
        for (auto &piece : s->axPieces(0)) {
            if (piece.node || !piece.part) continue;
            access::About a;
            s->axAbout(piece.part, a);
            const Rect r = s->axPlace(piece.part);
            if (a.role == access::R_LINK && a.name == words && r.w > 0) {
                const Point in{r.x + std::min(r.w / 2, 4.f), r.y + std::min(r.h / 2, 8.f)};
                at = through(n, in);
                // A click reaches only what shows.
                if (const float h = win->content->frame.h; (at->y < 0 || at->y > h) && scrollBy(&n, {0, at->y - h / 2})) at = through(n, in);
                return;
            }
        }
    });
    if (!at) { failed("no link reads " + words); return; }
    KeysHeld held(0);
    press(*win, *at, WM_LBUTTONDOWN);
    if (IsWindow(win->window)) press(*win, *at, WM_LBUTTONUP);
}

// ---- What it writes down

static void toFile(const std::string &path, std::string_view what) { if (path.empty() || !sys::writeFile(wide(path), what)) failed("could not write " + path); }
static std::string nameOf(const Node &n) { return n.kind == K_FIELD ? "field" : n.kind == K_AREA ? "area" : *n.component ? n.component : n.kind == K_TEXT ? "text" : "view"; }
static void outline(const std::vector<std::string> &w) {
    Win *win = window();
    if (!win) return;
    std::string s;
    char line[96];
    Node *f = win->focused();
    if (access::Words *t = wordsOf(f)) {
        const access::Range r = t->selection();
        sprintf_s(line, " selection {%u, %u}\n<<<", r.at, r.length);
        s += "focus: " + nameOf(*f) + line + (t->secret() ? std::string() : narrow(t->slice({0, t->length()}))) + ">>>\n";
    }
    int i = 0;
    each(*win->content, [&](Node &n) {
        access::Words *t = wordsOf(&n);
        if (!t || !t->edits()) return;
        s += "text " + std::to_string(i++) + (&n == f ? " (focus)" : "") + ": " + (t->secret() ? std::string() : replaced(narrow(t->slice({0, std::min(t->length(), 60u)})), "\n", "|")) + "\n";
    });
    s += access::outlineOf(*win);
    // Then the app's other windows: panels, and those it opened.
    for (Window *one : windows()) if (one != win && one->open()) s += access::outlineOf(*one);
    toFile(joined(w, 1), s);
}
/// The focused text's runs: their letters, font, colors and link.
static void runs(const std::vector<std::string> &w) {
    access::Words *t = text();
    std::string s;
    char part[96];
    auto ink = [&](const char *name, VeinColor c) -> std::string { if (!c.light && !c.dark) return std::string(" ") + name + "=-"; sprintf_s(part, " %s=%08x", name, argb(c)); return part; };
    for (uint32_t at = 0, n = t ? t->length() : 0; at < n;) {
        access::Type y;
        const access::Range r = t->type(at, y);
        const uint32_t end = std::min(std::max(r.end(), at + 1), n);
        s += replaced(narrow(t->slice({at, end - at})), "\n", "\\n") + " [" + narrow(y.family);
        sprintf_s(part, " %.1f", y.size);
        s += part + std::string(y.weight >= 600 ? " bold" : "") + (y.italic ? " italic" : "") + "]" + ink("fg", y.fg) + ink("bg", y.bg) + (y.link.empty() ? "" : " link=" + y.link) + "\n";
        if (y.underlined) s += "    underlined\n";
        if (y.struck) s += "    struck\n";
        if (y.heading) s += "    heading " + std::to_string(y.heading) + "\n";
        if (y.misspelled) s += "    misspelled\n";
        at = end;
    }
    toFile(joined(w, 1), s);
}
/// What the clipboard has, by type, to a file.
static void clip(const std::vector<std::string> &w) {
    std::string s;
    if (board::Now now; now) for (auto &kind : now.kinds()) {
        auto bytes = now.data(kind);
        const bool words = bytes && bytes->find('\0') == bytes->npos && (bytes->empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes->data(), int(bytes->size()), nullptr, 0));
        s += "== " + kind + "\n" + (words ? *bytes : "(data)") + "\n";
    }
    toFile(joined(w, 1), s);
}
/// A type and a file: the clipboard holds that file's text as that type, and nothing else.
static void setClip(const std::vector<std::string> &w) {
    const std::string kind = w.size() > 1 ? w[1] : "public.utf8-plain-text";
    std::string bytes = sys::readFile(wide(joined(w, 2))).value_or("");
    board::Clip c;
    if (kind == "public.utf8-plain-text") c.text = std::move(bytes);
    else if (kind == "public.html") c.html = std::move(bytes);
    else c.data.push_back({kind, std::move(bytes)});
    if (!board::copy(c)) failed("another app has the clipboard");
}

VEIN_LOAD {
    onVerb("type", type);
    onVerb("key", [](auto &w) {
        Win *win = window();
        const Key k = keyFor(joined(w, 1));
        if (!win) return;
        if (k.vk) strike(*win, k.vk, k.mods); else failed("no key " + joined(w, 1));
    });
    onVerb("focus", focus);
    onVerb("sel", select);
    onVerb("click", click);
    onVerb("pull", pull);
    onVerb("link", link);
    onVerb("dark", [](auto &w) { Bytes b; b.u32(w.size() > 1 && w[1] == "off" ? 1 : 2); b.u32(0); tell("appear", b); });
    onVerb("ax", outline);
    onVerb("runs", runs);
    onVerb("clip", clip);
    onVerb("setclip", setClip);
    onVerb("resetstats", [](auto &) { spent.batches = spent.blood = spent.bloodWorst = spent.apply = spent.applyWorst = spent.bytes = 0; spent.cpu = cpuMs(); spent.wall = age(); canvases = 0; });
    onVerb("stats", [](auto &w) { if (w.size() > 1) toFile(joined(w, 1), stats()); else sayPlainly(stats()); });
    hooks().round = [](std::string_view, uint64_t blood, uint64_t apply, uint64_t bytes) {
        spent.batches++;
        spent.blood += blood; spent.bloodWorst = std::max(spent.bloodWorst, blood);
        spent.apply += apply; spent.applyWorst = std::max(spent.applyWorst, apply);
        spent.bytes += bytes;
    };
}

// ---- The script

/// Whether the next line follows at once.
static bool carryOut(const std::string &all) {
    std::string verb = all.substr(0, all.find(' ')), key = rest(all, 1), more = rest(all, 2);
    key = key.substr(0, key.find(' '));
    const std::string path = key;
    std::replace(key.begin(), key.end(), '_', ' ');
    static const std::pair<const char *, uint32_t> NAMED[] = {{"tap", EV_TAP}, {"text", EV_TEXT}, {"toggle", EV_TOGGLE}, {"pick", EV_PICK}, {"submit", EV_SUBMIT}, {"drag", EV_DRAG}, {"double", EV_DOUBLE}, {"close", EV_CLOSE}, {"menu", EV_MENU}};
    for (auto &[name, kind] : NAMED) if (verb == name) {
        std::string body(1, char(kind));
        body += key; body += '\0'; body += more;
        event(EV_NAMED, 0, strtof(more.c_str(), nullptr), 0, body);
        return true;
    }
    if (verb == "wait") { after(uint32_t(std::max(atoi(key.c_str()), 0)), step); return false; }
    if (verb == "shot") { if (Win *w = mainWindow()) if (!sys::writeFile(wide(path), picture(*w))) failed("no picture at " + path); }
    else if (verb == "quit") quit();
    else if (verb == "say") sayPlainly(rest(all, 1) + "\n");
    else if (verb == "scrollbench") { bench(atoi(key.c_str()), strtof(more.c_str(), nullptr)); return false; }
    else if (auto v = verbs().find(verb); v != verbs().end()) {
        std::vector<std::string> words;
        for (size_t at = 0; at <= all.size();) { size_t end = std::min(all.find(' ', at), all.size()); words.push_back(all.substr(at, end - at)); at = end + 1; }
        v->second(words);
    } else if (!verb.empty()) failed("no verb " + verb);
    return true;
}
static void step() { while (line < lines.size() && !quitting()) { std::string one = lines[line++]; if (!carryOut(one)) return; } }
void startScript(const std::string &path) {
    auto text = sys::readFile(wide(path));
    if (!text) { log("no script at %s", path.c_str()); return; }
    std::string one;
    for (char c : *text + "\n") if (c == '\n') lines.push_back(std::exchange(one, {})); else if (c != '\r') one += c;
    after(300, step);
}
}
