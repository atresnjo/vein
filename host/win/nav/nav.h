// Navigation in the look of Windows 11, for native/nav.blood: stacks of pages, tabs, columns and toolbars. What the files of
// this folder share.
//
// Blood lays out a page, a tab and a column at the size the host gives it: its *room*. The one around it, the *owner*, places
// its rooms once Blood has answered everything, and tells each that changed. Then Blood answers again.
#pragma once
#include "../controls/control.h"
#include <algorithm>

namespace vein::nav {

/// As native/nav.blood has them.
enum { ON_SIZE = 3500, ON_POP, ON_BACK, ON_PICK, ON_ITEM, ON_SEARCH, ON_SPLIT, ON_MOVED = 5600 };

// ---- Rooms. room.cpp

class Room : public Node, public access::Speaks {
public:
    uint32_t index = 0;
    /// Where it lies in its owner, and how much of its top the window's title bar covers. Its content is told when that is
    /// another than before. This may be the end of anything.
    void give(Rect place, float top);
    /// Blood's word on its frame is only what it was told.
    void setFrame(Rect r, bool animate) override { if (!placed) Node::setFrame(r, animate); }
    /// Whether it shows. What is hidden loses the keyboard.
    void show(bool on);
    /// It is the one that shows, also while the last one is still on its way out.
    virtual bool current() const { return !hidden && !leaving; }
    /// The one around it hears that it goes.
    bool leaves() override;
private:
    bool placed = false;
    float told[3] = {-1, -1, -1};
};
class Owner : public Node {
public:
    Owner();
    ~Owner() override;
    /// Gives its rooms their places.
    virtual void arrange() = 0;
    /// Runs `settle` once after the batch, however often this is called.
    void changed();
    /// Its rooms that Blood has not taken away, in their order.
    template <class T> std::vector<T *> rooms() const {
        std::vector<T *> all;
        for (Node *c : children) if (T *t = c->leaving ? nullptr : dynamic_cast<T *>(c)) all.push_back(t);
        std::stable_sort(all.begin(), all.end(), [](T *a, T *b) { return a->index < b->index; });
        return all;
    }
protected:
    virtual void settle() = 0;
private:
    bool queued = false;
};
/// Neither it nor anything around it is hidden or on its way out.
bool shows(const Node *n);
const std::vector<Owner *> &owners();
/// All of a kind that show in a window, in the order they were made.
template <class T> std::vector<T *> ownersIn(Window &w) {
    std::vector<T *> found;
    for (Owner *o : owners()) if (T *t = dynamic_cast<T *>(o); t && t->window() == &w && shows(t)) found.push_back(t);
    return found;
}
/// A frame for what the host made itself; it draws again only for another one.
inline void place(Node &n, Rect r) { if (r.x != n.frame.x || r.y != n.frame.y || r.w != n.frame.w || r.h != n.frame.h) n.setFrame(r, false); }
/// How far down the title bar and the toolbar of its window go over it. Nothing when it scrolls.
float covered(const Node &n);

// ---- What a badge is: words on the accent, or a dot. room.cpp

class Badge {
public:
    /// `on` with no words is a dot.
    void set(bool on, std::string_view words);
    bool on() const { return has; }
    const std::string &text() const { return label.text(); }
    Size size();
    void draw(Draw &d, Point middle, controls::Argb accent);
private:
    controls::Label label;
    bool has = false;
};

// ---- Columns. split.cpp

class Split;
/// The one nearest to a node, in its window.
Split *splitNear(const Node &n);
/// Shows its sidebar or puts it away, as the user asks.
void toggleSidebar(Split &s);
bool sidebarShows(const Split &s);
/// Where its sidebar ends now, in points of the window; nothing while it has none beside the rest.
std::optional<float> sidebarEdge(const Split &s);

// ---- Toolbars. toolbar.cpp

/// Lays out the toolbars again: something they go by moved.
void placeToolbars();
/// The same after Blood answered, with those that came and went. False when nothing changed.
bool settleToolbars();

}
