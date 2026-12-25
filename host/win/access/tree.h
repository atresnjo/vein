// What the files of this folder share: what Blood said, and the elements that come of the tree of nodes. Others use
// access.h.
#pragma once
#include "access.h"
#include <string>
#include <vector>

struct IRawElementProviderSimple;

namespace vein {
struct OutWide; // a std::wstring, as ../blood.h has it
}
namespace vein::access {

enum { SAID_SELECTED = 1, SAID_DISABLED = 2, SAID_BUSY = 4, SAID_HIDDEN = 8, SAID_FROM_RIGHT = 16 };
enum { LIVE_AUTO, LIVE_OFF, LIVE_POLITE, LIVE_NOW };

/// The facets 2 and 180 to 188 of a node.
struct Said : Extra {
    uint32_t role = 0, checked = 0, expanded = 0, flags = 0, level = 0;
    float min = 0, max = 0, now = 0;
    std::string label, hint, value, more, test;
    bool one = false, popup = false, invalid = false, steps = false;
    uint32_t live = 0, current = 0, rows = 0, cols = 0;
    int64_t row = -1, col = -1;
    std::vector<std::string> actions;
    uint64_t tag = 0, active = 0, controls = 0, about = 0;
    // What a live region said last
    bool heard = false;
    std::vector<std::string> words;
};

constexpr uint64_t bit(uint32_t role) { return 1ull << role; }
inline bool in(uint32_t role, uint64_t roles) { return bit(role) & roles; }
/// Read as one element with all that is in them.
constexpr uint64_t PRESSED = bit(R_BUTTON) | bit(R_LINK) | bit(R_CHECKBOX) | bit(R_RADIO) | bit(R_SWITCH) | bit(R_TAB) | bit(R_MENU_ITEM) | bit(R_MENU_CHECK) | bit(R_MENU_RADIO) | bit(R_OPTION) | bit(R_TREE_ITEM) | bit(R_SPLIT_BUTTON);
constexpr uint64_t RANGED = bit(R_SLIDER) | bit(R_PROGRESS) | bit(R_SPIN) | bit(R_SCROLL_BAR) | bit(R_SEPARATOR);
constexpr uint64_t TYPED = bit(R_FIELD) | bit(R_SEARCH) | bit(R_COMBO) | bit(R_DOCUMENT);
constexpr uint64_t TABLES = bit(R_TABLE) | bit(R_GRID) | bit(R_CALENDAR);
constexpr uint64_t CELLS = bit(R_CELL) | bit(R_COLUMN_HEADER);
constexpr uint64_t HOLDING = bit(R_RADIO_GROUP) | bit(R_TAB_LIST) | bit(R_TAB_PANEL) | bit(R_MENU) | bit(R_LIST_BOX) | bit(R_DIALOG) | bit(R_ALERT_DIALOG) | bit(R_TREE) | bit(R_ROW) | bit(R_TOOLBAR) | bit(R_GROUP) | bit(R_LIST) | bit(R_PANE) | TABLES;
/// Can be the chosen one of what holds them.
constexpr uint64_t CHOSEN = bit(R_OPTION) | bit(R_TREE_ITEM) | bit(R_ROW) | bit(R_TAB) | bit(R_RADIO) | bit(R_MENU_RADIO) | bit(R_CELL) | bit(R_LIST_ITEM);
/// What holds the chosen ones.
constexpr uint64_t CHOOSING = HOLDING & ~(bit(R_ROW) | bit(R_GROUP) | bit(R_PANE));

/// Parts from here on are the actions of `View.access_actions`: buttons of their own in what offers them, as UI
/// Automation has no other way to list them.
static const uint32_t ACTION = 0x80000000;
/// Parts of a window's root: minimize, maximize and close, where Windows does not list them itself.
static const uint32_t CAPTION = 0x7FFFFFF0, CAPTIONS = 3;
/// The app draws the buttons of its own title bar, and a screen reader finds them where Windows' would be, by the style of the
/// window. One without that style, as a maximized one with a backdrop is, lists them as its own.
bool listsCaption(Window &w);
inline bool isCaption(uint32_t part) { return part >= CAPTION && part < CAPTION + CAPTIONS; }

/// An element: a node or a part of it. Without a node it is none, or the window itself.
struct At {
    Node *node = nullptr;
    uint32_t part = 0;
    explicit operator bool() const { return node; }
    bool operator==(const At &o) const { return node == o.node && part == o.part; }
};
/// One of the buttons, by the id of the window's root, which has no slot to be found by.
At captionAt(uint64_t root, uint32_t part);
/// One that is safe to keep.
struct Key {
    uint64_t id = 0;
    uint32_t slot = 0, part = 0;
    Key() = default;
    Key(const At &a) : id(a.node ? a.node->id : 0), slot(a.node ? a.node->slot : 0), part(a.part) {}
    At get() const {
        if (isCaption(part)) return captionAt(id, part);
        Ref r;
        r.slot = slot; r.id = id;
        Node *n = r.get();
        return n ? At{n, part} : At{};
    }
    bool operator==(const Key &o) const { return id == o.id && part == o.part; }
    bool operator<(const Key &o) const { return id != o.id ? id < o.id : part < o.part; }
};

// ---- tree.cpp

const Said *saidOf(const Node *n);
uint32_t roleOf(Node *n);
About about(At a);
std::string nameOf(At a);
/// Its longer description: the words of what explains it, or the text given for it.
std::string moreOf(At a);
/// The words in a node, one for each text or label.
std::vector<std::string> wordsIn(Node *n);
/// Name, value and hint, for reading it aloud.
std::string readAloud(Node *n);
/// The node alone is hidden, or it and all around it are looked at.
bool hiddenHere(const Node *n);
bool hiddenIn(const Node *n);
/// Blood hears of a press on it.
bool taps(const Node *n);

/// The elements in an element, in the order they are read.
std::vector<At> childrenOf(At a);
/// Those of a window.
std::vector<At> childrenOf(Window &w);
/// What it lies in; none when that is the window.
At parentOf(At a);
/// The nearest one around with one of these roles, or none.
At around(At a, uint64_t roles);
/// Those with one of `roles` in it, without looking into them or into any of `past`.
std::vector<At> inside(At a, uint64_t roles, uint64_t past);
bool isChosen(At a);
/// The chosen ones of what holds them.
std::vector<At> chosenIn(At holder);

std::vector<At> rowsOf(At table);
std::vector<At> cellsOf(At row);
int64_t rowAt(At row, At table);
int64_t colAt(At cell, At row);
int64_t rowCount(At table);
int64_t colCount(At table);
At cellAt(At table, int64_t row, int64_t col);

/// The node with this `access_id`, in a window, or null.
Node *tagged(uint64_t tag);
/// What is highlighted while the focus stays at `n`, or null.
Node *activeOf(const Node *n);
/// What has the focus in a window: a node, a part, or what a list highlights in its place.
At focusIn(Window &w);
/// The one of all windows, and in which; none while the app is not in front.
At focusNow(Window *&w);
/// Takes the reading there without the keyboard: it is what has the focus as long as nothing else does.
void lookAt(At a);

/// Where it is, in the points of its window, and what of that shows.
Rect placeIn(Node *n, Rect r);
Rect placeOf(At a);
Rect shownOf(Node *n, Rect inWindow);
/// The element at a point of a window, or none.
At elementUnder(Window &w, Point p);

/// Windows whose tree was asked for or drawn: the core's and those of overlays.
std::vector<Window *> all();
void remember(Window &w);
/// Those UI Automation knows.
std::vector<Window *> known();
/// The window of a root by the root's id, or null.
Window *windowOf(uint64_t root);

// ---- What the user does through it. tree.cpp

struct Asking { Asking(); ~Asking(); };
bool press(At a, uint32_t mods = 0);
bool step(At a, int by);
bool set(At a, double to);
/// Opens the menu a right click there would.
bool menu(At a);
bool focus(At a);

// ---- provider.cpp

/// The provider of an element; of the window when it is none. The caller releases it.
IRawElementProviderSimple *provide(Window &w, At a);
/// Text as UI Automation reads it: a secret as dots.
std::wstring textOf(Words &w, Range r);

// ---- notice.cpp

/// Compares what the elements are with what they were last, soon, and raises what changed.
void noticeSoon();
void noticeFocus(Window &w);
/// The words of a live region or an announcement may have changed with this node.
void follows(Node *n);

// ---- names.blood

extern "C" void VeinAccessCalledFor(uint32_t role, OutWide *out);
/// What a role is called in the user's language where UI Automation has no name that fits, or "".
inline std::wstring calledFor(uint32_t role) { std::wstring s; VeinAccessCalledFor(role, reinterpret_cast<OutWide *>(&s)); return s; }
}
