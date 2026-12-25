// Numbers and plain structs of the Windows host, as C has them. Nothing is compiled from this file and no C++ includes it: the host is
// Blood, but for core/crash.cpp. tools/windows/bind reads it, with blood.h, and writes host/win/api.blood, where a `VeinColor` is
// `host.Color` and `K_BOX` is `host.K_BOX`. What a node, a window, a key and the rest do is in node.blood beside it.
#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <wincodec.h>
#include <cstdint>

// The same numbers as vein/types.blood.
enum { K_BOX = 1, K_TEXT, K_BUTTON, K_FIELD, K_AREA, K_SWITCH, K_ICON, K_SCROLL, K_CANVAS, K_MATERIAL, K_SEGMENTS, K_SPINNER, K_TABS, K_NATIVE, K_SHEET = 32, K_COMMAND, K_MENU_ITEM, K_LISTEN, K_OVERLAY, K_WINDOW };
enum { F_TAP = 1, F_DOUBLE = 2, F_DRAG = 4, F_PRIMARY = 8, F_WINDOW_DRAG = 16, F_DRAG_Y = 32, F_MENU = 64, F_PRESS = 128, F_SHADOW = 256, F_ANIMATE = 512 };
enum { EV_START = 1, EV_TAP, EV_TEXT, EV_TOGGLE, EV_PICK, EV_SCROLL, EV_SUBMIT, EV_REPLY, EV_DRAG, EV_CLOSE, EV_NAMED, EV_CHANGE, EV_DOUBLE, EV_ENV, EV_MENU, EV_CUSTOM, EV_WORK };

typedef struct { uint32_t light, dark; } VeinColor;
typedef struct { VeinColor bg, hover, border; float borderWidth, radius, opacity; uint32_t flags; } VeinPaint;
typedef struct {
    float size; uint32_t weight, mono; VeinColor fg; uint32_t align, lines;
    const char *text; uint32_t textLen; const uint8_t *data; uint32_t dataLen;
    uint32_t slot; // 0 for text that is only measured
} VeinText;

namespace vein {

// ---- What Blood alone knows from inside: these are addresses. node.blood has what they can do

/// One slot's node: `NodeBox` of node.blood.
struct Node;
/// A window of the app's, or a panel: the state that core/window.blood keeps of it.
struct Window;
/// What a node draws with: a `DrawGiven` of core/blood.h.
struct Draw;
/// A key that went down or up: `KeyBox` of node.blood.
struct Key;

/// Bytes, from the first to after the last. Null when there are none: for a facet the node lost.
struct Reader { const uint8_t *at, *end; };

// ---- Geometry: points, y down, from the top left of the parent's inside

struct Point { float x, y; };
struct Size { float w, h; };
struct Rect { float x, y, w, h; };
using Matrix = D2D1_MATRIX_3X2_F;

// ---- Devices and drawing

/// One set for the process, made on the UI thread. After a device loss they are made again and `generation` grows:
/// anything made from an older generation (bitmaps, brushes, swap chains) is made again before it is drawn.
struct Gfx {
    ID3D11Device *d3d;
    IDXGIDevice *dxgi;
    ID2D1Factory1 *d2dFactory;
    ID2D1Device *d2d;
    ID2D1DeviceContext *dc; // the one all windows draw with, one after the other
    IDCompositionDevice *dcomp;
    IDWriteFactory *dwrite; // device independent, any thread
    IWICImagingFactory *wic;
    uint32_t generation;
};

/// Where a node that composes a visual of its own is, for that visual: in window pixels.
struct Placement {
    Matrix at;          // the node's top left and turn, in pixels
    Rect bounds;        // the node in its own points
    D2D1_RECT_F clip;   // what the nodes around it leave visible, in window pixels
    float opacity;
    bool shown;         // false while it is not drawn at all (hidden, scrolled away, its window minimized)
};

/// The colors and the opacity a node is drawn with.
struct Seen { D2D1_COLOR_F bg, border; float opacity; };

// ---- Input

enum { P_DOWN = 1, P_MOVE = 2, P_UP = 4, P_CANCEL = 8, P_HOVER = 16, P_WHEEL = 32, P_LEAVE = 64 };
/// The last is for `NodeCalls.press` alone: the pointer that hovered over it went.
/// Modifier bits as Blood reads them with a pointer: Shift 1, Ctrl 2 (Command on the Mac), Alt 4. Keys also know the
/// Windows key.
enum { M_SHIFT = 1, M_CTRL = 2, M_ALT = 4, M_WIN = 8 };

/// A pointer event on a node that handles the pointer itself, in its own points.
struct Press {
    uint32_t phase;
    Point at;
    Point delta;     // a wheel's, in points; Shift with a plain wheel turns it sideways
    uint32_t button; // 0 left, 1 right, 2 middle
    uint32_t clicks;
    uint32_t mods;
    int wheel[2];    // a wheel's as Windows gives it, sideways and down: 120 for one notch
    uint32_t hand;   // HAND_*: a finger's or a pen's; 0 the mouse
};
enum { HAND_FINGER = 1, HAND_PEN = 2 };

// ---- Nodes

/// The transform facet (7): moved by x, y, scaled, turned in degrees around ox, oy (shares of the size), tilted about
/// the horizontal (rx) and the vertical axis (ry), flat as on the Mac. Then motion's: skewed by kx, ky degrees before all
/// that, and `back`, by which it is gone, for the eye and the pointer, while it is turned away. All zeros is no pose that changes
/// nothing: that has a scale of 1 and turns around the middle, as `host.no_pose()`.
struct Pose { float x, y, sx, sy, turn, ox, oy, rx, ry, kx, ky; bool back; };

enum { S_HOVERED = 1, S_PRESSED = 2, S_FOCUSED = 4, S_WITHIN = 8 };
/// What the root of an overlay is, for the keyboard: nothing under it can be used, or it is never gone into.
enum { FLOATS = 1, FLOATS_MODAL = 2, FLOATS_ASIDE = 4 };

// ---- Scrolling

/// Where a scroll view is, from the top left of its content. `at` goes from `-inset` (left, top, right, bottom) to what the
/// content has more than the view, with the inset there.
struct Scrolled { Point at; Size content, view; float inset[4]; float zoom; };
/// How a scroll view may be moved, facet 12 and its snapping.
enum { SCROLL_STIFF = 4, SCROLL_LOCKED = 16, SCROLL_REFRESH = 128, SCROLL_REFRESHING = 256 };
struct Scrolls { uint32_t flags, dismiss; float slows; bool snaps; };
/// Its content at a scale. Smaller than the view it is in the middle when it `centers`, counted as `wide` when that is not 0; else at
/// its start.
struct Zoomed { float scale, wide; bool centers; };

} // namespace vein
