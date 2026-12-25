// What the other parts ask of any node text is typed in: fields and areas (field.blood), rich text, the code editor and the
// terminal. On the UI thread.
#pragma once
#include "../host.h"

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
}
