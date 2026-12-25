// What the other parts ask of fields and areas, and of any node text is typed in: rich text and the code editor are an
// `Acts` too. On the UI thread.
#pragma once
#include "../host.h"
#include "../overlay/menu.h"

namespace vein::text {

/// What an Edit menu has.
enum class Act { Undo, Redo, Cut, Copy, Paste, Delete, SelectAll };
/// A node with a text that can be edited or copied from.
class Acts {
public:
    virtual bool can(Act a) = 0;
    virtual void act(Act a) = 0;
    /// Puts text in: in place of what is selected, or at a point of the node, where it is selected then. False when it
    /// takes none.
    virtual bool insert(std::wstring_view s, const Point *at = nullptr) { return false; }
protected:
    ~Acts() = default;
};
/// The one that has the focus in `w`, else what is selected in its texts; null when there is neither.
Acts *acting(Window &w);
/// The entries of the menu for a text: undo and redo, cut, copy, paste and delete, select all. What is not to be had is off.
std::vector<menu::Item> actItems(Node &n, Acts &a);
/// Opens it at a point of the node, `before` first (corrections, a link's own).
void actMenu(Node &n, Acts &a, Point at, bool byKey, std::vector<menu::Item> before = {});

/// The pointer hides while the user types, when Windows is set to that, until it moves.
void hidePointer();
/// What is on the clipboard besides text, as paths: files, or a picture written as a PNG into the temporary folder. A
/// picture beside text is left out: that is text with a picture of itself.
std::vector<std::string> pastedFiles();
}
