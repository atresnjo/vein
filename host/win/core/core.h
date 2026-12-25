// What the files of the core share. Parts outside of this folder use host.h alone.
#pragma once
#include "../host.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace vein {
class Win;

// ---- main.cpp

/// Ends the process after saying why, as a trap in Blood does.
[[noreturn]] void die(const char *format, ...);
/// Writes to where the log goes, without its "vein: ".
void sayPlainly(std::string text);
/// Of the environment, UTF-8; empty when there is none.
std::string variable(const char *name);
/// The frame clock draws what asked for it.
void wakeFrames();
/// The app's windows are gone, or it was asked to end: asks `mayQuit` first.
void maybeQuit();
bool quitting();
/// Ends the process before it returns: Windows waits for nothing more once it was answered that the session may end.
[[noreturn]] void quitNow();

// ---- loop.cpp

/// The app's Blood as the core calls it. `vein dev` puts itself in between (dev.cpp); every other build has it as it is.
struct Code {
    uint64_t (*open)();
    /// Both answer ~0 when the app cannot go on: `endTrapped` says why.
    uint64_t (*send)(uint64_t app, const uint8_t *events, uint64_t length);
    uint64_t (*take)(uint64_t app, uint8_t *out, uint64_t length);
    /// The code that knows a job which is asked for now, and that code at work with one, on any thread: what it made, or
    /// ~0 for nothing.
    uint64_t (*now)();
    uint64_t (*work)(uint64_t code, const uint8_t *said, uint64_t length);
    /// Events are heard again after a trap, so what they name has to stay.
    bool kept;
};
extern Code code;
[[noreturn]] void endTrapped();

/// Opens the app and tells it where it is; a window is there already.
void startLoop();
bool started();
void put(uint32_t slot, Node *n);
/// How many nodes there are.
size_t nodeCount();
/// A message of a window, or something posted, is being handled for as long as this lives. Nodes that left are destroyed only
/// when none is: what told Blood of a press may be such a node itself, and is still at work.
struct Handling { Handling(); ~Handling(); };
/// The same for something else that a message may still be at work with, a window.
void whenIdle(std::function<void()> f);
/// A node without a slot is no longer one that a `Ref` finds.
void forgotten(const Node &n);
/// A window is being drawn: what Blood hears waits until it is done.
bool drawing();
struct Drawing { Drawing(); ~Drawing(); };
/// Milliseconds since 1970, or VEIN_NOW_MS.
uint64_t nowMs();
int32_t zoneMinutes();

// ---- script.blood

}
extern "C" {
void VeinScriptStart(const uint8_t *path, uint64_t length);
void VeinScriptCanvas();
void VeinScriptFrame();
}
namespace vein {
inline void startScript(const std::string &path) { VeinScriptStart(reinterpret_cast<const uint8_t *>(path.data()), path.size()); }
/// Counted for its `stats`.
inline void canvasDrawn() { VeinScriptCanvas(); }
inline void frameShown() { VeinScriptFrame(); }

// ---- node.cpp

bool invert(Matrix &m);
/// It hides its back, and that is what it shows: where it belongs, or as it is drawn now.
bool turnedAway(const Node &n, bool drawn = false);
inline Point through(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }
inline Matrix times(const Matrix &a, const Matrix &b) {
    return D2D1::Matrix3x2F(a._11 * b._11 + a._12 * b._21, a._11 * b._12 + a._12 * b._22, a._21 * b._11 + a._22 * b._21, a._21 * b._12 + a._22 * b._22,
                            a._31 * b._11 + a._32 * b._21 + b._31, a._31 * b._12 + a._32 * b._22 + b._32);
}
/// It is held at the edge of a scroll view now, over what goes by.
inline bool sticks(const Node &n) { return n.pinned.x != 0 || n.pinned.y != 0; }
/// Whether the pointer meets `n` at `p`, its slop included.
bool inside(Node &n, Point p);
/// The node a press at `p` (in the points of `n`'s parent) belongs to, `n` or one in it.
Node *hit(Node &n, Point p);
/// Sets or clears S_* bits, and what looks different for it.
void setState(Node *n, uint32_t bits, bool on);
void stylesCommitted();

struct Look { VeinColor bg{}, fg{}, border{}; float width = -1, opacity = -1, scale = 1; };
struct Ring { float width = 0; VeinColor color{}; uint32_t line = 0; float gap = 0; };
/// How a node looks now: its paint with its looks over it, on the way there while one fades.
struct Shown { D2D1_COLOR_F bg, border; float width, opacity, scale; Ring ring; };
Shown shown(Node &n);

// ---- draw.cpp

void startDevices();
/// Something said the device is gone: makes all of them again, and has every window draw.
void lostDevice(HRESULT why);
inline bool isLost(HRESULT hr) { return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == D2DERR_RECREATE_TARGET || hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR; }
void drawTree(Draw &d, Node &root, Rect visible);
/// The box around `r` once `m` moved it, and what two have in common.
Rect boxOf(const Matrix &m, Rect r);
Rect overlap(Rect a, Rect b);
inline bool straight(const Matrix &m) { return m._12 == 0 && m._21 == 0; }
/// How a node is drawn now, `around` being the points it lies in: its own opacity and points, and how far it goes outside.
struct Stand { Shown shown; float own; Matrix at; float reach; };
/// False when neither it nor anything in it is drawn. `alone`: without its place and opacity.
bool stand(Node &n, const Matrix &around, bool alone, Stand &out);
/// What the window shows, as a PNG, without the visuals of other devices.
std::string picture(Win &w);

// ---- paint.cpp

struct Composed;
/// Draws what a window shows into sheets that DirectComposition puts together with the visuals of other devices.
class Painter {
public:
    explicit Painter(Win &w);
    ~Painter();
    /// All of it draws again; a node with all in it; what lies there, in points of the window.
    void all();
    void touch(Node &n);
    void stain(Rect r);
    /// `n` goes out of the window with all in it: what lies there draws again.
    void left(Node &n);
    /// Draws and shows what changed. False when that was nothing, or it could not.
    bool draw();
    /// It does not show now.
    void rest();
    /// The window is somewhere else on the screen, which its visuals may need to know.
    void moved();
    void drop();
    void forget(Node &n);
    IDCompositionVisual *above() const { return over.Get(); }
    bool wantsGlass = false; // a node in it shows the system's backdrop
    int failures = 0;        // frames in a row that did not come out

private:
    struct Survey;
    /// The first has the window's color or is clear, those over it are clear. `layer` has the visuals that lie on it.
    struct Sheet {
        Com<IDCompositionVisual> picture, layer;
        Com<IDXGISwapChain1> chain;
        Com<ID2D1Bitmap1> bitmap;
        std::vector<IDCompositionVisual *> has;
    };
    struct Reader { Node *node; Rect from; };
    bool surroundings(const Node &n, Matrix &at, Rect &visible, float &opacity);
    Rect mark(Node &n, const Matrix &around, Rect visible);
    void placeVisuals();
    void roundOff(Node &n, Composed &c);
    void arrange();
    void stack();
    void tellVisuals();
    bool ready();
    HRESULT surface(Sheet &s);
    bool failed(HRESULT hr, const char *what);
    std::vector<RECT> pixelsOf(std::vector<Rect> parts);
    bool drawSheet(size_t i, const std::vector<RECT> &parts, bool everything);

    Win &win;
    // What asked since the last frame, and what that one changed: all, or places in the window's points.
    std::vector<Node *> touched;
    std::vector<Rect> stains, earlier;
    bool whole = true, earlierWhole = true;
    std::vector<Reader> readers;          // what draws from what is below it, and from where
    std::vector<Node *> visuals;          // nodes with one
    std::vector<std::vector<Node *>> order; // those that show, by sheet
    std::vector<Ref> news;                // whose placement is another
    Com<IDCompositionTarget> composition;
    Com<IDCompositionVisual> root, over;
    std::vector<Sheet> sheets;
    size_t used = 1, stacked = 0;         // sheets that are drawn, and that are in the window
    SIZE has{};
    float dots = 0;
    uint32_t generation = 0;
};

// ---- crash.cpp

/// From here on a crash leaves a report.
void startCrashReports();
/// The app is about to end by itself, for this reason: leaves one as well.
void reportCrash(const char *why);

// ---- monitor.blood

extern "C" {
bool VeinMonitorBegin(bool loop);
void VeinMonitorEnd();
void VeinMonitorDrew(Window *w);
}
/// The main thread is at work for as long as this lives, for the performance monitor. `loop`: called by a message loop.
struct Working {
    explicit Working(bool loop = false) : mine(VeinMonitorBegin(loop)) {}
    ~Working() { if (mine) VeinMonitorEnd(); }
    Working(const Working &) = delete;
    bool mine = false;
};
/// Something new shows in it.
inline void windowDrew(Window &w) { frameShown(); VeinMonitorDrew(&w); }

// ---- window.cpp

void startWindows();
/// Makes the app's first window and shows it, once Blood has drawn into it.
void openMain();
void showMain();
/// Windows changed in this batch: shows new ones, takes up their sizes.
void windowsCommitted();
/// Draws the windows that asked. Answers whether one did.
bool drawWindows();
void redrawAll();
Win *mainWindow();
/// What Blood is told of where it is.
std::string environment();
void setTitle(std::string_view title);
void closeAll();
/// Title bars are light or dark as the app is.
void titleBarsFollow();

// ---- pointer.blood: below, once `Win` is there

/// Whether a look of its own follows the pointer. node.cpp
bool hasLooks(const Node &n);

// ---- focus.blood and keys.blood. Those that take a `Win` are written out after it, below.

extern "C" {
bool VeinKeyMessage(Window *w, uint32_t message, WPARAM wp, LPARAM lp, LRESULT *result);
void VeinFocusGone(Node *n, bool left);
void VeinFocusCommitted();
void VeinFocusLeaves(Node *n);
void VeinSetFocus(Window *w, Node *n, uint32_t how);
void VeinWindowKeyboard(Window *w, bool on);
bool VeinTakesRows(Node *n, Window *w);
void VeinClicked();
}
/// A message of the keyboard; true when it was one that is used.
inline bool keyMessage(Win &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result);
/// `n` hides, or with `left` leaves for good.
inline void focusGone(Node &n, bool left = false) { VeinFocusGone(&n, left); }
inline void focusCommitted() { VeinFocusCommitted(); }
/// `n`, or what it is in, is on its way out: the keyboard goes to where a trap for Tab took it from now, not when that is over.
inline void focusLeaves(Node &n) { VeinFocusLeaves(&n); }
/// Gives the keyboard to `n`; null for none.
inline void setFocus(Win &w, Node *n, Focused how);
/// The window got or lost the keyboard.
inline void windowFocus(Win &w, bool on);
/// A press on a row in it gives it the focus: a list that has it for all of its rows.
inline bool takesRows(Node &n, Win &w);
/// A click: the focus does not show from here on.
inline void clicked() { VeinClicked(); }

// ---- scroll.blood, through flat_scroll.cpp

/// A wheel at `scroll`; true when it, or one around it, moved or could have.
bool wheel(Node *scroll, Point delta, bool precise);
/// Keys that scroll the view the focus is in: true when one did.
bool scrollKey(Win &w, UINT vk, uint32_t mods);
void scrollCommitted();
/// Shows the line at `y` of a scroll view's content, with some room around it.
void reveal(Node *scroll, float y);
/// A press that moves content by hand let go.
void scrollLetGo(Node *scroll);

// ---- color.blood

}
extern "C" {
/// `argb` of host.h, with a `VeinColor` in its two halves.
uint32_t VeinColorArgb(uint32_t light, uint32_t dark);
uint32_t VeinColorArgbIn(uint32_t light, uint32_t dark, bool night);
void VeinForgetColors();
void VeinPaperColors(bool on);
bool VeinOnPaper();
}
namespace vein {
/// The palette is read again: dark, the accent or the app's choice changed.
inline void forgetColors() { VeinForgetColors(); }
/// Everything is light while something is drawn for paper.
inline void paperColors(bool on) { VeinPaperColors(on); }
inline bool onPaper() { return VeinOnPaper(); }

// ---- app.blood; host.h's functions for languages are in flat_app.cpp

}
extern "C" {
void VeinLifeChanged(bool active);
void VeinLifeLooks();
void VeinLifeQuitting();
void VeinStartApp();
void VeinExtentsCommitted();
bool VeinRunsRightToLeft();
void VeinTellTexts();
}
namespace vein {
inline void lifeChanged(bool active) { VeinLifeChanged(active); }
/// A window shows, or one went: the app may be in the background now.
inline void lifeLooks() { VeinLifeLooks(); }
inline void lifeQuitting() { VeinLifeQuitting(); }
/// The ear hears the power and the user's languages from here on.
inline void startApp() { VeinStartApp(); }
inline void extentsCommitted() { VeinExtentsCommitted(); }
inline bool runsRightToLeft() { return VeinRunsRightToLeft(); }
/// Has Blood read the app's own texts, resources\\locales.bin.
inline void tellTexts() { VeinTellTexts(); }

/// The curve things that move by themselves follow, 0 to 1.
float glide(float t);

/// A window's inside for the core.
class Win final : public Window {
public:
    HWND window = nullptr;
    Node *content = nullptr;
    float dots = 1;           // pixels per point
    SIZE pixels{};            // of its client area
    bool dirty = true, visible = false, main = false;
    bool floats = false, aside = false; // a panel, one the pointer goes through
    Win *below = nullptr;     // what a panel is over
    uint32_t slot = 0;        // of its K_WINDOW node, 0 for the app's first one
    Ref focusedNode;
    bool key = false;         // it has the keyboard

    // What Blood says of it
    uint32_t cannot = 0;      // 4 floating, 8 not minimizable, 16 not maximizable, 32 not closable, 64 not movable, 1 fixed
    bool bare = false, ownBar = false; // no title bar at all; the content reaches the top, with the buttons over it
    float bar = 32;           // the height of a title bar of its own, as long as no toolbar is in it
    Node *tools = nullptr;    // its toolbar, over the content
    float toolsHeight = 0;
    Node *page = nullptr;     // of a view's window: what Blood puts in it, below the toolbar
    Size minimum;
    Size said;                // the last size Blood was told, or asked for
    bool hidesButtons = false, dragsAnywhere = false, wasPlaced = false;
    uint32_t level = 0;
    std::string name;         // its place is kept under it
    int seeing = 0;
    // The backdrop of the system: what Blood asked for the whole window (DWMSBT_*), and whether a view in it wants one.
    DWORD behind = 1;
    bool glass = false, viewed = false;
    bool flat = false, everywhere = false; // without a shadow; on every desktop
    float sheer = 1;                       // the opacity of all of it
    Painter painter{*this};

    // Full screen
    bool full = false;
    WINDOWPLACEMENT before{sizeof(WINDOWPLACEMENT)};
    LONG_PTR beforeStyle = 0;

    // The buttons of its own bar: HTMINBUTTON, HTMAXBUTTON, HTCLOSE, 0
    int over = 0, held = 0;

    HWND hwnd() const override { return window; }
    float scale() const override { return dots; }
    Node *root() const override { return content; }
    Size size() const override { return {pixels.cx / dots, pixels.cy / dots}; }
    void wake() { if (!dirty) { dirty = true; wakeFrames(); } }
    void redraw() override { painter.all(); wake(); }
    void redraw(Node &n) override { painter.touch(n); wake(); }
    Node *focused() const override { return focusedNode.get(); }
    void focus(Node *n, Focused how) override { setFocus(*this, n, how); }
    IDCompositionVisual *layer() override { return painter.above(); }
    POINT screen(Point p) const override { POINT q{LONG(std::lround(p.x * dots)), LONG(std::lround(p.y * dots))}; ClientToScreen(window, &q); return q; }
    Point fromScreen(POINT p) const override { ScreenToClient(window, &p); return {p.x / dots, p.y / dots}; }
    bool panel() const override { return floats; }
    Window *owner() const override { return below; }
    bool frosted() const override { return floats && glass; }
    bool open() const override { return visible && window && !IsIconic(window); }
    bool active() const override { return key; }
    float titleBar() const override { return ownBar ? std::max(buttons() ? bar : 0, tools ? toolsHeight : 0) : 0; }
    float titleButtons() const override { return buttons() ? strip().w : 0; }
    void setToolbar(Node *bar, float height) override;
    Node *toolbar() const override { return tools; }
    void seeThrough(bool on) override { seeing += on ? 1 : -1; redraw(); }

    bool buttons() const { return ownBar && !full && !hidesButtons; }
    /// Where the buttons are, in points.
    Rect strip() const;
    /// Draws what changed now. False when that was nothing, or there is nothing to draw into.
    bool render();
    void resized();
    /// Gives the content, the toolbar and the page their places.
    void lay();
    /// What a toolbar takes from the content.
    float above() const { return page && tools ? toolsHeight : 0; }
    void drawButtons(Draw &d);
    void drawStrip() { painter.stain(strip()); wake(); }
    /// Has the system draw its backdrop behind it, for a view that lets it through.
    void showBackdrop();
};
/// `hostOf` in the core's own type.
Win *hostWin(Win *w);
/// The window of a message, null for one that is not ours.
Win *winOf(HWND h);

// ---- pointer.blood

extern "C" {
bool VeinPointerMessage(Window *w, uint32_t msg, WPARAM wp, LPARAM lp, LRESULT *result);
void VeinCancelPointer(Window *w);
void VeinCancelPressIn(Window *w);
void VeinRepick();
void VeinPointerGone(Node *n);
bool VeinDragsWindow(Window *w, float x, float y);
bool VeinPointerActs(Node *n);
}
/// A message of the mouse; true when it was one.
inline bool pointerMessage(Win &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) { return VeinPointerMessage(&w, msg, wp, lp, &result); }
/// Ends the press, as if Windows had taken the pointer. With a window: only one that it holds, and the pointer left it.
inline void cancelPointer(Win *w) { VeinCancelPointer(w); }
/// Ends the press `w` holds, if there is one.
inline void cancelPressIn(Win &w) { VeinCancelPressIn(&w); }
/// Looks again at what is under a pointer that rests, after things moved.
inline void repick() { VeinRepick(); }
inline void pointerGone(Node &n) { VeinPointerGone(&n); }
/// At `p` nothing takes a press, and the window moves with it.
inline bool dragsWindow(Win &w, Point p) { return VeinDragsWindow(&w, p.x, p.y); }
/// Whether a press acts on it: it is there to be met at all.
inline bool acts(Node &n) { return VeinPointerActs(&n); }

// ---- focus.blood and keys.blood, for a `Win`

inline bool keyMessage(Win &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) { return VeinKeyMessage(&w, msg, wp, lp, &result); }
inline void setFocus(Win &w, Node *n, Focused how) { VeinSetFocus(&w, n, uint32_t(how)); }
inline void windowFocus(Win &w, bool on) { VeinWindowKeyboard(&w, on); }
inline bool takesRows(Node &n, Win &w) { return VeinTakesRows(&n, &w); }
}
