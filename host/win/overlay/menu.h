// The host's own menus, drawn as Windows 11 draws its flyouts: context menus, the menu bar, menus of status items and of
// controls. One is open at a time, with its submenus. They are panels, so they may leave the window; Windows draws their
// acrylic and shadow. They follow the pointer (also one button held from what opened them), the keyboard, the access letters
// and the user's contrast colors, and are there for assistive technology.
//
//     menu::Where at{node->window(), menu::anchorOf(*node)};
//     menu::open({menu::item("doc.on.doc|Copy", "cmd+c", [] { ... })}, at);
//
// Nothing waits: `open` comes back at once, and what was chosen runs after the menu closed.
#pragma once
#include "../host.h"

namespace vein::menu {

enum Kind : uint32_t { ITEM, LINE, HEADER };
enum Mark : uint32_t { UNMARKED, CHECK, DASH, DOT };

struct Item {
    uint32_t kind = ITEM;
    std::string title;             // for `HEADER` too
    std::string symbol;            // by the Mac's name, or empty
    std::string chord;             // its shortcut in the app's writing, "cmd+shift+n"; only shown
    uint32_t mark = UNMARKED;
    bool off = false;              // cannot be chosen
    bool danger = false;           // deletes something: in red
    bool opens = false;            // has a submenu: `items`, or what `fill` gives when it opens
    std::vector<Item> items;
    std::function<std::vector<Item>()> fill;
    std::function<void()> run;
};
/// An item of a title as Blood writes it, "symbol|Title" or just the title; "-" is a line.
Item item(std::string_view title, std::string_view chord = {}, std::function<void()> run = {});
inline Item line() { Item i; i.kind = LINE; return i; }
/// No lines at the ends, nor two in a row, and no headers with nothing under them.
void tidy(std::vector<Item> &items);

/// Which side of the anchor it opens on; the other one when it only fits there. `ON` lays the item `on` over the anchor, as
/// the menu of a pop-up button does with what is chosen.
enum Side : uint32_t { BELOW, ABOVE, AFTER, ON };
struct Where {
    Window *over = nullptr;        // the window it belongs to; null for a menu of its own, an icon's in the taskbar
    RECT anchor{};                 // in pixels of the screen; without a size, for a menu at a point
    uint32_t side = BELOW;
    int on = 0;                    // for `ON`, the item's place in the list
    bool end = false;              // the ends line up, not the starts
    bool rtl = rightToLeft();
    bool byKey = false;            // a key opened it: the first item is highlighted
    float width = 0;               // points it is wide at least
    std::function<void()> closed;  // it is gone, before what was chosen runs
    // For a bar of menus, while one of it is open:
    std::function<bool(UINT msg, POINT at)> beyond; // the pointer outside of the menu; true when the bar used the message
    std::function<bool(int by)> sideways;           // Left (-1) or Right (1) that no submenu takes
};
/// What a node covers now, in pixels of the screen, for `anchor`.
RECT anchorOf(const Node &n);
/// The pointer, as an anchor.
RECT anchorAtPointer();

/// Opens it, in place of one that is open. Nothing opens without items.
void open(std::vector<Item> items, Where at);
/// Closes it without a choice.
void close();
bool isOpen();
/// The bar of menus shows, and hears the keys.
bool barShows();
/// Alt was used with a key that no window heard of: letting go of it does not show the bar.
void altUsed();
/// Other items in the open menu, or other marks: it stays where it is.
void change(std::vector<Item> items);

/// The entries of a menu that desktop/menu.blood wrote, up to the end of the bytes, with the titles and roles of the system in
/// Windows' words, ready to be opened. `chosen` hears which one of the app's items it was: `emit(slot, 3301, n)` is the
/// answer Blood waits for.
std::vector<Item> read(Reader &r, const std::function<void(int n)> &chosen);

/// Colors of the menus' look, for what is drawn like one.
struct Look {
    D2D1_COLOR_F text, second, faint, danger, hover, pressed, rule, solid, hoverText;
    bool contrast;                 // the user has a contrast theme on: these are its colors
};
Look look();

}
