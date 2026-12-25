// What the files of the core share. Parts outside of this folder use host.h alone.
#pragma once
#include "../host.h"
#include "blood.h"
#include "crash.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace vein {
class Win;

// ---- main.blood and time.blood, through flat_main.cpp

/// Ends the process after saying why, as a trap in Blood does.
[[noreturn]] void die(const char *format, ...);
/// Of the environment, UTF-8; empty when there is none.
std::string variable(const char *name);
/// The frame clock draws what asked for it.
void wakeFrames();
bool quitting();

// ---- script.blood

}
extern "C" {
void VeinScriptFrame();
}
namespace vein {
inline void frameShown() { VeinScriptFrame(); }

// ---- node.blood: host.h's functions for nodes are in flat_node.cpp, and what a `Node` is in C++ in flat.cpp

}
extern "C" {
vein::Node *VeinHit(vein::Node *n, float x, float y);
}
namespace vein {
/// The node a press at `p` (in the points of `n`'s parent) belongs to, `n` or one in it.
inline Node *hit(Node &n, Point p) { return VeinHit(&n, p.x, p.y); }

// ---- paint.blood. window.blood makes a window's painter and holds it.

}
extern "C" {
/// `n` is destroyed: no window knows it from here on.
void VeinPaintEnds(vein::Node *n);
}
namespace vein {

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

// ---- window.blood. flat_window.cpp has host.h's functions for windows and panels, and the C++ object of a window, `Win` below.

}
extern "C" {
void VeinWindowsCommitted();
void VeinSetTitle(const char *text, uint64_t length);
void VeinTitleBarsFollow();
void VeinWindowNodeGone(vein::Node *n);
}
namespace vein {
/// Windows changed in this batch: shows new ones, takes up their sizes.
inline void windowsCommitted() { VeinWindowsCommitted(); }
Win *mainWindow();
/// What Blood is told of where it is.
std::string environment();
inline void setTitle(std::string_view title) { VeinSetTitle(title.data(), title.size()); }
/// Title bars are light or dark as the app is.
inline void titleBarsFollow() { VeinTitleBarsFollow(); }
/// `n` leaves for good: what it said of its window goes with it.
inline void windowGone(Node &n) { VeinWindowNodeGone(&n); }

// ---- pointer.blood

extern "C" {
bool VeinPointerMessage(Window *w, uint32_t msg, WPARAM wp, LPARAM lp, LRESULT *result);
void VeinCancelPointer(Window *w);
void VeinCancelPressIn(Window *w);
bool VeinDragsWindow(Window *w, float x, float y);
bool VeinPointerActs(Node *n);
}
/// A message of the mouse; true when it was one.
inline bool pointerMessage(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) { return VeinPointerMessage(&w, msg, wp, lp, &result); }
/// Ends the press, as if Windows had taken the pointer. With a window: only one that it holds, and the pointer left it.
inline void cancelPointer(Window *w) { VeinCancelPointer(w); }
/// Ends the press `w` holds, if there is one.
inline void cancelPressIn(Window &w) { VeinCancelPressIn(&w); }
/// At `p` nothing takes a press, and the window moves with it.
inline bool dragsWindow(Window &w, Point p) { return VeinDragsWindow(&w, p.x, p.y); }
/// Whether a press acts on it: it is there to be met at all.
inline bool acts(Node &n) { return VeinPointerActs(&n); }

// ---- focus.blood and keys.blood

extern "C" {
bool VeinKeyMessage(Window *w, uint32_t message, WPARAM wp, LPARAM lp, LRESULT *result);
void VeinSetFocus(Window *w, Node *n, uint32_t how);
void VeinWindowKeyboard(Window *w, bool on);
bool VeinTakesRows(Node *n, Window *w);
void VeinClicked();
}
/// A message of the keyboard; true when it was one that is used.
inline bool keyMessage(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) { return VeinKeyMessage(&w, msg, wp, lp, &result); }
/// Gives the keyboard to `n`; null for none.
inline void setFocus(Window &w, Node *n, Focused how) { VeinSetFocus(&w, n, uint32_t(how)); }
/// The window got or lost the keyboard.
inline void windowFocus(Window &w, bool on) { VeinWindowKeyboard(&w, on); }
/// A press on a row in it gives it the focus: a list that has it for all of its rows.
inline bool takesRows(Node &n, Window &w) { return VeinTakesRows(&n, &w); }
/// A click: the focus does not show from here on.
inline void clicked() { VeinClicked(); }

// ---- scroll.blood, through flat_scroll.cpp

/// A wheel at `scroll`; true when it, or one around it, moved or could have.
bool wheel(Node *scroll, Point delta, bool precise);
/// Keys that scroll the view the focus is in: true when one did.
bool scrollKey(Window &w, UINT vk, uint32_t mods);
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
inline bool runsRightToLeft() { return VeinRunsRightToLeft(); }
/// Has Blood read the app's own texts, resources\\locales.bin.
inline void tellTexts() { VeinTellTexts(); }

/// A window of the core's. What it is lies in window.blood's state of it, at `state`; this is the C++ object that `Window` of
/// host.h is for as long as that is a class, and hands each method on to window.blood. Blood reads `state` right after the
/// table of virtual methods: flat_window.cpp holds to that.
class Win final : public Window {
public:
    explicit Win(uint64_t state) : state(state) {}
    const uint64_t state;

    HWND hwnd() const override { return VeinWindowHwnd(this); }
    float scale() const override { return VeinWindowScale(this); }
    Node *root() const override { return VeinWindowRoot(this); }
    Size size() const override { return VeinWindowSize(this); }
    void redraw() override { VeinWindowRedraw(this); }
    void redraw(Node &n) override { VeinWindowRedrawNode(this, &n); }
    Node *focused() const override { return VeinWindowFocused(this); }
    void focus(Node *n, Focused how) override { VeinWindowFocus(this, n, uint32_t(how)); }
    void seeThrough(bool on) override { VeinWindowSeeThrough(this, on); }
    IDCompositionVisual *layer() override { return VeinWindowLayer(this); }
    POINT screen(Point p) const override { return VeinWindowScreen(this, plain::of(p)); }
    Point fromScreen(POINT p) const override { return VeinWindowFromScreen(this, p); }
    bool panel() const override { return VeinWindowPanel(this); }
    Window *owner() const override { return VeinWindowOwner(this); }
    bool frosted() const override { return VeinWindowFrosted(this); }
    bool open() const override { return VeinWindowOpen(this); }
    bool active() const override { return VeinWindowActive(this); }
    float titleBar() const override { return VeinWindowTitleBar(this); }
    float titleButtons() const override { return VeinWindowTitleButtons(this); }
    void setToolbar(Node *bar, float height) override { VeinWindowSetToolbar(this, bar, height); }
    Node *toolbar() const override { return VeinWindowToolbar(this); }
};
/// `hostOf` in the core's own type.
Win *hostWin(Win *w);
/// The window of a message, null for one that is not ours.
Win *winOf(HWND h);
}
