// What floats above a window: `View.overlay` and sheets. Blood's node is the *plate*: its content is in it, and its looks and
// its motion are its own. The host has it in a *box*, which it places. The box is in a layer at the top of the window, or
// in a panel (`openPanel`) when the overlay may leave the window. Under a modal one lies a *cover*.
#pragma once
#include "../host.h"
#include "../motion/motion.h"

namespace vein::over {

/// Between a modal overlay and what cannot be used under it. It takes every press, and in the title bar moves the window.
class Cover final : public Node {
public:
    VeinColor color{};
    float drive = 1;               // how much of it a drag leaves (facet 412)
    Cover();
    bool hits(Point) override { return true; }
    void draw(Draw &d) override;
    void gone() override;
    void setFrame(Rect r, bool animate) override;
    /// Shows it, or takes it away for good, in so many seconds.
    void come(double secs);
    void leave(double secs);
private:
    motion::Number shown{0};
    Ticket ticket = 0;
    Node *strip;
    void run(bool ends);
};

class Floating : public Node {
public:
    Node *box = nullptr;           // null until the batch that brought it is in, and once it is gone
    Window *panel = nullptr;       // null for one in its window
    Cover *cover = nullptr;
    bool modal = false, dismiss = false, passive = false, material = false;
    bool away = false;             // what it is open on is scrolled out of sight
    bool closing = false;          // Blood removed it: it is on its way out
    Ref carrier;                   // facet 411: the node that has the material instead of the plate

    Floating();
    ~Floating() override;
    Node *anchor() const;
    /// The window it belongs to in the end, or the panel of an icon in the taskbar. Null when that is gone.
    Window *home() const;
    /// Puts it where it belongs now; opens it the first time.
    virtual void place() = 0;
    /// The app is told that the user wants it closed.
    enum Why : uint32_t { OUTSIDE = 1, ESCAPE = 2, BLUR = 4 };
    virtual void ask(Why why) = 0;
    /// Its window goes, and all of it with that.
    void abandon();
    /// Its material, corners and shadow follow what it is asked to look like.
    void dress();

    void setFrame(Rect r, bool animate) override;
    void setPaint(const VeinPaint &p) override;
    bool hits(Point p) override;
    bool leaves() override;
    void gone() override;
protected:
    Size size;
    VeinPaint wanted{};            // its paint as Blood gave it
    VeinColor smoke{};             // of the cover
    bool frosted = false;          // Windows draws its material, at the panel's edges
    float lead() const;            // room around it in a panel, for its shadow and its motion
    void open(bool detached);
    /// Points of the window, or of the screen for a panel, at the scale of `home`.
    void put(Rect to);
    void uncover(double secs);
    void update();                 // what the flags say, after they changed
    /// Another exit when it has none of its own.
    virtual bool fades() { return false; }
private:
    Ref back;                      // what had the focus, in the window it is in
    HWND before = nullptr;         // what had the keyboard
    bool shown = false, begun = false, hid = false;
    void show();
    void begin();                  // of its end
    void close();
};

/// The open ones, the last on top. One on its way out is not among them.
const std::vector<Floating *> &all();
/// The one `n` lies in, or null.
Floating *around(const Node *n);
/// The top one that lets nothing under it be used, in the window `w` is of. Null when there is none.
Floating *topModal(Window &w);
/// Whether the last thing the user did was on the keyboard.
bool byKeyboard();

/// The material behind a node: acrylic within the window, or its solid color where that cannot be.
void frost(Node &n, bool on);

}
