// The elements assistive technology meets, and what they are called, from the tree of nodes: the same rules as
// host/shared/access.blood has for the Mac and iOS.
#include "tree.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>

namespace vein::access {

// ---- What Blood said

const Said *saidOf(const Node *n) { return n ? n->get<Said>() : nullptr; }
Speaks *speaker(Node *n) { return dynamic_cast<Speaks *>(n); }

static auto &tags() { static auto &all = *new std::unordered_map<uint64_t, Ref>; return all; }
Node *tagged(uint64_t tag) {
    if (!tag) return nullptr;
    auto i = tags().find(tag);
    Node *n = i == tags().end() ? nullptr : i->second.get();
    if (!n) { if (i != tags().end()) tags().erase(i); return nullptr; }
    const Said *s = saidOf(n);
    return s && s->tag == tag && n->window() ? n : nullptr;
}

bool taps(const Node *n) { return n->paint.flags & (F_TAP | F_PRESS); }
bool hiddenHere(const Node *n) {
    if (n->hidden || n->leaving || n->fade <= 0 || n->pose.back) return true;
    const Said *s = saidOf(n);
    return s && s->flags & SAID_HIDDEN;
}
bool hiddenIn(const Node *n) {
    for (; n; n = n->parent) if (hiddenHere(n)) return true;
    return false;
}

static uint32_t roleOfKind(const Node *n) {
    switch (n->kind) {
        case K_BUTTON: return R_BUTTON;
        case K_FIELD: case K_AREA: return R_FIELD;
        case K_SWITCH: return R_SWITCH;
        case K_SPINNER: return R_PROGRESS;
        case K_SEGMENTS: return R_RADIO_GROUP;
        case K_TABS: return R_TAB_LIST;
    }
    return R_NONE;
}
static uint32_t roleWith(Node *n, const Said *s, const About &own) {
    if (s && s->role) return s->role;
    // A picture or a symbol that nobody described is decoration.
    const bool named = !own.name.empty() || (s && !s->label.empty());
    if (own.role && (own.role != R_IMAGE || named)) return own.role;
    if (taps(n)) return R_BUTTON;
    if (uint32_t r = roleOfKind(n)) return r;
    if (s && (!s->label.empty() || s->one || !s->actions.empty())) return n->kind == K_CANVAS || n->kind == K_ICON ? R_IMAGE : R_GROUP;
    if (isScroll(n)) { auto [x, y] = scrollWays(n); if (x || y) return R_PANE; }
    return R_NONE;
}
uint32_t roleOf(Node *n) {
    const Said *s = saidOf(n);
    if (s && s->role) return s->role;
    About own;
    if (Speaks *k = speaker(n)) k->axAbout(0, own);
    return roleWith(n, s, own);
}

bool listsCaption(Window &w) { return w.titleButtons() > 0 && !(GetWindowLongPtrW(w.hwnd(), GWL_STYLE) & WS_SYSMENU); }
static UINT commandOf(Window &w, uint32_t part) { return part == CAPTION ? SC_MINIMIZE : part > CAPTION + 1 ? SC_CLOSE : IsZoomed(w.hwnd()) ? SC_RESTORE : SC_MAXIMIZE; }
static About captionOf(Window &w, uint32_t part) {
    About b;
    b.role = R_BUTTON;
    b.presses = true;
    const UINT id = commandOf(w, part);
    const HMENU menu = GetSystemMenu(w.hwnd(), FALSE);
    const LONG_PTR style = GetWindowLongPtrW(w.hwnd(), GWL_STYLE);
    b.disabled = id == SC_CLOSE ? GetMenuState(menu, id, MF_BYCOMMAND) & MF_GRAYED : !(style & (id == SC_MINIMIZE ? WS_MINIMIZEBOX : WS_MAXIMIZEBOX));
    // What the window's menu calls it, in the user's language, without its keys: "Mi&nimize", "&Close\tAlt+F4", "閉じる(&C)".
    wchar_t text[128] = {};
    GetMenuStringW(menu, id, text, int(std::size(text)), MF_BYCOMMAND);
    std::wstring name(text, wcscspn(text, L"\t"));
    if (const size_t at = name.find(L"(&"); at != std::wstring::npos) name.erase(at, name.find(L')', at) - at + 1);
    std::erase(name, L'&');
    b.name = narrow(name);
    return b;
}

About about(At a) {
    About b;
    if (!a.node) return b;
    if (isCaption(a.part)) return a.node->window() ? captionOf(*a.node->window(), a.part) : b;
    const Said *s = saidOf(a.node);
    if (a.part >= ACTION) {
        const uint32_t i = a.part - ACTION;
        b.role = R_BUTTON;
        b.presses = true;
        if (s && i < s->actions.size()) b.name = s->actions[i];
        b.disabled = !s || s->flags & SAID_DISABLED;
        return b;
    }
    Speaks *k = speaker(a.node);
    if (k) k->axAbout(a.part, b);
    if (a.part) return b;
    b.role = roleWith(a.node, s, b);
    b.presses = b.presses || taps(a.node);
    if (!s) return b;
    if (!s->label.empty()) b.name = s->label;
    if (!s->value.empty()) b.value = s->value;
    if (!s->hint.empty()) b.hint = s->hint;
    if (!s->more.empty()) b.more = s->more;
    if (!s->test.empty()) b.test = s->test;
    if (s->checked) b.checked = s->checked;
    if (s->expanded) b.expanded = s->expanded;
    if (s->level) b.level = s->level;
    b.selected = b.selected || s->flags & SAID_SELECTED;
    b.disabled = b.disabled || s->flags & SAID_DISABLED;
    b.busy = b.busy || s->flags & SAID_BUSY;
    b.invalid = b.invalid || s->invalid;
    b.popup = b.popup || s->popup;
    b.one = b.one || s->one;
    b.steps = b.steps || s->steps;
    if (s->max > s->min) { b.min = s->min; b.max = s->max; b.now = s->now; }
    else if (s->steps && !(b.max > b.min)) b.now = s->now;
    if (s->row >= 0) { b.row = s->row; b.col = s->col; }
    if (s->rows || s->cols) { b.rows = s->rows; b.cols = s->cols; }
    return b;
}
About aboutOf(Node *n) { return about({n, 0}); }

// ---- What is one element with what is in it

static bool isOne(Node *n) {
    if (const Said *s = saidOf(n); s && s->one) return true;
    About own;
    if (Speaks *k = speaker(n)) k->axAbout(0, own);
    return own.one;
}
static bool folds(Node *n) {
    const uint32_t r = roleOf(n);
    return in(r, PRESSED) || (taps(n) && !in(r, HOLDING | CELLS)) || isOne(n);
}
static bool isControl(Node *n) {
    const uint32_t r = roleOf(n);
    if (in(r, PRESSED | TYPED) || taps(n)) return true;
    if (const Said *s = saidOf(n); s && s->steps) return true;
    return speaker(n) && !in(r, bit(R_NONE) | bit(R_TEXT) | bit(R_IMAGE) | bit(R_HEADING) | bit(R_GROUP) | bit(R_STATUS) | bit(R_PANE));
}
static bool isText(Node *n, std::string *words = nullptr) {
    Speaks *k = speaker(n);
    if (!k) return false;
    About own;
    k->axAbout(0, own);
    if (own.role != R_TEXT) return false;
    if (words) *words = std::move(own.name);
    return true;
}
static bool isElement(Node *n) {
    const uint32_t r = roleOf(n);
    if (r == R_NONE) return false;
    // A text without words is nothing to stop at.
    std::string words;
    const Said *s = saidOf(n);
    return r != R_TEXT || !isText(n, &words) || !words.empty() || (s && !s->label.empty());
}

// ---- Words

/// The words in `n`, in order. Controls speak for themselves, unless `whole` is for one element.
static void gather(Node *n, bool whole, std::vector<std::string> &all) {
    static const size_t MOST = 400;
    for (Node *c : std::vector<Node *>(n->inside()->children)) {
        if (all.size() >= MOST) return;
        if (hiddenHere(c) || (isControl(c) && !whole)) continue;
        const Said *s = saidOf(c);
        std::string text;
        if (s && !s->label.empty()) text = s->label;
        else if (!isText(c, &text)) {
            if (Speaks *k = speaker(c)) { About own; k->axAbout(0, own); text = own.name; }
            if (text.empty()) gather(c, whole, all);
        }
        if (!text.empty()) all.push_back(std::move(text));
        if (s && !s->value.empty() && !in(s->role, TYPED)) all.push_back(s->value);
    }
}
std::vector<std::string> wordsIn(Node *n) {
    std::vector<std::string> all;
    gather(n, isOne(n) || roleOf(n) == R_HEADING, all);
    return all;
}
static std::string joined(const std::vector<std::string> &all) {
    std::string s;
    for (auto &one : all) if (!one.empty()) { if (!s.empty()) s += ", "; s += one; }
    return s;
}
std::string nameOf(At a) {
    if (!a.node) return {};
    About b = about(a);
    if (!b.name.empty() || a.part) return b.name;
    if (b.role == R_ROW) {
        std::vector<std::string> cells;
        for (At c : childrenOf(a)) if (c.node != a.node) cells.push_back(nameOf(c));
        return joined(cells);
    }
    if (isText(a.node) || (in(b.role, HOLDING | RANGED | TYPED) && !folds(a.node))) return {};
    return joined(wordsIn(a.node));
}
std::string nameOf(Node *n) { return nameOf(At{n, 0}); }
std::string moreOf(At a) {
    if (const Said *s = a.part ? nullptr : saidOf(a.node)) if (Node *n = tagged(s->about)) if (std::string words = nameOf(At{n, 0}); !words.empty()) return words;
    return about(a).more;
}
std::string readAloud(Node *n) {
    const About b = aboutOf(n);
    return joined({nameOf(At{n, 0}), b.value, moreOf({n, 0}), b.hint});
}

// ---- The tree

static void add(Node *c, std::vector<At> &out);
static void addPieces(Node *n, uint32_t part, std::vector<At> &out, std::vector<Node *> *named, bool onlyControls = false) {
    Speaks *k = speaker(n);
    if (!k) return;
    for (const Piece &p : k->axPieces(part)) {
        if (p.node) { if (named) named->push_back(p.node); if (!onlyControls) add(p.node, out); continue; }
        if (!p.part) continue;
        if (onlyControls) { About b; k->axAbout(p.part, b); if (!in(b.role, PRESSED | TYPED | RANGED)) continue; }
        out.push_back({n, p.part});
    }
}
static void addInside(Node *n, std::vector<At> &out) {
    std::vector<Node *> named;
    addPieces(n, 0, out, &named);
    for (Node *c : inReadingOrder(n)) if (std::find(named.begin(), named.end(), c) == named.end()) add(c, out);
}
static void add(Node *c, std::vector<At> &out) {
    if (hiddenHere(c)) return;
    if (isElement(c)) out.push_back({c, 0}); else addInside(c, out);
}
/// Of what is read as one, only what can be used is an element of its own: a switch in a row, a link in its words.
static void addControls(Node *n, std::vector<At> &out) {
    addPieces(n, 0, out, nullptr, true);
    for (Node *c : inReadingOrder(n)) {
        if (hiddenHere(c)) continue;
        if (isControl(c)) out.push_back({c, 0}); else addControls(c, out);
    }
}
/// A long list describes its rows in any order.
static void inOrder(std::vector<At> &all) {
    std::vector<std::pair<int64_t, At>> placed;
    for (At a : all) {
        const Said *s = a.part ? nullptr : saidOf(a.node);
        const int64_t at = !s ? -1 : in(s->role, CELLS) ? s->col : s->row;
        if (at < 0) return;
        placed.push_back({at, a});
    }
    std::stable_sort(placed.begin(), placed.end(), [](auto &a, auto &b) { return a.first < b.first; });
    for (size_t i = 0; i < all.size(); i++) all[i] = placed[i].second;
}
std::vector<At> childrenOf(At a) {
    std::vector<At> all;
    if (!a.node || a.part >= ACTION) return all;
    if (a.part) { addPieces(a.node, a.part, all, nullptr); return all; }
    if (!isOne(a.node)) { if (folds(a.node)) addControls(a.node, all); else { addInside(a.node, all); inOrder(all); } }
    if (const Said *s = saidOf(a.node))
        // The first is what Escape does, the second a gesture of the iPhone.
        for (size_t i = 0; i < s->actions.size(); i++) if (s->actions[i] != "escape" && s->actions[i] != "magic tap") all.push_back({a.node, ACTION + uint32_t(i)});
    return all;
}
/// What of a window can be used now. Under a modal overlay that is only what lies above it, from `first` on in its root;
/// false when the overlay is a panel over all of it.
static bool usable(Window &w, Node *&first) {
    first = nullptr;
    Node *top = hooks().stage ? hooks().stage(w) : nullptr;
    if (!top || !(top->floats & FLOATS_MODAL)) return true;
    if (Window *its = top->window(); its != &w) return !its || w.panel();
    for (Node *n = top; n; n = n->parent) if (n->parent == w.root()) first = n;
    return true;
}
std::vector<At> childrenOf(Window &w) {
    std::vector<At> all;
    Node *root = w.root(), *first;
    if (!root || !usable(w, first)) return all;
    if (listsCaption(w)) for (uint32_t i = 0; i < CAPTIONS; i++) all.push_back({root, CAPTION + i});
    bool on = !first;
    Node *bar = w.toolbar();
    if (bar && on) add(bar, all);
    for (Node *c : root->inside()->children) if ((on = on || c == first) && c != bar) add(c, all);
    return all;
}

struct Met { Node *self = nullptr, *around = nullptr; bool hidden = false; };
/// The element a node is, or is read with, and the one around that.
static Met meet(Node *n) {
    std::vector<Node *> chain;
    for (; n; n = n->parent) chain.push_back(n);
    Met m;
    bool one = false, folding = false;
    for (size_t i = chain.size(); i-- > 0;) {
        Node *v = chain[i];
        if (hiddenHere(v)) { m.hidden = true; return m; }
        if (i + 1 == chain.size() || one || !(folding ? isControl(v) : isElement(v))) continue;
        m.around = m.self;
        m.self = v;
        one = isOne(v);
        folding = folds(v);
    }
    return m;
}
Node *elementOf(Node *n) { const Met m = meet(n); return m.hidden ? nullptr : m.self; }

/// The part of `holder` that `n`, which lies in it, belongs to.
static uint32_t partWith(Speaks *k, Node *n, uint32_t part, int deep = 0) {
    for (const Piece &p : k->axPieces(part)) {
        if (p.node) { for (Node *v = n; v; v = v->parent) if (v == p.node) return part; }
        else if (p.part && deep < 8) if (uint32_t found = partWith(k, n, p.part, deep + 1)) return found;
    }
    return 0;
}
At parentOf(At a) {
    if (!a.node) return {};
    if (a.part >= ACTION) return {a.node, 0};
    if (a.part) {
        if (uint32_t p = speaker(a.node) ? speaker(a.node)->axAround(a.part) : 0) return {a.node, p};
        return {meet(a.node).self, 0};
    }
    // One that is no element answers for itself while a screen reader still has it.
    const Met m = meet(a.node);
    Node *up = m.self == a.node ? m.around : m.self;
    if (!up) return {};
    if (Speaks *k = speaker(up)) return {up, partWith(k, a.node, 0)};
    return {up, 0};
}
At around(At a, uint64_t roles) {
    while ((a = parentOf(a))) if (in(about(a).role, roles)) return a;
    return {};
}
std::vector<At> inside(At a, uint64_t roles, uint64_t past) {
    std::vector<At> found;
    for (At c : childrenOf(a)) {
        const uint32_t r = c.part ? about(c).role : roleOf(c.node);
        if (in(r, roles)) found.push_back(c);
        else if (!in(r, past) && c.part < ACTION) { auto more = inside(c, roles, past); found.insert(found.end(), more.begin(), more.end()); }
    }
    return found;
}
bool isChosen(At a) {
    const About b = about(a);
    if (b.selected || (b.checked == 2 && in(b.role, bit(R_RADIO) | bit(R_TAB) | bit(R_MENU_RADIO)))) return true;
    // What is highlighted in a list under a field is what the field would take.
    for (Window *w : all()) if (Node *f = w->focused(); f && activeOf(f) == a.node && !a.part && in(roleOf(f), TYPED)) return true;
    return false;
}
std::vector<At> chosenIn(At holder) {
    std::vector<At> found;
    for (At a : inside(holder, CHOSEN, CHOOSING)) {
        if (isChosen(a)) found.push_back(a);
        // Rows hold cells, which can be chosen themselves.
        else if (roleOf(a.node) == R_ROW && !a.part) for (At c : inside(a, CHOSEN, CHOOSING)) if (isChosen(c)) found.push_back(c);
    }
    return found;
}

// ---- Tables

static void sorted(std::vector<At> &all, At holder, bool cols) {
    const Said *s = saidOf(holder.node);
    const bool turned = cols && s && s->flags & SAID_FROM_RIGHT;
    struct One { At at; int64_t said; float spot; };
    std::vector<One> known;
    bool numbered = true;
    for (At a : all) {
        const About b = about(a);
        const Rect r = placeOf(a);
        const int64_t n = cols ? b.col : b.row;
        numbered = numbered && n >= 0;
        known.push_back({a, n, turned ? -r.x : cols ? r.x : r.y});
    }
    std::stable_sort(known.begin(), known.end(), [&](const One &a, const One &b) { return numbered ? a.said < b.said : a.spot < b.spot; });
    for (size_t i = 0; i < all.size(); i++) all[i] = known[i].at;
}
std::vector<At> rowsOf(At table) { auto all = inside(table, bit(R_ROW), TABLES); sorted(all, table, false); return all; }
std::vector<At> cellsOf(At row) { auto all = inside(row, CELLS, TABLES); sorted(all, row, true); return all; }
static int64_t indexIn(At a, const std::vector<At> &all) { auto i = std::find(all.begin(), all.end(), a); return i == all.end() ? 0 : i - all.begin(); }
int64_t rowAt(At row, At table) { const int64_t n = about(row).row; return n >= 0 ? n : indexIn(row, rowsOf(table)); }
int64_t colAt(At cell, At row) { const int64_t n = about(cell).col; return n >= 0 ? n : indexIn(cell, cellsOf(row)); }
int64_t rowCount(At table) { const int64_t n = about(table).rows; return n > 0 ? n : int64_t(rowsOf(table).size()); }
int64_t colCount(At table) {
    int64_t n = about(table).cols;
    if (n > 0) return n;
    n = 0;
    for (At r : rowsOf(table)) n = std::max(n, int64_t(cellsOf(r).size()));
    return n;
}
At cellAt(At table, int64_t row, int64_t col) {
    for (At r : rowsOf(table)) if (rowAt(r, table) == row) for (At c : cellsOf(r)) if (colAt(c, r) == col) return c;
    return {};
}

// ---- Windows

/// On the root of a window that UI Automation knows.
struct Rooted : Extra {
    uint64_t id = 0;
    void gone(Node &) override;
    ~Rooted() override; // that of a panel is destroyed without leaving
};
static auto &roots() { static auto &all = *new std::map<uint64_t, Node *>; return all; }
void Rooted::gone(Node &) { roots().erase(id); }
Rooted::~Rooted() { roots().erase(id); }
void remember(Window &w) {
    Node *root = w.root();
    if (!root || root->get<Rooted>()) return;
    root->ensure<Rooted>().id = root->id;
    roots()[root->id] = root;
}
Window *windowOf(uint64_t root) { auto i = roots().find(root); return i == roots().end() ? nullptr : i->second->host; }
At captionAt(uint64_t root, uint32_t part) { Window *w = windowOf(root); return w ? At{w->root(), part} : At{}; }
std::vector<Window *> known() {
    std::vector<Window *> found;
    for (auto &[id, root] : roots()) if (root->host) found.push_back(root->host);
    return found;
}
std::vector<Window *> all() {
    std::vector<Window *> found = windows();
    for (Window *w : known()) if (std::find(found.begin(), found.end(), w) == found.end()) found.push_back(w);
    return found;
}

// ---- The focus

static Key looked; // what a screen reader was sent to and the keyboard cannot go to
Node *activeOf(const Node *n) {
    const Said *s = saidOf(n);
    return s ? tagged(s->active) : nullptr;
}
At focusIn(Window &w) {
    Node *f = w.focused();
    if (At a = looked.get(); a && a.node->window() == &w && !hiddenIn(a.node)) return a;
    if (!f) return {};
    Node *n = elementOf(f);
    if (!n) return {};
    if (n != f) return {n, 0};
    // A field keeps it: what is typed is read there, and what its list highlights is told as chosen.
    if (Node *active = activeOf(f); active && !in(roleOf(f), TYPED) && !hiddenIn(active)) if (Node *e = elementOf(active)) return {e, 0};
    Speaks *k = speaker(f);
    if (const uint32_t part = k ? k->axFocus() : 0) return {f, part};
    // A table keeps the keyboard itself. A screen reader follows the focus, so it is told of the row or cell that is chosen.
    const uint64_t rowed = TABLES | bit(R_LIST_BOX) | bit(R_TREE) | bit(R_LIST);
    Node *rows = f;
    // A long list scrolls itself, and its content has the role.
    if (isScroll(f) && !in(roleOf(f), rowed)) for (Node *c : f->inside()->children) if (in(roleOf(c), rowed)) { rows = c; break; }
    if (in(roleOf(rows), rowed)) if (auto all = chosenIn({rows, 0}); all.size() == 1) return all[0];
    return {f, 0};
}
At focusNow(Window *&w) {
    w = nullptr;
    for (Window *one : all()) if (one->root() && one->active()) w = one;
    if (!w) return {};
    // A menu may be a panel of its own that the keyboard never goes to.
    if (At a = looked.get(); a && a.node->window() && hostOf(a.node->window()) == hostOf(w) && !hiddenIn(a.node)) { w = a.node->window(); return a; }
    return focusIn(*w);
}
void lookAt(At a) { looked = Key(a); }

// ---- Places

Rect placeIn(Node *n, Rect r) {
    const Matrix m = n->toWindow();
    float l = 1e30f, t = 1e30f, right = -1e30f, b = -1e30f;
    for (Point p : {Point{r.x, r.y}, {r.x + r.w, r.y}, {r.x, r.y + r.h}, {r.x + r.w, r.y + r.h}}) {
        const float x = p.x * m._11 + p.y * m._21 + m._31, y = p.x * m._12 + p.y * m._22 + m._32;
        l = std::min(l, x); t = std::min(t, y); right = std::max(right, x); b = std::max(b, y);
    }
    return {l, t, right - l, b - t};
}
static Rect ownPlace(At a) {
    if (Window *w = isCaption(a.part) ? a.node->window() : nullptr) {
        const float one = w->titleButtons() / CAPTIONS;
        return {w->size().w - w->titleButtons() + float(a.part - CAPTION) * one, 0, one, w->titleBar()};
    }
    if (a.part && a.part < ACTION) if (Speaks *k = speaker(a.node)) return k->axPlace(a.part);
    return {0, 0, a.node->frame.w, a.node->frame.h};
}
Rect placeOf(At a) { return a.node ? placeIn(a.node, ownPlace(a)) : Rect{}; }
static Rect common(Rect a, Rect b) {
    const float x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(std::min(a.x + a.w, b.x + b.w) - x, 0.f), std::max(std::min(a.y + a.h, b.y + b.h) - y, 0.f)};
}
Rect shownOf(Node *n, Rect r) {
    Window *w = n->window();
    if (!w || hiddenIn(n)) return {};
    const Size s = w->size();
    r = common(r, {0, 0, s.w, s.h});
    for (Node *p = n->parent; p; p = p->parent) if (clips(*p)) r = common(r, placeIn(p, {0, 0, p->frame.w, p->frame.h}));
    return r;
}

/// The smallest part at a point of the node: words over several lines cover others.
static uint32_t partUnder(Speaks *k, uint32_t in, Point p, int deep = 0) {
    uint32_t found = 0;
    float least = 1e30f;
    for (const Piece &one : k->axPieces(in)) if (one.part) {
        const Rect r = k->axPlace(one.part);
        if (r.contains(p) && r.w * r.h < least) { least = r.w * r.h; found = one.part; }
    }
    if (found && deep < 8) if (uint32_t inner = partUnder(k, found, p, deep + 1)) return inner;
    return found;
}
/// What the tree has at a point, the front one first, also where the pointer goes through.
static At at(Node *n, Point p) {
    if (hiddenHere(n)) return {};
    const Point q = n->local(p);
    const bool within = Rect{0, 0, n->frame.w, n->frame.h}.contains(q);
    if (clips(*n) && !within) return {};
    auto &all = n->inside()->children;
    for (size_t i = all.size(); i-- > 0;) if (At a = at(all[i], p)) return a;
    if (!within) return {};
    if (Speaks *k = speaker(n)) if (uint32_t part = partUnder(k, 0, q)) return {n, part};
    return n->parent && isElement(n) ? At{n, 0} : At{};
}
At elementUnder(Window &w, Point p) {
    if (w.root() && listsCaption(w)) for (uint32_t i = 0; i < CAPTIONS; i++) if (const At b{w.root(), CAPTION + i}; ownPlace(b).contains(p)) return b;
    At a = w.root() ? at(w.root(), p) : At{};
    Node *first;
    if (!a || !usable(w, first)) return {};
    if (first) {
        Node *top = a.node;
        while (top->parent && top->parent != w.root()) top = top->parent;
        auto &in = w.root()->inside()->children;
        if (std::find(in.begin(), in.end(), top) < std::find(in.begin(), in.end(), first)) return {};
    }
    Node *n = elementOf(a.node);
    // A part of something read as one is an element only when it can be used.
    if (a.part && (n == a.node || in(about(a).role, PRESSED | TYPED | RANGED))) return a;
    return {n, 0};
}

// ---- What the user does

static int askedDeep;
Asking::Asking() { askedDeep++; }
Asking::~Asking() { askedDeep--; }
bool asked() { return askedDeep > 0; }

bool press(At a, uint32_t mods) {
    if (!a.node || about(a).disabled) return false;
    Asking on;
    if (isCaption(a.part)) {
        Window *w = a.node->window();
        return w && PostMessageW(w->hwnd(), WM_SYSCOMMAND, commandOf(*w, a.part), 0);
    }
    if (a.part >= ACTION) {
        const Said *s = saidOf(a.node);
        if (!s || a.part - ACTION >= s->actions.size()) return false;
        emit(a.node->slot, 2801, float(a.part - ACTION));
        return true;
    }
    if (!a.part && taps(a.node)) { event(EV_TAP, a.node->slot, float(mods)); return true; }
    Speaks *k = speaker(a.node);
    return k && k->axPress(a.part);
}
bool step(At a, int by) {
    const About b = about(a);
    if (!a.node || b.disabled || !b.steps) return false;
    Asking on;
    if (const Said *s = a.part ? nullptr : saidOf(a.node); s && s->steps) { emit(a.node->slot, 2800, float(by)); return true; }
    Speaks *k = speaker(a.node);
    return k && k->axStep(a.part, by);
}
bool set(At a, double to) {
    const About b = about(a);
    if (!a.node || b.disabled) return false;
    if (b.sets) { Asking on; Speaks *k = speaker(a.node); return k && k->axSet(a.part, to); }
    if (!b.steps) return false;
    // Blood knows only steps, and not how large they are: on while each brings it nearer.
    const Key key(a);
    double now = b.now;
    const int by = to > now ? 1 : -1;
    for (int i = 0; i < 1000 && now != to; i++) {
        if (!(a = key.get()) || !step(a, by) || !(a = key.get())) break;
        const double next = about(a).now;
        if (next == now) break;
        const bool past = by > 0 ? next > to : next < to;
        if (past) { if (std::abs(next - to) > std::abs(now - to)) step(a, -by); break; }
        now = next;
    }
    return true;
}
bool menu(At a) {
    for (Node *n = a.node; n; n = n->outward()) if (n->paint.flags & F_MENU) {
        Asking on;
        event(EV_MENU, n->slot);
        return true;
    }
    return false;
}
bool focus(At a) {
    Window *w = a.node ? a.node->window() : nullptr;
    if (!w) return false;
    const Key key(a);
    // The app hears that it is in front, and may change things.
    if (GetForegroundWindow() != w->hwnd()) SetForegroundWindow(w->hwnd());
    if (!(a = key.get()) || a.node->window() != w) return false;
    if (!canFocus(*a.node)) { lookAt(a); noticeFocus(*w); return false; }
    lookAt({});
    w->focus(a.node);
    if (At still = key.get(); still && a.part && a.part < ACTION) if (Speaks *k = speaker(still.node)) k->axGo(a.part);
    return true;
}

// ---- For scripts

static const char *const ROLES[] = {"none", "button", "link", "checkbox", "radio", "radio group", "switch", "slider", "tab", "tab list", "tab panel", "menu", "menu item", "menu checkbox",
    "menu radio", "list box", "option", "combo box", "dialog", "alert dialog", "alert", "status", "tooltip", "tree", "tree item", "table", "row", "cell", "column header", "image", "heading",
    "field", "search field", "progress", "spin button", "scroll bar", "separator", "toolbar", "group", "list", "list item", "text", "grid", "pane", "calendar", "split button", "document"};
static void outline(At a, int deep, At focus, std::string &out) {
    const About b = about(a);
    char n[96];
    out.append(size_t(deep) * 2, ' ');
    out += b.role < sizeof ROLES / sizeof *ROLES ? ROLES[b.role] : "?";
    if (std::string s = nameOf(a); !s.empty()) out += " \"" + s + "\"";
    if (!b.value.empty()) out += " = \"" + b.value + "\"";
    if (b.max > b.min) { snprintf(n, sizeof n, " %g of %g to %g", b.now, b.min, b.max); out += n; }
    if (b.checked) out += b.checked == 1 ? " off" : b.checked == 2 ? " on" : " mixed";
    if (b.expanded) out += b.expanded == 1 ? " closed" : " open";
    for (auto [on, word] : {std::pair{isChosen(a), " selected"}, {b.disabled, " disabled"}, {b.busy, " busy"}, {b.invalid, " invalid"}, {b.popup, " opens"}, {a == focus, " focused"}}) if (on) out += word;
    if (b.level) { snprintf(n, sizeof n, " level %u", b.level); out += n; }
    if (b.row >= 0) { snprintf(n, sizeof n, " at %lld, %lld", static_cast<long long>(b.row), static_cast<long long>(b.col)); out += n; }
    if (std::string s = moreOf(a); !s.empty()) out += " (" + s + ")";
    if (!b.hint.empty()) out += " hint \"" + b.hint + "\"";
    if (!b.test.empty()) out += " #" + b.test;
    out += '\n';
    if (deep < 64) for (At c : childrenOf(a)) outline(c, deep + 1, focus, out);
}
std::string outlineOf(Window &w) {
    std::string out;
    const At focus = focusIn(w);
    for (At a : childrenOf(w)) outline(a, 0, focus, out);
    return out;
}

// ---- What Blood says

static uint64_t id(Reader &r) { const uint64_t low = r.u32(); return low | uint64_t(r.u32()) << 32; }
static void facet(uint32_t f, Node *n, Reader r) {
    if (!n || (!r.has() && !n->get<Said>())) return;
    Said &s = n->ensure<Said>();
    switch (f) {
        case 2:
            // Bytes: role, checked, expanded, flags, level, min, max, now, label, hint, value.
            s.role = r.u32();
            if (s.role > R_GRID) s.role = R_NONE;
            n->role = s.role;
            s.checked = r.u32(); s.expanded = r.u32(); s.flags = r.u32(); s.level = r.u32();
            s.min = r.f32(); s.max = r.f32(); s.now = r.f32();
            s.label = r.str(); s.hint = r.str(); s.value = r.str();
            break;
        case 180: s.one = r.flag(); s.live = r.u32(); s.current = r.u32(); s.popup = r.flag(); s.invalid = r.flag(); break;
        case 181: s.rows = r.u32(); s.cols = r.u32(); break;
        case 182: if (r.has()) { s.row = r.u32(); s.col = r.u32(); } else s.row = s.col = -1; break;
        case 183: s.steps = r.flag(); break;
        case 184:
            s.actions.clear();
            for (uint32_t left = r.u32(); left && r.at && r.at < r.end; left--) s.actions.emplace_back(r.str());
            break;
        case 185: {
            const uint64_t was = std::exchange(s.tag, id(r));
            if (auto i = tags().find(was); was != s.tag && i != tags().end() && i->second.id == n->id) tags().erase(i);
            if (s.tag) tags()[s.tag] = Ref(n);
            break;
        }
        case 186: s.active = id(r); s.controls = id(r); s.about = id(r); break;
        case 187: s.more = r.str(); break;
        case 188: s.test = r.str(); break;
    }
    if (f == 2 || f == 180) follows(n);
}

VEIN_LOAD {
    for (uint32_t f : {2u, 180u, 181u, 182u, 183u, 184u, 185u, 186u, 187u, 188u}) onFacet(f, [f](uint32_t, Node *n, Reader r) { facet(f, n, r); });
}
}
