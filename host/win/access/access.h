// What screen readers, other assistive technology and tests of the interface learn of a node, through UI Automation.
//
// Most nodes need nothing of this. What Blood says of a box (its role, label, value, states, place in a list) is told
// for every node, and so are its place, the focus, presses and scrolling; changes are found after each batch.
//
// A node made in Blood that draws a control or words of its own says what it is with `SpeaksCalls` (../blood.h) beside its
// `NodeCalls`; access/speakers.blood finds them by asking its object.
//
// - What is no node but should be one element for the user (a tab, a segment, a day, a link) is a *part* of its node,
//   with a number of its own. Part 0 is the node itself.
// - Words that are edited, selected or read piece by piece are given as `WordsCalls` (../blood.h, access/words.blood).
// - What Blood says of the node counts before what the node says; `role`, `name` and `value` are the ones it says most.
//
// Everything is asked on the main thread, at any time between two events, also when nothing was drawn yet.
#pragma once
#include "../host.h"

namespace vein::access {

/// In the order of `Role` in vein/facet.blood.
enum Role : uint32_t {
    R_NONE, R_BUTTON, R_LINK, R_CHECKBOX, R_RADIO, R_RADIO_GROUP, R_SWITCH, R_SLIDER, R_TAB, R_TAB_LIST, R_TAB_PANEL, R_MENU,
    R_MENU_ITEM, R_MENU_CHECK, R_MENU_RADIO, R_LIST_BOX, R_OPTION, R_COMBO, R_DIALOG, R_ALERT_DIALOG, R_ALERT, R_STATUS,
    R_TOOLTIP, R_TREE, R_TREE_ITEM, R_TABLE, R_ROW, R_CELL, R_COLUMN_HEADER, R_IMAGE, R_HEADING, R_FIELD, R_SEARCH, R_PROGRESS,
    R_SPIN, R_SCROLL_BAR, R_SEPARATOR, R_TOOLBAR, R_GROUP, R_LIST, R_LIST_ITEM, R_TEXT, R_GRID,
    // For the host alone
    R_PANE, R_CALENDAR, R_SPLIT_BUTTON, R_DOCUMENT
};

/// What an element is and how it is now. Strings are UTF-8.
struct About {
    uint32_t role = R_NONE;
    std::string name;         // what it is called, or the words it shows
    std::string value;        // what is chosen or entered, in words: "Berlin", "3 of 5"
    std::string hint;         // what using it does
    std::string more;         // a longer description, read after the name and value
    std::string test;         // the name tests find it by
    std::string keys;         // its shortcut as it is written beside it: "Ctrl+S"
    uint32_t checked = 0;     // 0 cannot be, 1 off, 2 on, 3 mixed
    uint32_t expanded = 0;    // 0 has nothing to expand, 1 closed, 2 open
    uint32_t level = 0;       // a heading's or tree item's
    bool selected = false, disabled = false, busy = false, invalid = false;
    bool popup = false;       // pressing it opens a menu, a list or a dialog
    bool presses = false;     // `axPress` does something
    bool one = false;         // all that is in it is read as this one element
    /// The value of a slider or a bar; it has one when `max` is more than `min`.
    float min = 0, max = 0, now = 0, step = 0;
    bool sets = false;        // `axSet` takes a value
    bool steps = false;       // it goes up and down by steps
    /// The place in a list or table, from 0, and how many a list or table has in all; -1 when nobody knows.
    int64_t row = -1, col = -1, rows = -1, cols = -1;
};

/// One of the things in a node, in the order they are read: a part of its own, or a node in it.
struct Piece {
    uint32_t part = 0;
    Node *node = nullptr;
};


}
