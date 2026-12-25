// What is dragged into the app and out of it, for parts whose nodes take or carry more than the files of `View.dropping` and
// `View.drag_files`: texts and editors. On the main thread.
#pragma once
#include "clipboard.h"

namespace vein::drag {

/// What becomes of it, as OLE counts: several where it says what is allowed, one where it says what was done.
enum : uint32_t { NONE = 0, COPY = 1, MOVE = 2, LINK = 4 };

/// Something over a node.
struct Over {
    Point at;           // in the node's own points
    board::Held &what;  // good during the call
    uint32_t allowed;   // what who carries it lets one do
    uint32_t mods;      // M_*: Ctrl for a copy, Shift for a move, by custom
    const Node *from;   // the node of this app it was dragged out of, or null
};
/// How a node takes what is dragged over it.
struct Takes {
    /// What it would do with it here, asked for each step: one of `allowed`. NONE leaves it to what is around the node.
    std::function<uint32_t(Node &, const Over &)> over;
    /// It went on without being dropped here.
    std::function<void(Node &)> left;
    /// It was dropped: answers what was done with it. Dialogs open from `post`.
    std::function<uint32_t(Node &, const Over &)> dropped;
};
void takes(Node *n, Takes how);
void takesNot(Node *n);
/// The app itself takes files here: `View.dropping` on the node or around it.
bool wantsFiles(const Node *n);

/// Something to carry away.
struct Carry {
    board::Clip what;
    uint32_t allowed = COPY;
    /// What the pointer carries, as `picture` gives it, its size, and where in it the pointer is. Without one it is the
    /// icons of the files, or nothing.
    Com<ID2D1Image> image;
    Size size;
    Point hold;
    /// What became of it. After MOVE the one who carried it takes its own away; files have been moved already.
    std::function<void(uint32_t)> done;
};
/// Carries it out of `from` until the user lets go. For a node whose `press` sees that a drag begins, with the left button still
/// down, or a finger or pen: the press ends with P_CANCEL, and the drag starts once what is going on is over.
void carry(Node *from, Carry c);

// ---- For the files of this folder

/// Watches the window of a node for drops and for presses that carry something away.
void watch(Node *n);
/// The node whose press may turn into a drag. drag.cpp
void pressed(Window &w, Point p);
/// Whether a step of the pointer began one.
bool stepped(Window &w, Point p);
void letGo();
/// A finger rested at `p`: carries the files that are offered there away. False when there are none.
bool lifted(Window &w, Point p);
/// Where a finger or a pen is, each time it moves, for as long as it is `down`. What it carries is dropped then, or goes back
/// when Windows took the finger away.
void finger(Window &w, Point p, bool down, bool lost = false);
/// The message comes from the mouse that stands in for a finger.
bool standsIn();
const Node *carrying();

/// A file another app has not made yet. promised.cpp
struct Promised { std::vector<std::wstring> path; bool folder = false; std::optional<uint64_t> size; LONG index = 0; };
std::vector<Promised> promised(IDataObject *data);
/// Has the files written into a folder of their own; `then` hears on the main thread where they are.
void receive(IDataObject *data, std::vector<Promised> all, std::function<void(std::vector<std::string>)> then);

}
