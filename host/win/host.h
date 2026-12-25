// The Windows half of Vein: what every part of host/win builds on. It speaks the protocol of vein/runtime.blood; the core
// (host/win/core) reads operations, keeps the node tree, owns the windows and draws, and the parts register for
// their facets, kinds, components, services and sources. docs/windows.md says which part owns what.
#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

// What the app exports, and Blood's record of a trap.
extern "C" {
uint64_t vein_open(void);
uint64_t vein_send(uint64_t app, const uint8_t *events, size_t length);
uint64_t vein_take(uint64_t app, uint8_t *out, size_t length);
int32_t blood_cdylib_last_trap(void);
const char *blood_last_trap_msg(void);
void blood_thread_leave(void);
}

namespace vein {

template <class T> using Com = Microsoft::WRL::ComPtr<T>;
class Node;
class Window;

// ---- The app

/// Who the app is, from the resource `VEIN` the build puts in its program: a line `KEY=VALUE` each. Without it the
/// program's name, and `vein.NAME` as the id.
struct App {
    std::string id, name, version, build;
    std::vector<std::string> schemes, languages; // of its links; of its own texts
    std::vector<std::string> files; // the types of files it opens, as extensions or by Apple's names
    float width = 1000, height = 680, minWidth = 480, minHeight = 360; // its first window, in points
};
const App &app();
/// Where the app keeps its own files (`VEIN_DATA`, else %LOCALAPPDATA%\\ID), what it may lose, and what came with it.
const std::wstring &dataFolder();
const std::wstring &cacheFolder();
const std::wstring &resourceFolder();
/// A path Blood gives: whole as it is, else among what came with the app.
std::wstring file(std::string_view path);
/// Run by `vein run`, which shows what an app logs.
bool developing();
/// Runs once on the UI thread, before the first window. When one answers false, the app ends at once.
void atLaunch(std::function<bool()> fn);
/// Runs once on the UI thread, when the app ends.
void atEnd(std::function<void()> fn);
/// Ends the app without asking.
void quit();
/// Opens a link, a file or a folder as Explorer would. The error, or 0.
DWORD openOutside(const std::wstring &what);

// ---- Bytes and strings

/// Reads fields in the order Blood's `put_*` wrote them. Reading past the end gives zeros.
struct Reader {
    const uint8_t *at = nullptr, *end = nullptr;
    /// False for a facet the node lost.
    bool has() const { return at != nullptr; }
    uint32_t u32() { uint32_t v = 0; if (at && at + 4 <= end) memcpy(&v, at, 4); if (at) at += 4; return v; }
    bool flag() { return u32() != 0; }
    float f32() { uint32_t v = u32(); float f; memcpy(&f, &v, 4); return f; }
    VeinColor color() { VeinColor c; c.light = u32(); c.dark = u32(); return c; }
    /// A string, or bytes written with `blob`: length, bytes, padding to four.
    std::string_view str() {
        uint32_t n = u32();
        if (!at || at > end || n > size_t(end - at)) return {};
        std::string_view s((const char *)at, n);
        at += (n + 3) & ~3u;
        return s;
    }
    std::string_view data() { return str(); }
};

/// Writes fields for Blood's `get_u32`, `get_f32` and `get_str`.
struct Bytes {
    std::string b;
    void u32(uint32_t n) { b.append((const char *)&n, 4); }
    void f32(float n) { b.append((const char *)&n, 4); }
    void str(std::string_view s) { u32(uint32_t(s.size())); b.append(s); while (b.size() % 4) b.push_back(0); }
    operator std::string_view() const { return b; }
};

std::wstring wide(std::string_view utf8);
std::string narrow(std::wstring_view utf16);
/// Writes to the debugger and to stderr, with "vein: " in front.
void log(const char *format, ...);
/// Logs "vein: not on Windows yet: `what`" the first time it is asked with that `what`, never again.
void notYet(std::string_view what);

// ---- Geometry: points, y down, from the top left of the parent's inside

struct Point { float x = 0, y = 0; };
struct Size { float w = 0, h = 0; };
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    D2D1_RECT_F d2d() const { return {x, y, x + w, y + h}; }
};
using Matrix = D2D1_MATRIX_3X2_F;

// ---- Colors

/// Whether the app shows dark now: the app's own choice, else the user's.
bool dark();
/// Whether the user has a contrast theme on. The system colors are its own then, and what a part draws with others takes
/// `contrastColor`: COLOR_WINDOW, COLOR_WINDOWTEXT, COLOR_BTNFACE, COLOR_BTNTEXT, COLOR_HIGHLIGHT, COLOR_HIGHLIGHTTEXT,
/// COLOR_GRAYTEXT, COLOR_HOTLIGHT, as 0xAARRGGBB.
bool contrast();
uint32_t contrastColor(int which);
/// Whether Windows lets anything shine through now: the user's choice, and not while the battery is spared.
bool translucent();
/// A color as it shows now (light or dark, a system color, a mix), as 0xAARRGGBB; 0 for clear.
uint32_t argb(VeinColor c);
/// The same as it would show in the light or the dark, for a picture that is not drawn for the screen.
uint32_t argb(VeinColor c, bool dark);
/// The same for Direct2D, not premultiplied.
D2D1_COLOR_F color(VeinColor c);
inline bool clear(VeinColor c) { return (argb(c) >> 24) == 0; }

// ---- Devices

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
const Gfx &gfx();

// ---- Drawing

/// What a node draws with. `dc` works in points (its DPI is the window's) and its transform puts 0, 0 at the
/// node's top left; push and pop clips and layers in pairs. `opacity` is the node's with its ancestors'.
struct Draw {
    ID2D1DeviceContext *dc; // a Decor may put one of its own here from its `push` to its `pop`, to take what is drawn
    Window *window;
    float scale; // pixels per point
    float opacity;
    Matrix at;   // the node's points to the window's
    bool picture = false; // drawn into a picture, not into the window: nothing outside of `dc` is moved for it
    bool paper = false; // for a printer: no scroll bars, shadows, focus or materials
    // The core's: which sheet of the window this is for, -1 for all of it, and how many layers it is pushed into.
    int sheet = -1, layers = 0;
};

/// Layers and clips that stay open while a node's children draw, for `Decor::push` and `pop`; the last one opened is left
/// first. Opened by hand, one would keep what lies in it from being read by a material or a shader.
void enter(Draw &, const D2D1_LAYER_PARAMETERS1 &);
void enter(Draw &, const D2D1_RECT_F &clip);
void leave(Draw &);
/// Does this with those that are open closed, so that the window's picture has all that was drawn so far.
void outside(Draw &, const std::function<void()> &);

/// Where a node that composes a visual of its own is, for that visual: in window pixels.
struct Placement {
    Matrix at;          // the node's top left and turn, in pixels
    Rect bounds;        // the node in its own points
    D2D1_RECT_F clip;   // what the nodes around it leave visible, in window pixels
    float opacity;
    bool shown;         // false while it is not drawn at all (hidden, scrolled away, its window minimized)
};

/// Data a part keeps on a node, as associated objects on Apple. Destroyed with the node.
struct Extra {
    virtual ~Extra() = default;
    /// The node is leaving for good, before any of it is destroyed.
    virtual void gone(Node &) {}
};

/// On a view among words while a selection of the system's color is on them: what is drawn in it in the words' color, as a
/// formula is, takes the color of the letters on the selection. Clear while there is none.
struct Lit : Extra { VeinColor words{}, on{}; };

/// What a part adds to how a node is drawn (gradients, shadows, masks, filters). The order for one node:
/// push, under, the fill (or `fill`), filled, `Node::draw`, the children, over, the border (or `edge`), pop.
struct Decor : Extra {
    virtual void push(Draw &, Node &) {}
    virtual void under(Draw &, Node &) {}
    /// True when it drew the fill itself, and the plain one is left out.
    virtual bool fill(Draw &, Node &) { return false; }
    virtual void over(Draw &, Node &) {}
    /// True when it drew the border itself.
    virtual bool edge(Draw &, Node &) { return false; }
    virtual void pop(Draw &, Node &) {}
    /// After the fill, before `Node::draw`: what lies on the background and under the content.
    virtual void filled(Draw &, Node &) {}
    /// Whether a point of the node (its own points) is there to be met: a cut or a hole answers no.
    virtual bool reaches(Node &, Point) { return true; }
    /// How far it draws outside the node, in points. What it draws further out is cut off, or stays when it should not.
    virtual float reach(Node &) { return 0; }
    /// How far around the node what it draws depends on what lies below: a blurred backdrop, say. -1 when it does not. It
    /// draws anew whenever something there does.
    virtual float reads(Node &) { return -1; }
    /// Whether `over` or `edge` draws on `part` of the node (its own points) and has to show there above a visual of another
    /// device, a video in it.
    virtual bool tops(Node &, Rect part) { return false; }
};

// ---- Input

enum { P_DOWN = 1, P_MOVE = 2, P_UP = 4, P_CANCEL = 8, P_HOVER = 16, P_WHEEL = 32, P_LEAVE = 64 };
/// The last is for `Node::press` alone: the pointer that hovered over it went.
/// Modifier bits as Blood reads them with a pointer: Shift 1, Ctrl 2 (Command on the Mac), Alt 4. Keys also know the
/// Windows key.
enum { M_SHIFT = 1, M_CTRL = 2, M_ALT = 4, M_WIN = 8 };
uint32_t mods();

/// A pointer event on a node that handles the pointer itself, in its own points.
struct Press {
    uint32_t phase;
    Point at;
    Point delta;     // a wheel's, in points; Shift with a plain wheel turns it sideways
    uint32_t button; // 0 left, 1 right, 2 middle
    uint32_t clicks;
    uint32_t mods;
    int wheel[2] = {}; // a wheel's as Windows gives it, sideways and down: 120 for one notch
    uint32_t hand = 0; // HAND_*: a finger's or a pen's; 0 the mouse
};
enum { HAND_FINGER = 1, HAND_PEN = 2 };

/// A key on the node with the keyboard focus. `chord` is as `View.keys` writes one, with the modifiers in the order
/// ctrl, alt, shift, win: "ctrl+shift+k", "pagedown", "f5".
struct Key {
    UINT vk, scan;
    bool down, repeat;
    uint32_t mods;
    std::string chord;
    /// Whether it is what `chord` in the app's writing means here: "cmd+shift+n".
    bool is(std::string_view chord) const;
};

/// How the focus came: by the app or a click, or by Tab and Shift+Tab, which select what is in a field.
enum class Focused { Told, Clicked, Next, Previous };

// ---- Nodes

/// A node by its slot and id, which stays safe to ask after the node went and its slot was given to another.
struct Ref {
    uint32_t slot = 0;
    uint64_t id = 0;
    Ref() = default;
    Ref(const Node *n);
    Node *get() const;
    explicit operator bool() const { return get() != nullptr; }
};

/// The transform facet (7): moved by x, y, scaled, turned in degrees around ox, oy (shares of the size), tilted about
/// the horizontal (rx) and the vertical axis (ry), flat as on the Mac. Then motion's: skewed by kx, ky degrees before all
/// that, and `back`, by which it is gone, for the eye and the pointer, while it is turned away.
struct Pose { float x = 0, y = 0, sx = 1, sy = 1, turn = 0, ox = 0.5f, oy = 0.5f, rx = 0, ry = 0, kx = 0, ky = 0; bool back = false; };
/// What a pose does to something of that size: skewed, scaled, turned about y, about x, made flat, turned, moved.
Matrix poseMatrix(const Pose &p, Size size);

enum { S_HOVERED = 1, S_PRESSED = 2, S_FOCUSED = 4, S_WITHIN = 8 };
/// What the root of an overlay is, for the keyboard: nothing under it can be used, or it is never gone into.
enum { FLOATS = 1, FLOATS_MODAL = 2, FLOATS_ASIDE = 4 };

/// One slot's node. The core makes boxes; a part that registered for a kind or a component makes its own subclass.
/// Everything here is touched on the UI thread only.
class Node {
public:
    Node();
    virtual ~Node();
    Node(const Node &) = delete;
    Node &operator=(const Node &) = delete;

    uint32_t slot = 0, kind = K_BOX;
    const char *component = ""; // of a `K_NATIVE`: its name
    uint64_t id;              // never the same twice in the process
    Node *parent = nullptr;   // the node it lies in: what `inside()` answered of the one Blood put it in
    Ref from;                 // for a kind that floats (a window, a sheet, a menu's item): the node it is described in
    Window *host = nullptr;   // on a window's root: the window
    std::vector<Node *> children; // in drawing order, the last on top; owned by the core
    Rect frame;               // in the parent's inside
    Rect drawn;               // where it is drawn: `frame`, or on the way there
    Point pinned;             // moved by this much while it sticks to the edge of a scroll view
    float fade = 1;           // a share of its opacity, for what comes and goes
    uint32_t state = 0;       // S_*: kept by the core, for looks and for parts that draw a control
    VeinPaint paint{};        // opacity 1 until Blood says otherwise
    Pose pose;
    bool posed = false;       // it has a transform; its skew and `back` count without it
    // Motion's: what stands in for the matrix of its pose, while it is drawn, and for the pointer and `toWindow`.
    std::optional<Matrix> way, rests;
    bool leaving = false;     // Blood removed it, and it is on its way out: it takes nothing and tells nothing
    float corners[4] = {};    // top left, top right, bottom right, bottom left; facet 8 or `paint.radius`
    bool smooth = true;       // continuous corners
    float widths[4] = {};     // of the border per side, left, top, right, bottom, when `sided`
    VeinColor sides[4] = {};
    uint32_t line = 0;        // 0 solid, 1 dashed, 2 dotted
    float dash = 0, gap = 0;
    bool sided = false;       // facet 8 says how its border is; widths of 0 and clear colors are `paint`'s
    bool cornered = false;    // facet 8 gave it its corners
    int clip = -1;            // facet 206: -1 when it has rounded corners, 0 never, 1 always
    bool hidden = false;      // facet 615
    bool carries = false;     // something can be dragged out of it, so a press on it is not the window's
    bool heeds = false;       // it takes a gesture, a pinch or a swipe, so the pointer meets it although it takes no press
    bool rowsMove = false;    // what is right in it can be dragged to another place, so the pointer meets that
    uint32_t role = 0;        // facet 2: its place in `Role` of vein/facet.blood
    uint32_t dir = 0;         // facet 420: 0 as the app runs, 1 left to right, 2 right to left
    uint32_t floats = 0;      // FLOATS*: it lies above a window, and belongs to the node in `from`

    // What the operations do. Parts override them for their kinds; the box's are the core's.
    virtual void setFrame(Rect r, bool animate);
    virtual void setPaint(const VeinPaint &p);
    virtual void setText(const VeinText &) {}
    virtual void setValue(uint32_t value, bool disabled) {}
    virtual void setContent(Size) {}      // scroll views
    virtual void args(Reader) {}          // components: all their arguments, each time they change
    virtual Node *inside() { return this; } // where children go
    virtual void gone() {}                // leaving for good, after its children
    /// Blood removes it, and nothing in it has heard of that yet. True keeps it, whole and drawn in its place, until
    /// `release`. From then on it and all in it have slots Blood does not know: a `Ref` from before finds nothing, one made
    /// later does, and events of theirs go nowhere. When what is around it goes, so does it.
    virtual bool leaves();

    /// Its content: above the fill, below the children. It comes when something of what it covers is drawn again, once for
    /// each part of the window, clipped to that; so it draws the same until `redraw` says that it is another.
    virtual void draw(Draw &) {}
    /// How far `draw` goes outside the node, in points. What it draws further out is cut off, or stays when it should not.
    virtual float reach() { return 2; }
    /// A press at `p` (its own points) is its own. The core's answer: inside its outline, and active.
    virtual bool hits(Point p);
    /// It takes a press at `p` before its children do: a scroll bar over the content.
    virtual bool covers(Point) { return false; }
    /// It takes the keyboard by itself (text fields), without a focus facet.
    virtual bool focusable() { return false; }
    /// Whether a press at `p` brings it the focus: asked after it heard of one by the mouse, before it hears of a finger's. False
    /// leaves the focus where it is.
    virtual bool focuses(Point p) { return true; }
    /// Text is typed into it: a key that writes a character goes there, and not to the chords of what is around it.
    virtual bool types() { return false; }
    virtual void focus(bool on, Focused how) {}
    /// Keys and window messages (WM_CHAR, WM_IME_*) while it has the focus; true when it used them.
    virtual bool key(const Key &) { return false; }
    virtual bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result) { return false; }
    /// The pointer, for a node that follows it itself (text selection, a web page). True for P_DOWN takes the press:
    /// it hears of all until P_UP or P_CANCEL. It gets P_HOVER and P_LEAVE while no button is held, and P_WHEEL, which
    /// goes on to what is around it unless it answers true.
    virtual bool press(const Press &) { return false; }
    /// Which ways a finger that drags from there is its own, and not for the scroll view around it: 1 sideways, 2 up and down.
    /// Where it answers both it hears P_DOWN at once. Else, in what scrolls, only when the finger drags a way that is its own or
    /// nothing's, when it stays for a moment, or when a tap ends; and P_CANCEL if a scroll view takes the finger after all.
    virtual uint32_t drags(Point) { return 0; }
    /// Which ways it scrolls what is in it itself, by P_WHEEL: a finger that drags over it rolls it then, with `Press::hand` set
    /// and each step to be shown at once.
    virtual uint32_t rolls() { return 0; }
    /// Two fingers on it, for one that zooms itself, a map: P_DOWN, P_MOVE with how many times further apart they are than at
    /// the last step, P_UP or P_CANCEL, with the point between them. Asked with 0 first whether it wants them.
    virtual bool pinch(uint32_t phase, Point between, float wider) { return false; }
    /// A FACET_CURSOR number for where the pointer is, 0 for none.
    virtual uint32_t cursor(Point) { return 0; }
    /// A cursor that is no FACET_CURSOR (a web page's), which counts before `cursor`.
    virtual HCURSOR systemCursor(Point) { return nullptr; }
    /// A visual another device draws (a web page, video): above what Direct2D draws before it, below what comes later in the
    /// tree. `redraw` says that it is another, or none.
    virtual IDCompositionVisual *visual() { return nullptr; }
    virtual void placed(const Placement &) {}

    Window *window() const;
    /// It draws again before the next composition, with all in it: how it looks, where it is or what is in it changed.
    void redraw();
    /// Its points to its window's, through the transforms and scroll offsets around it, and back.
    Matrix toWindow() const;
    Point local(Point inWindow) const;
    /// Its shape with its corners, `inset` points inside its frame, at 0, 0.
    Com<ID2D1Geometry> outline(float inset = 0) const;
    bool rounded() const;
    bool live() const; // still in its slot
    /// The node around it: where a kind that floats is described, else its parent.
    Node *outward() const;

    template <class T> T *get() const {
        for (auto &e : extras) if (e.first == key<T>()) return static_cast<T *>(e.second.get());
        return nullptr;
    }
    template <class T> T &ensure() {
        if (T *t = get<T>()) return *t;
        extras.emplace_back(key<T>(), std::make_unique<T>());
        return *static_cast<T *>(extras.back().second.get());
    }
    template <class T> void drop() {
        for (size_t i = 0; i < extras.size(); i++) if (extras[i].first == key<T>()) {
            undecorate(extras[i].second.get());
            extras.erase(extras.begin() + i);
            return;
        }
    }
    /// Has a Decor that is one of its extras take part in drawing it, or no longer.
    void decorate(Extra *d);
    void undecorate(Extra *d);

    std::vector<std::pair<const void *, std::unique_ptr<Extra>>> extras;
    std::vector<Decor *> decors;
    /// The core's: what it covered in its window when it was drawn last, with all in it and by itself, and the sheets of the
    /// window it begins and ends in.
    struct Last { Rect all, own; uint8_t from = 0, to = 0; bool touched = false, known = false, paints = false, edged = false; } last;
private:
    template <class T> static const void *key() { static const char k = 0; return &k; }
};

inline Ref::Ref(const Node *n) : slot(n ? n->slot : 0), id(n ? n->id : 0) {}
/// What is in a slot, or null.
Node *at(uint32_t slot);
/// The end of a node that answered `leaves`: it hears `gone` with all that is in it and is destroyed, once nothing uses it.
void release(Node &n);
/// What `n` with all that is in it draws, in its own points from 0, 0 on, without its place, transform and opacity.
/// A recording: it can be drawn at any scale, for as long as the bitmaps in it live and `gfx().generation` stays the same.
/// Null when it could not be made. Visuals of other devices are not in it.
Com<ID2D1Image> picture(Node &n);
/// A rectangle with round corners as nodes have them: top left, top right, bottom right, bottom left; `smooth` for continuous.
Com<ID2D1Geometry> shape(Rect r, const float corners[4], bool smooth);
/// Its frame and transform, to the parent's points: where it belongs, and where it is drawn now, on the way there too.
Matrix placeOf(const Node &n);
Matrix drawnAt(const Node &n);
/// Whether what the host lays out in `n` runs from right to left: its facet 420, else as the app does.
bool rightToLeft(const Node *n = nullptr);
/// Puts a node the host made itself, or one that floats, in another one. One without a slot stays above those with one.
void putIn(Node *n, Node *to);
/// Gives a node the host made itself a slot, for one that lies among those with one and not above them. Its events still go
/// nowhere. A `Ref`, a press, the focus and the pointer find those without a slot too, once they are in the tree.
void seat(Node *n);
/// Takes a node the host made itself out of the tree, with what is in it, and destroys it once nothing uses it.
void putAway(Node *n);
/// Whether `n` is `around` or in it, going on from what floats to where it is described.
bool isIn(const Node *n, const Node *around);
/// What a press at `p` of a window would be for, or null.
Node *under(Window &w, Point p);
/// The part of a node that the ones around it leave to be seen, in points of its window; empty when there is none.
Rect seenOf(const Node &n);
/// The color the look of a box around `n` gives its words and symbols now (facet 1); false when none does.
bool tint(const Node *n, VeinColor &out);
/// Makes the shape of `n` a hole in what its window drew so far, through which the backdrop Windows draws behind the window
/// shows. For drawing only. False where there is none to show: then `n` is filled with a color.
bool punch(Draw &d, Node &n);
/// A brush of the shared device context, in this color until the next call. For drawing only, on the UI thread.
ID2D1SolidColorBrush *brush(D2D1_COLOR_F c);
inline ID2D1SolidColorBrush *brush(VeinColor c) { return brush(color(c)); }

// ---- Windows

class Window {
public:
    virtual ~Window() = default;
    virtual HWND hwnd() const = 0;
    /// Pixels per point: its monitor's DPI / 96.
    virtual float scale() const = 0;
    /// The node its content is in, as large as its client area.
    virtual Node *root() const = 0;
    virtual Size size() const = 0;
    /// All of it draws again. For one node there is `Node::redraw`, which costs less.
    virtual void redraw() = 0;
    virtual void redraw(Node &n) = 0;
    virtual Node *focused() const = 0;
    virtual void focus(Node *n, Focused how = Focused::Told) = 0;
    /// Clears to nothing instead of the window's color, for a backdrop of the system behind it. Counted: every
    /// `true` needs its `false`.
    virtual void seeThrough(bool on) = 0;
    /// For visuals that belong to no node, above all of the window. Another one after `gfx().generation` grew.
    virtual IDCompositionVisual *layer() = 0;
    /// A point of its content in screen pixels, for menus, tooltips and input methods.
    virtual POINT screen(Point inWindow) const = 0;
    /// And back.
    virtual Point fromScreen(POINT p) const = 0;
    /// It is a panel: no window to the user, but something that floats over one. Then `owner` is the window or panel it
    /// belongs to, null for one of its own, such as the menu of an icon in the taskbar.
    virtual bool panel() const = 0;
    virtual Window *owner() const = 0;
    /// Windows draws what is behind it, blurred: where it cannot, a frosted panel fills itself.
    virtual bool frosted() const = 0;
    /// It is on the screen, or could be: not hidden, not minimized.
    virtual bool open() const = 0;
    /// The keyboard is with it.
    virtual bool active() const = 0;
    /// How far down its title bar goes over the content, 0 where there is none.
    virtual float titleBar() const = 0;
    /// How much of the end of that its buttons take, always on the right.
    virtual float titleButtons() const = 0;
    /// Lays `bar`, a node the host made itself, along the top of the window, `height` points high; null takes it out, for the
    /// caller to put away. It goes when the window does. Where the content reaches under a title bar of the window's own, that
    /// is as high as the bar and the bar lies in it; elsewhere the window has the bar over what the app put in it, which keeps
    /// its size. Never while operations are applied.
    virtual void setToolbar(Node *bar, float height = 0) = 0;
    virtual Node *toolbar() const = 0;
    static Window *of(HWND h);
};
/// Draws what a window shows for paper, in the light look and as words where there are words, with the transform `dc` has.
/// `dc` is one of `gfx().d2d`, between its BeginDraw and EndDraw. On the UI thread.
void drawForPaper(ID2D1DeviceContext *dc, Window &w);
/// The open windows, the app's first one first, and their panels.
const std::vector<Window *> &windows();
/// The window the user is in, else the first one. Never a panel.
Window *front();
/// The innermost node that `wanted` says yes to of those at `p`, a point of the window. What takes a press hides what is
/// behind it, as it does for the pointer.
Node *under(Window &w, Point p, const std::function<bool(Node &)> &wanted);
/// `w`, or for a panel the window it came from in the end. Null for a panel of its own.
Window *hostOf(Window *w);

/// A panel: a window without a frame over another. The pointer goes through wherever nothing in it takes a press, and through
/// all of it when it is `aside`. It gets the keyboard by `focus` or `SetFocus`, never by a press. `frosted` has Windows
/// draw acrylic, round corners and a shadow, to the panel's edges; otherwise, and where Windows has no acrylic now, it is
/// clear, and `Window::frosted` says no. It shows with `placePanel`.
Window *openPanel(Window *over, bool aside, bool frosted);
/// `to` in pixels of the screen, at `scale` pixels per point; shows it when it was not.
void placePanel(Window *panel, const RECT &to, float scale);
/// Its acrylic, corners and shadow go at once, for they cannot fade: what is in it has a color of its own from here on.
void thawPanel(Window *panel);
/// Takes it off the screen, until it is placed again.
void hidePanel(Window *panel);
/// It is gone after this. Nodes of Blood's in it have to be out of it already.
void closePanel(Window *panel);

/// What an app wrote with `View.command`: a shortcut, and an entry of `menu` when that is not empty.
struct Shortcut { uint32_t slot; std::string menu, title, chord; bool off; };
std::vector<Shortcut> shortcuts();
/// What has the focus in `w`, and then what is around it, hears a key as if it came after `hooks().key`. True when used.
bool keyToFocus(Window &w, const Key &k);
/// A key that a view with a window of its own in `w` got (a web page), for the app's commands and all that hears keys here.
/// True when something used it; then the view leaves it alone.
bool keyTo(Window &w, UINT vk, UINT scan, bool down, bool repeat);
/// The same for a chord nobody pressed: "cmd+c".
bool chordToFocus(Window &w, std::string_view chord);
/// The key a chord is typed with on this keyboard; its `vk` is 0 when there is none.
Key keyFor(std::string_view chord);
/// `window act` of desktop/window.blood on the window in front: 0 minimize, 2 zoom, 3 full screen, 5 to the front, 8 close.
void actOnFront(uint32_t what);
/// `Cmds.tell` from the host: false when nobody offers the service.
bool tell(std::string_view service, std::string_view args = {});
/// Driven by a script: its windows are off the screen, it opens nothing outside and asks nobody.
bool scripted();
/// Moves the focus to the next stop of Tab after (before) `from`.
void focusNext(Node *from, bool forward);
/// Ends a press that is held now, as if Windows had taken the pointer: what opened a menu does not hear of the rest.
void cancelPress();
/// The press that is held is for something else from now on: what it was on hears P_CANCEL and nothing happens on release.
/// Who follows the pointer beside it (`hooks().pointer`, facet 640) goes on hearing.
void pressTaken();
/// Asks the app for the context menu of what a press meets, as the right button does. False when nothing there has one.
bool askMenu(Node *under);
/// Where on the screen the pointer is: the finger or pen that pressed last, or the mouse once that moved.
POINT pointerAt();
/// `cursor` or `systemCursor` of a node answers something else now.
void cursorChanged(Node *n);
/// It takes the keyboard: by itself, or because Blood gave it a focus facet.
bool canFocus(Node &n);
/// What is outside of it does not show.
bool clips(const Node &n);

// ---- Fingers and pens: touch/ finds out what they are for, and the core presses with them as with the mouse

/// `under` for a finger, which goes through the scroll bars.
Node *underFinger(Window &w, Point p);
/// A finger or a pen is down on `under`. While it `waits` it may still be for something else, a scroll view say: what is
/// under it looks pressed after a moment, and hears no moves.
void handDown(Window &w, Point p, Node *under, uint32_t hand, uint32_t button, bool waits);
/// It is elsewhere, or was lifted there. A tap is told then.
void handMoved(Window &w, Point p, bool up);
/// One that waited drags what it is on.
void handDrags();
/// It rested on a text: a word is selected, and more as it moves. False when nothing there selects.
bool handSelects();
/// A pen above the window, not touching it; null when it went.
void penHovers(Window *w, Point p);
/// Which ways a drag from `at`, in its own points, is for `n` itself: 1 sideways, 2 up and down.
uint32_t dragWays(Node &n, Point at);
/// Blood asked to hear when the pointer is held on it (facet 111).
bool hearsHold(const Node &n);

// ---- Scrolling

bool isScroll(const Node *n);
/// The scroll view around `n`, `n` included.
Node *scrollAround(Node *n);
/// Where a scroll view is, from the top left of its content. `at` goes from `-inset` (left, top, right, bottom) to what the
/// content has more than the view, with the inset there.
struct Scrolled { Point at; Size content, view; float inset[4]; float zoom = 1; };
Scrolled scrolled(Node *scroll);
/// The same place as Blood counts it: x from the side its content starts from.
Point scrolledAlong(Node *scroll);
/// Which way it scrolls: x, y.
std::pair<bool, bool> scrollWays(Node *scroll);
/// The children of `n` as they are read. A long list keeps its rows in any order, for the views of those that left go to the
/// ones that come: in a scroll view the places decide.
std::vector<Node *> inReadingOrder(Node *n);
/// Goes there, or as far as it can.
void scrollTo(Node *scroll, Point to, bool animated);
/// How a scroll view may be moved, facet 12 and its snapping.
enum { SCROLL_STIFF = 4, SCROLL_LOCKED = 16, SCROLL_REFRESH = 128, SCROLL_REFRESHING = 256 };
struct Scrolls { uint32_t flags = 0, dismiss = 0; float slows = 0; bool snaps = false; };
Scrolls scrolls(Node *scroll);
/// Holds it to be moved by `scrollPlace`, past its ends too. That ends, and `lost` runs, once it is moved by anything else.
void scrollHold(Node *scroll, std::function<void()> lost);
void scrollPlace(Node *scroll, Point to);
/// It is itself again, within its ends.
void scrollFree(Node *scroll);
/// Where it rests when it would stop at `to`, having begun at `from`: within its ends, at one of its stops if it has some.
Point scrollRest(Node *scroll, Point to, Point from);
/// Room over its content beside the inset Blood gave, for what shows there. It does not move for it.
void scrollRoom(Node *scroll, float top);
/// Its content at a scale, the content's point `of` where `in` is in the view, or as near as that goes. Smaller than the view
/// it is in the middle when it `centers`, counted as `wide` when that is not 0; else at its start. Null ends it.
struct Zoomed { float scale = 1, wide = 0; bool centers = false; };
void scrollZoom(Node *scroll, const Zoomed *z, Point of, Point in);
/// It sticks to the edge of the scroll view it is in (facet 211).
bool isSticky(const Node &n);
/// Has the scroll views around `n` show it.
void scrollIntoView(Node *n);
/// The same for a part of it, in its own points.
void showPart(Node *n, Rect part);
/// Moves the innermost scroll view around `n`, itself included, that can go that way. False when none could.
bool scrollBy(Node *n, Point by);

// ---- Registering: call these from a `VEIN_LOAD { ... }` block in your own file

struct Loader { explicit Loader(void (*f)()) { f(); } };
/// Runs before `main`; registries only, no windows or devices yet. One per file.
#define VEIN_LOAD static void veinLoad(); static ::vein::Loader veinLoader(veinLoad); static void veinLoad()

/// Facets: `bytes.has()` is false when the node lost it. Called before the node's first frame. One handler per id.
using FacetFn = std::function<void(uint32_t slot, Node *node, Reader bytes)>;
void onFacet(uint32_t id, FacetFn fn);

/// Who makes a node kind (K_TEXT, K_FIELD, K_WINDOW, K_OVERLAY...). Without one it is a box.
using MakeFn = std::function<Node *(uint32_t slot, uint32_t parent)>;
void onKind(uint32_t kind, MakeFn make);

/// A component made with `View.native`: `make` gives a new node, which then hears `args`. `size` is its natural
/// size for `max_w`, asked while Blood lays out (leave it out for a fixed size that Blood's style gives).
using SizeFn = std::function<Size(Reader args, float maxW)>;
void onNative(std::string_view name, std::function<Node *()> make, SizeFn size = nullptr);

/// Services: `Cmds.call` and `View.tell`. A `request` of 0 wants no answer. Answer now or later, once, on the UI
/// thread; status 0 is success.
using CallFn = std::function<void(uint32_t request, Reader args)>;
void onCall(std::string_view name, CallFn fn);
void reply(uint32_t request, int32_t status, std::string_view body = {});

/// Sources: `View.listen`. Start listening, report with `emit(slot, ...)` on the UI thread, and return what stops it.
using Stop = std::function<void()>;
using SourceFn = std::function<Stop(uint32_t slot, Reader args)>;
void onSource(std::string_view name, SourceFn fn);

/// Verbs of a script (`VEIN_SCRIPT`) beyond the core's: `words` are the line's, the verb first; "\s" in one is a space.
/// It runs on the UI thread, and the next line follows when it returns.
void onVerb(std::string_view name, std::function<void(const std::vector<std::string> &words)> fn);

/// Reports `.Custom` event `code` (`ON_*` in vein/facet.blood) for a node.
void emit(uint32_t slot, uint32_t code, float b = 0, std::string_view body = {});
/// Any event; Blood hears it at once, or after the batch being applied.
void event(uint32_t kind, uint32_t slot, float a = 0, float b = 0, std::string_view body = {});
/// Runs once after the batch being applied: children exist and frames are set.
void afterCommit(std::function<void()> fn);
/// Operations are being applied, and events wait.
bool busy();
/// Something the environment event carries changed: size, scale, dark, locale, text size, reduce motion.
void environmentChanged();

/// Several may listen: `=` adds one, and none is taken away. `Told` calls all of them, in no order; `Asked` calls one after
/// the other until one answers true.
template <class... A> class Told {
public:
    Told &operator=(std::function<void(A...)> fn) { if (fn) all.push_back(std::move(fn)); return *this; }
    explicit operator bool() const { return !all.empty(); }
    void operator()(A... a) const { for (size_t i = 0; i < all.size(); i++) { auto fn = all[i]; fn(a...); } }
private:
    std::vector<std::function<void(A...)>> all;
};
template <class... A> class Asked {
public:
    Asked &operator=(std::function<bool(A...)> fn) { if (fn) all.push_back(std::move(fn)); return *this; }
    explicit operator bool() const { return !all.empty(); }
    bool operator()(A... a) const { for (size_t i = 0; i < all.size(); i++) { auto fn = all[i]; if (fn(a...)) return true; } return false; }
private:
    std::vector<std::function<bool(A...)>> all;
};

/// The colors and the opacity a node is drawn with.
struct Seen { D2D1_COLOR_F bg, border; float opacity; };

/// What the operations that are not about nodes do, and who looks into every window. A `std::function` has one owner
/// (docs/windows.md); the others take any number.
struct Hooks {
    /// Before anything of the app starts: true when this run of the program is for something else, which it then did, such
    /// as putting the app on this computer.
    Asked<> instead;
    std::function<void(uint32_t request, const std::vector<std::string> &args, std::string_view input)> exec; // 20
    std::function<void(uint32_t request)> pickFolder;                  // 25
    std::function<void(std::string_view text)> copy;                   // 26
    std::function<void(const std::vector<std::string> &paths)> watch;  // 32
    /// Told of each round while the performance monitor runs: the events, how long Blood and applying took in
    /// nanoseconds, and how many bytes of operations that was.
    Told<std::string_view, uint64_t, uint64_t, uint64_t> round;
    /// The operations of a batch, before any is applied.
    Told<std::string_view> coming;
    /// Asked before the last window's close ends the app, and before Windows shuts down: false keeps it.
    std::function<bool()> mayQuit;
    /// Whether the app goes on without a window (it lives in the notification area).
    std::function<bool()> keepsRunning;
    /// Sees each message of every window before the window does, for overlays and drops: true ends it there.
    Asked<Window &, UINT, WPARAM, LPARAM, LRESULT &> message;
    /// Sees WM_POINTER* before `touch/` finds out what a finger or a pen is for: a web page takes those on it whole.
    Asked<Window &, UINT, WPARAM, LPARAM, LRESULT &> hand;
    /// Sees each key before the commands and the focus do: a menu that is open, or Escape for what lies on top.
    Asked<Window &, const Key &> key;
    /// The selection in texts that have no focus of their own (text/select.cpp): sees a key after the node with the focus,
    /// and before the chords of what is around that.
    Asked<Window &, const Key &> selected;
    /// Sees each key that neither the focus nor what is around it used: the button that Return or Escape presses.
    Asked<Window &, const Key &> unused;
    /// The root of what lies on top of a window and keeps Tab to itself, or null.
    std::function<Node *(Window &)> stage;
    /// The frame of a node changes to `to`, while `frame` and `drawn` are the old ones still. True when `drawn` is seen to.
    std::function<bool(Node &n, Rect to, bool animate)> moving;
    /// The paint, the pose or the words of a node are about to change; `text` is the new one, or null.
    std::function<void(Node &n, const VeinText *text)> changing;
    /// How a node shows, with its states, each time before it is drawn: for what changes that on the way.
    std::function<void(Node &n, Seen &now)> look;
    /// A scroll view is somewhere else, or its content has another size.
    Told<Node &> scrolled;
    /// Blood said how it scrolls (facet 12).
    Told<Node &> scrolls;
    /// The left button of the mouse, a finger or a pen, before anything else hears of it: P_DOWN with the node under it, P_MOVE
    /// while it is held, P_UP, P_CANCEL.
    Told<Window &, uint32_t, Point, Node *> pointer;
    /// What `Node::leaves` answers for a node that lies in another one.
    std::function<bool(Node &n)> leaves;
    /// Answers WM_GETOBJECT: what is in the window, for assistive technology.
    std::function<LRESULT(Window &, WPARAM w, LPARAM l)> object;
    /// Another node of the window has the focus, or the window got or lost the keyboard.
    Told<Window &> focused;
    /// Blood has answered all events and what it asked for is in: for who looks at the tree as a whole.
    Told<> settled;
    /// The roots of what is open on a node, in the order it opened, for Tab to go into after the node.
    std::function<std::vector<Node *>(Node &anchor)> plates;
    /// The app was asked for the context menu of `n`, by the pointer or with a key, and described it if it has one.
    Told<Node &, bool> menu;
    /// The window is about to be drawn: things in it may be somewhere else since the last time.
    Told<Window &> drawing;
    /// The window is about to go, with everything in it still there: what floats over it closes.
    Told<Window &> closing;
};
Hooks &hooks();

// ---- Threads and time

/// Runs `fn` on the UI thread, from any thread.
void post(std::function<void()> fn);
/// Milliseconds on a clock that only goes forward.
double now();
/// Timers on the UI thread; `cancel` before the thing they touch goes.
using Timer = uint64_t;
Timer after(uint32_t ms, std::function<void()> fn);
Timer every(uint32_t ms, std::function<void()> fn);
void cancel(Timer t);
/// Calls `tick` before each composition with `now()` until it answers false or is cancelled.
using Ticket = uint64_t;
Ticket frames(std::function<bool(double ms)> tick);
void stopFrames(Ticket t);

// ---- The environment

bool reduceMotion();
/// The size of text the user chose, 1 to 2.25, for text a part sizes itself.
float textScale();
/// The language the app set (`i18n.set_language`), empty while it follows the user's; the user's locale as a BCP 47
/// tag; the languages to show texts in, the best first.
const std::string &language();
/// The language of the host's own words, as vein/own.blood counts them.
uint32_t speaks();
std::string localeTag();
std::vector<std::string> languages();

} // namespace vein
