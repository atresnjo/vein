// What screen readers, other assistive technology and tests of the interface learn of a node, through UI Automation.
//
// Most nodes need nothing of this. What Blood says of a box (its role, label, value, states, place in a list) is told
// for every node, and so are its place, the focus, presses and scrolling; changes are found after each batch.
//
// A node of a part that draws a control or words of its own says what it is by being an `access::Speaks` as well:
//
//     class Slider final : public Node, public access::Speaks {
//         void axAbout(uint32_t, access::About &a) override { a.role = access::R_SLIDER; a.min = min; a.max = max; a.now = now; }
//         bool axSet(uint32_t, double to) override { ... }
//     };
//
// - What is no node but should be one element for the user (a tab, a segment, a day, a link) is a *part* of its node,
//   with a number of its own. Part 0 is the node itself.
// - Words that are edited, selected or read piece by piece are given as an `access::Words`.
// - What Blood says of the node counts before what the node says; `role`, `name` and `value` are the ones it says most.
//
// Everything is asked on the main thread, at any time between two events, also when nothing was drawn yet.
#pragma once
#include "../host.h"

namespace vein {
struct OutText; // a std::string, as ../blood.h has it
}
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

/// A stretch of text, in UTF-16 units.
struct Range {
    uint32_t at = 0, length = 0;
    uint32_t end() const { return at + length; }
};

/// How a stretch of text looks; what is left as it is here is not told.
struct Type {
    std::wstring family;
    float size = 0;           // in points as Blood has them
    uint32_t weight = 0;      // 400 is regular
    bool italic = false, underlined = false, struck = false;
    VeinColor fg{}, bg{};
    uint32_t heading = 0;     // its level
    bool bullet = false;
    std::string link;
    bool misspelled = false;
};

/// One of the things in a node, in the order they are read: a part of its own, or a node in it.
struct Piece {
    uint32_t part = 0;
    Node *node = nullptr;
};

/// Text with places in it: what a caret stands in, or what is read line by line. Places are UTF-16 units from its start,
/// rectangles are in the node's points. Lines end with "\n".
class Words {
public:
    virtual ~Words() = default;
    virtual uint32_t length() = 0;
    /// The text in a range, which lies inside.
    virtual std::wstring slice(Range) = 0;
    /// A rectangle for each line of a range, only where it shows.
    virtual std::vector<Rect> rects(Range) = 0;
    /// The place nearest to a point.
    virtual uint32_t at(Point) = 0;
    /// The line on the screen that a place is on, with the break at its end. `length() == at` is on the last one.
    virtual Range line(uint32_t at) = 0;
    /// How it looks at a place, and how far that goes on.
    virtual Range type(uint32_t at, Type &) { return {0, length()}; }
    /// What shows of it now.
    virtual Range seen() { return {0, length()}; }
    /// Scrolls to it.
    virtual void show(Range) {}
    /// Whether it can be edited, and whether what is in it is a secret: then its letters are never told.
    virtual bool edits() { return false; }
    virtual bool secret() { return false; }
    /// Whether text can be selected at all, what is, and where the caret stands (one of its ends).
    virtual bool selects() { return false; }
    virtual Range selection() { return {}; }
    virtual uint32_t caret() { return selection().end(); }
    virtual bool select(Range) { return false; }
    /// Where a piece of the node (a link, a view) stands among the words; empty when it is not one of them.
    virtual Range pieceAt(const Piece &) { return {}; }
    /// Puts text in the place of a range as if the user had typed it: `EV_TEXT` goes to Blood.
    virtual bool write(Range, std::wstring_view) { return false; }
};

/// What a node says of itself. The names begin with `ax` so that they meet none of the node's own.
class Speaks {
public:
    /// What the node (part 0) or one of its parts is now.
    virtual void axAbout(uint32_t part, About &) {}
    /// What is in the node or in a part of it. Numbers of parts are from 1 to 0x7FFFFFFF and stay with what they are for.
    /// Nodes in it that are not named here come after the parts.
    virtual std::vector<Piece> axPieces(uint32_t part) { return {}; }
    /// The part a part lies in, 0 for the node itself.
    virtual uint32_t axAround(uint32_t part) { return 0; }
    /// Where a part is, in the node's points.
    virtual Rect axPlace(uint32_t part) { return {}; }
    /// The part that has the focus while the node has it: the highlighted row, the chosen day.
    virtual uint32_t axFocus() { return 0; }
    /// Has the keyboard go to a part.
    virtual void axGo(uint32_t part) {}
    /// Presses it, as a click would. Part 0 is asked only when Blood does not hear of presses on the node.
    virtual bool axPress(uint32_t part) { return false; }
    /// Selects it, or takes it out of the selection. `alone`: nothing else stays selected.
    virtual bool axSelect(uint32_t part, bool on, bool alone) { return on && axPress(part); }
    virtual bool axExpand(uint32_t part, bool open) { return axPress(part); }
    virtual bool axSet(uint32_t part, double value) { return false; }
    /// One step up (1) or down (-1).
    virtual bool axStep(uint32_t part, int by) { return false; }
    /// The words that are read and edited in it, or null. It stays there as long as the node does.
    virtual Words *axWords() { return nullptr; }
protected:
    ~Speaks() = default;
};
/// The one a node is, or null.
inline Speaks *speaker(Node *n) { return dynamic_cast<Speaks *>(n); }

// What access/*.blood does, for the C++ that asks and tells.
extern "C" {
bool VeinAccessListening();
void VeinAccessChanged(Node *n);
void VeinAccessWordsChanged(Node *n);
void VeinAccessSelectionChanged(Node *n);
void VeinAccessComposes(Window *w, const wchar_t *words, uint64_t units, uint32_t at, uint32_t length, uint32_t targetAt, uint32_t targetLength, bool done);
void VeinAccessFocusMoved(Node *n);
void VeinAccessHighlighted(Node *n, uint32_t part);
void VeinAccessAnnounce(const char *text, uint64_t length, bool urgent);
bool VeinAccessAsked();
void VeinAccessNameOf(Node *n, OutText *out);
void VeinAccessAboutOf(Node *n, About *out);
Node *VeinAccessElementOf(Node *n);
void VeinAccessOutlineOf(Window *w, OutText *out);
LRESULT VeinAccessAnswer(Window *w, WPARAM wp, LPARAM lp);
}

// ---- What a part tells. All of it costs nothing while nobody listens, and is said after the batch.

/// Whether assistive technology follows what happens here.
inline bool listening() { return VeinAccessListening(); }
/// Something `axAbout` or `axPieces` answers is another now, without Blood having said so: a value while it is dragged.
inline void changed(Node *n) { VeinAccessChanged(n); }
/// The text of its `Words` is another one.
inline void wordsChanged(Node *n) { VeinAccessWordsChanged(n); }
/// Its caret or selection moved.
inline void selectionChanged(Node *n) { VeinAccessSelectionChanged(n); }
/// For the input methods of text/: one composes `words` at `r` of the text with the keyboard, of which it converts
/// `target`; with `done` they are final.
inline void composes(Window *w, std::wstring_view words, Range r, Range target, bool done) { VeinAccessComposes(w, words.data(), words.size(), r.at, r.length, target.at, target.length, done); }
/// `axFocus` answers another part.
inline void focusMoved(Node *n) { VeinAccessFocusMoved(n); }
/// What the user is at although the keyboard is not there: the highlighted item of a menu that hears its keys through
/// `hooks().key`. It counts as the focus until another one is, the node is gone, or this is called with null.
inline void highlighted(Node *n, uint32_t part = 0) { VeinAccessHighlighted(n, part); }
/// Reads words aloud when a screen reader runs; an urgent one interrupts what is being read.
inline void announce(std::string_view text, bool urgent) { VeinAccessAnnounce(text.data(), text.size(), urgent); }

// ---- What a part may ask

/// Whether what runs now was asked for by assistive technology: a menu opens at its node then, and not at the pointer.
inline bool asked() { return VeinAccessAsked(); }
/// How the node is called: its label, else the words in it.
inline std::string nameOf(Node *n) { std::string s; VeinAccessNameOf(n, reinterpret_cast<OutText *>(&s)); return s; }
/// What Blood said of a node and what it says itself, together.
inline About aboutOf(Node *n) { About a; VeinAccessAboutOf(n, &a); return a; }
/// The nearest node around `n`, `n` included, that the user meets as one; null when it is hidden.
inline Node *elementOf(Node *n) { return VeinAccessElementOf(n); }
/// Every element of a window, a line each, two spaces deeper for each step: for scripts and the log.
inline std::string outlineOf(Window &w) { std::string s; VeinAccessOutlineOf(&w, reinterpret_cast<OutText *>(&s)); return s; }

/// For a part whose windows the core does not make: answers WM_GETOBJECT for one, from its `root()`. The root's `host`
/// is the window for as long as the window is there. The core's windows and panels are answered for already. At its WM_DESTROY
/// such a window calls `UiaReturnRawElementProvider(hwnd, 0, 0, nullptr)`.
inline LRESULT answer(Window &w, WPARAM wp, LPARAM lp) { return VeinAccessAnswer(&w, wp, lp); }
}
