// The host as its Blood sees it: functions with C names for what host.h has, and interfaces for what C++ and Blood implement
// for each other. tools/windows/bind reads this file and host.h and writes host/win/api.blood; host/win/node.blood and
// blood.blood make of it what a file in Blood uses. A part that has something for Blood says it in a blood.h of its own beside
// its header, and puts the functions into a flat.cpp there. docs/windows-blood-host.md tells the rest.
//
// - Only plain types cross: numbers, pointers, structs without constructors. A text goes in as its address and a `uint64_t` with its length: one argument in Blood, a `[u8]`.
// - A text or a list comes back as a `Reader` on memory that is good until the thread asks for the next one (`lend`).
// - A callback is a function and the object with its state, which is held for as long as it may be called. One without an
//   object is a function that is there for good.
#pragma once
#include "host.h"
#include "access/access.h"
#include "text/field.h"

namespace vein {

/// What crosses by value, without the values that host.h gives a new one: with those a struct goes through other registers than
/// one of C. In Blood both are the same `host.Point`.
namespace plain {
struct Point { float x, y; operator vein::Point() const { return {x, y}; } };
struct Size { float w, h; operator vein::Size() const { return {w, h}; } };
struct Rect { float x, y, w, h; };
struct Reader { const uint8_t *at, *end; operator vein::Reader() const { return {at, end}; } };
struct Scrolled { Point at; Size content, view; float inset[4]; float zoom; };
struct Scrolls { uint32_t flags, dismiss; float slows; bool snaps; };
inline Point of(vein::Point p) { return {p.x, p.y}; }
inline Size of(vein::Size s) { return {s.w, s.h}; }
inline Rect of(vein::Rect r) { return {r.x, r.y, r.w, r.h}; }
inline Reader of(vein::Reader r) { return {r.at, r.end}; }
}

/// What a function gives back that is no plain value, for Blood to read at once.
plain::Reader lend(std::string bytes);
plain::Reader lend(const std::vector<std::string> &all); // how many, and each

/// Places for what a method made in Blood gives back.
struct OutText;   // a std::string
struct OutWide;   // a std::wstring
struct OutRects;  // a std::vector<Rect>
struct OutPieces; // a Blood list, `win.List<host.Piece>` of node.blood: only Blood answers into it
struct OutNodes;  // a std::vector<Node *>
/// What `WordsCalls` puts its answers into: boxes of access/words.blood.
struct WordsUnits;
struct WordsRects;
struct WordsLooks;
struct WordsCalls;
/// A stretch of text, in UTF-16 units.
struct Range { uint32_t at, length; };
inline OutText *out(std::string &s) { return reinterpret_cast<OutText *>(&s); }
inline OutWide *out(std::wstring &s) { return reinterpret_cast<OutWide *>(&s); }
inline OutRects *out(std::vector<Rect> &s) { return reinterpret_cast<OutRects *>(&s); }
inline OutNodes *out(std::vector<Node *> &s) { return reinterpret_cast<OutNodes *>(&s); }

// ---- A node made in Blood

/// The methods of `Node` that a node can have of its own, with the node in front.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10001") NodeCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE setFrame(Node *n, const Rect *r, bool animate) = 0;
    virtual void STDMETHODCALLTYPE setPaint(Node *n, const VeinPaint *p) = 0;
    virtual void STDMETHODCALLTYPE setText(Node *n, const VeinText *t) = 0;
    virtual void STDMETHODCALLTYPE setValue(Node *n, uint32_t value, bool disabled) = 0;
    virtual void STDMETHODCALLTYPE setContent(Node *n, plain::Size size) = 0;
    virtual void STDMETHODCALLTYPE args(Node *n, plain::Reader r) = 0;
    virtual Node *STDMETHODCALLTYPE inside(Node *n) = 0;
    virtual void STDMETHODCALLTYPE gone(Node *n) = 0;
    virtual bool STDMETHODCALLTYPE leaves(Node *n) = 0;
    virtual void STDMETHODCALLTYPE draw(Node *n, Draw *d) = 0;
    virtual float STDMETHODCALLTYPE reach(Node *n) = 0;
    virtual bool STDMETHODCALLTYPE hits(Node *n, plain::Point p) = 0;
    virtual bool STDMETHODCALLTYPE covers(Node *n, plain::Point p) = 0;
    virtual bool STDMETHODCALLTYPE focusable(Node *n) = 0;
    virtual bool STDMETHODCALLTYPE focuses(Node *n, plain::Point p) = 0;
    virtual bool STDMETHODCALLTYPE types(Node *n) = 0;
    /// `how` is a `Focused`: 0 told, 1 clicked, 2 next, 3 previous.
    virtual void STDMETHODCALLTYPE focus(Node *n, bool on, uint32_t how) = 0;
    virtual bool STDMETHODCALLTYPE key(Node *n, const Key *k) = 0;
    virtual bool STDMETHODCALLTYPE message(Node *n, uint32_t message, WPARAM w, LPARAM l, LRESULT *result) = 0;
    virtual bool STDMETHODCALLTYPE press(Node *n, const Press *p) = 0;
    virtual uint32_t STDMETHODCALLTYPE drags(Node *n, plain::Point p) = 0;
    virtual uint32_t STDMETHODCALLTYPE rolls(Node *n) = 0;
    virtual bool STDMETHODCALLTYPE pinch(Node *n, uint32_t phase, plain::Point between, float wider) = 0;
    virtual uint32_t STDMETHODCALLTYPE cursor(Node *n, plain::Point p) = 0;
    virtual HCURSOR STDMETHODCALLTYPE systemCursor(Node *n, plain::Point p) = 0;
    virtual IDCompositionVisual *STDMETHODCALLTYPE visual(Node *n) = 0;
    virtual void STDMETHODCALLTYPE placed(Node *n, const Placement *p) = 0;
};

/// The methods of `Decor`, and `gone` of `Extra`.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10002") DecorCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE push(Node *n, Draw *d) = 0;
    virtual void STDMETHODCALLTYPE under(Node *n, Draw *d) = 0;
    virtual bool STDMETHODCALLTYPE fill(Node *n, Draw *d) = 0;
    virtual void STDMETHODCALLTYPE filled(Node *n, Draw *d) = 0;
    virtual void STDMETHODCALLTYPE over(Node *n, Draw *d) = 0;
    virtual bool STDMETHODCALLTYPE edge(Node *n, Draw *d) = 0;
    virtual void STDMETHODCALLTYPE pop(Node *n, Draw *d) = 0;
    virtual bool STDMETHODCALLTYPE reaches(Node *n, plain::Point p) = 0;
    virtual float STDMETHODCALLTYPE reach(Node *n) = 0;
    virtual float STDMETHODCALLTYPE reads(Node *n) = 0;
    virtual bool STDMETHODCALLTYPE tops(Node *n, const Rect *part) = 0;
    virtual void STDMETHODCALLTYPE gone(Node *n) = 0;
};

/// Top left, top right, bottom right, bottom left.
struct Corners { float of[4]; };

/// What a node says of itself besides texts, with the values of one that says nothing. `role` is one of access/roles.blood.
struct Says {
    uint32_t role, checked, expanded, level;
    bool selected, disabled, busy, invalid, popup, presses, one, sets, steps;
    float min, max, now, step;
    int64_t row, col, rows, cols;
};
/// Its texts, for `VeinAboutSay`: a box of access/about.blood has them.
enum { ABOUT_NAME, ABOUT_VALUE, ABOUT_HINT, ABOUT_MORE, ABOUT_TEST, ABOUT_KEYS };
struct About;

/// What a node says of itself: an object with `NodeCalls` has these as well. access/speakers.blood asks it.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10003") SpeaksCalls : public IUnknown {
    /// `says` has what counts when nothing is said, and `texts` takes the texts.
    virtual void STDMETHODCALLTYPE axAbout(Node *n, uint32_t part, Says *says, About *texts) = 0;
    virtual void STDMETHODCALLTYPE axPieces(Node *n, uint32_t part, OutPieces *out) = 0;
    virtual uint32_t STDMETHODCALLTYPE axAround(Node *n, uint32_t part) = 0;
    virtual void STDMETHODCALLTYPE axPlace(Node *n, uint32_t part, Rect *out) = 0;
    virtual uint32_t STDMETHODCALLTYPE axFocus(Node *n) = 0;
    virtual void STDMETHODCALLTYPE axGo(Node *n, uint32_t part) = 0;
    virtual bool STDMETHODCALLTYPE axPress(Node *n, uint32_t part) = 0;
    virtual bool STDMETHODCALLTYPE axSelect(Node *n, uint32_t part, bool on, bool alone) = 0;
    virtual bool STDMETHODCALLTYPE axExpand(Node *n, uint32_t part, bool open) = 0;
    virtual bool STDMETHODCALLTYPE axSet(Node *n, uint32_t part, double value) = 0;
    virtual bool STDMETHODCALLTYPE axStep(Node *n, uint32_t part, int by) = 0;
    /// The words of the node, lent: as long as the node is there. Who calls them may take them away, so hold them while asking.
    virtual WordsCalls *STDMETHODCALLTYPE axWords(Node *n) = 0;
};

/// Text with places in it, which assistive technology and scripts read and edit: what a caret stands in, or what is read line by
/// line. Places are UTF-16 units from its start, rectangles are in the node's points, lines end with "\n". Made in Blood and asked by
/// it: access/words.blood has what the outs take and what reads them.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10004") WordsCalls : public IUnknown {
    virtual uint32_t STDMETHODCALLTYPE length() = 0;
    /// The text in a range, which lies inside.
    virtual void STDMETHODCALLTYPE slice(uint32_t at, uint32_t length, WordsUnits *out) = 0;
    /// A rectangle for each line of a range, only where it shows.
    virtual void STDMETHODCALLTYPE rects(uint32_t at, uint32_t length, WordsRects *out) = 0;
    /// The place nearest to a point.
    virtual uint32_t STDMETHODCALLTYPE at(plain::Point p) = 0;
    /// The line on the screen that a place is on, with the break at its end.
    virtual void STDMETHODCALLTYPE line(uint32_t at, Range *out) = 0;
    /// How it looks at a place, and how far that goes on.
    virtual void STDMETHODCALLTYPE type(uint32_t at, WordsLooks *type, Range *out) = 0;
    /// What shows of it now.
    virtual void STDMETHODCALLTYPE seen(Range *out) = 0;
    virtual void STDMETHODCALLTYPE show(uint32_t at, uint32_t length) = 0;
    virtual bool STDMETHODCALLTYPE edits() = 0;
    virtual bool STDMETHODCALLTYPE secret() = 0;
    virtual bool STDMETHODCALLTYPE selects() = 0;
    virtual void STDMETHODCALLTYPE selection(Range *out) = 0;
    virtual uint32_t STDMETHODCALLTYPE caret() = 0;
    virtual bool STDMETHODCALLTYPE select(uint32_t at, uint32_t length) = 0;
    /// Where a piece of the node (a link, a view) stands among the words; empty when it is not one of them.
    virtual void STDMETHODCALLTYPE pieceAt(uint32_t part, Node *node, Range *out) = 0;
    virtual bool STDMETHODCALLTYPE write(uint32_t at, uint32_t length, const wchar_t *text, uint64_t units) = 0;
};

/// The methods of `text::Acts`, for a node as `SpeaksCalls` is. `act` is a `text::Act`.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10005") ActsCalls : public IUnknown {
    virtual bool STDMETHODCALLTYPE can(Node *n, uint32_t act) = 0;
    virtual void STDMETHODCALLTYPE act(Node *n, uint32_t act) = 0;
    /// In place of what is selected, or `placed` at a point.
    virtual bool STDMETHODCALLTYPE insert(Node *n, const wchar_t *text, uint64_t units, bool placed, plain::Point at) = 0;
};

/// An object of C++ with one of these that is there for good.
template <class I> struct Standing : I {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override { *o = iid == __uuidof(IUnknown) || iid == __uuidof(I) ? this : nullptr; return *o ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
};

/// How a node is that Blood made. C++ that makes one itself says `new BloodNode(calls)`.
class BloodNode : public Node {
public:
    explicit BloodNode(NodeCalls *c) : calls(c) {}
    const Com<NodeCalls> calls;
    void setFrame(Rect r, bool animate) override { calls->setFrame(this, &r, animate); }
    void setPaint(const VeinPaint &p) override { calls->setPaint(this, &p); }
    void setText(const VeinText &t) override { calls->setText(this, &t); }
    void setValue(uint32_t value, bool disabled) override { calls->setValue(this, value, disabled); }
    void setContent(Size s) override { calls->setContent(this, plain::of(s)); }
    void args(Reader r) override { calls->args(this, plain::of(r)); }
    Node *inside() override { return calls->inside(this); }
    void gone() override { calls->gone(this); }
    bool leaves() override { return calls->leaves(this); }
    void draw(Draw &d) override { calls->draw(this, &d); }
    float reach() override { return calls->reach(this); }
    bool hits(Point p) override { return calls->hits(this, plain::of(p)); }
    bool covers(Point p) override { return calls->covers(this, plain::of(p)); }
    bool focusable() override { return calls->focusable(this); }
    bool focuses(Point p) override { return calls->focuses(this, plain::of(p)); }
    bool types() override { return calls->types(this); }
    void focus(bool on, Focused how) override { calls->focus(this, on, uint32_t(how)); }
    bool key(const Key &k) override { return calls->key(this, &k); }
    bool message(UINT m, WPARAM w, LPARAM l, LRESULT &result) override { return calls->message(this, m, w, l, &result); }
    bool press(const Press &p) override { return calls->press(this, &p); }
    uint32_t drags(Point p) override { return calls->drags(this, plain::of(p)); }
    uint32_t rolls() override { return calls->rolls(this); }
    bool pinch(uint32_t phase, Point between, float wider) override { return calls->pinch(this, phase, plain::of(between), wider); }
    uint32_t cursor(Point p) override { return calls->cursor(this, plain::of(p)); }
    HCURSOR systemCursor(Point p) override { return calls->systemCursor(this, plain::of(p)); }
    IDCompositionVisual *visual() override { return calls->visual(this); }
    void placed(const Placement &p) override { calls->placed(this, &p); }
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage" // Blood takes these structs as it takes those of C
extern "C" {

// ---- Nodes made in Blood

/// A node with these methods, which it holds.
Node *VeinNodeMake(NodeCalls *calls);
/// A node of no kind of its own: a box, the content of a window. And the end of any node, once node.blood let go of its children's
/// list. For node.blood alone: `host.new_node()` and `host.free_node(n)`.
Node *VeinNodeNew();
void VeinNodeDelete(Node *n);
/// The methods of a node that Blood made, null for one of C++.
NodeCalls *VeinNodeCalls(Node *n);
/// What comes back from here on that is an interface is lent, but for these, which the caller lets go of (`win.owned`): `VeinPicture`,
/// `VeinShape`, `VeinNodeOutline`.

/// Two objects with every method. The first does what `Node` does, for the methods a node has none of its own for (`win.like`)
/// and for those that want it as well; the second does what the node does that it is given, whoever made it.
NodeCalls *VeinPlainNode();
NodeCalls *VeinAnyNode();
/// The same for decorations, where the second is the one of this side data.
DecorCalls *VeinPlainDecor();
/// The same for what a node says of itself. The second does nothing for a node that is no `Speaks`; the first is for `like` alone.
SpeaksCalls *VeinPlainSpeaks();
SpeaksCalls *VeinAnySpeaks();
bool VeinSpeaks(Node *n);
bool VeinActs(Node *n);
ActsCalls *VeinAnyActs();
/// Texts of an `About`: access/about.blood has them.
void VeinAboutSay(About *a, uint32_t what, const char *text, uint64_t length);
plain::Reader VeinAboutText(const About *a, uint32_t what);
/// For `like`: words that are only read. access/words.blood has it.
WordsCalls *VeinPlainWords();

void VeinPutText(OutText *o, const char *text, uint64_t length);
/// UTF-16 of a text in UTF-8.
void VeinPutWide(OutWide *o, const char *text, uint64_t length);
void VeinPutRect(OutRects *o, const Rect *r);
/// Blood's, in access/speakers.blood.
void VeinPutPiece(OutPieces *o, uint32_t part, Node *node);
void VeinPutNode(OutNodes *o, Node *n);

// ---- Data that parts keep on a node, by a number for its kind

IUnknown *VeinNodeSide(Node *n, uint64_t key);
/// In place of the one that was there; null for none.
void VeinNodeSetSide(Node *n, uint64_t key, IUnknown *data);
/// The same for one that takes part in drawing. They draw in the order they came.
DecorCalls *VeinNodeDecor(Node *n, uint64_t key);
void VeinNodeSetDecor(Node *n, uint64_t key, DecorCalls *calls);
/// Tells what the parts keep on a node that it leaves for good.
void VeinExtrasGone(Node *n);
/// Its decorations in the order they draw, by their place from 0; null past the last.
DecorCalls *VeinNodeDecorAt(const Node *n, uint32_t i);
/// Whether the decoration of that key takes part in drawing its node. When it comes in again it comes first, around all the others,
/// as a picture of the whole node takes the place of all they draw.
void VeinNodeDrawsDecor(Node *n, uint64_t key, bool on);
/// `Lit`. False where there is none.
bool VeinNodeLit(Node *n, VeinColor *words, VeinColor *on);
void VeinNodeSetLit(Node *n, VeinColor words, VeinColor on);

// ---- The app

enum { APP_ID, APP_NAME, APP_VERSION, APP_BUILD, FOLDER_DATA, FOLDER_CACHE, FOLDER_RESOURCES };
enum { APP_SCHEMES, APP_LANGUAGES, APP_FILES };
/// APP_* and FOLDER_*, and the lists.
plain::Reader VeinAppText(uint32_t which);
plain::Reader VeinAppList(uint32_t which);
/// The size of its first window, and the smallest of any.
plain::Size VeinAppSize(bool smallest);
bool VeinDeveloping();
bool VeinScripted();
void VeinAtLaunch(bool (*f)());
void VeinAtEnd(void (*f)());
void VeinQuit();
uint32_t VeinOpenOutside(const char *what, uint64_t length);
void VeinNotYet(const char *what, uint64_t length);

// ---- Colors and devices

bool VeinDark();
bool VeinContrast();
uint32_t VeinContrastColor(int which);
bool VeinTranslucent();
uint32_t VeinArgb(VeinColor c);
uint32_t VeinArgbIn(VeinColor c, bool dark);
D2D1_COLOR_F VeinColorNow(VeinColor c);
const Gfx *VeinGfx();

// ---- Drawing

void VeinEnterLayer(Draw *d, const D2D1_LAYER_PARAMETERS1 *layer);
void VeinEnterClip(Draw *d, const D2D1_RECT_F *clip);
void VeinLeave(Draw *d);
void VeinOutside(Draw *d, void (*f)(IUnknown *data), IUnknown *data);
bool VeinPunch(Draw *d, Node *n);
/// Lent: it has the color until the next call.
ID2D1SolidColorBrush *VeinBrush(const D2D1_COLOR_F *c);
ID2D1Image *VeinPicture(Node *n);
ID2D1Geometry *VeinShape(const Rect *r, const Corners *corners, bool smooth);
void VeinDrawForPaper(ID2D1DeviceContext *dc, Window *w);
bool VeinTint(const Node *n, VeinColor *out);

// ---- Nodes. Their fields are read where they are: host/win/node.blood

Node *VeinAt(uint32_t slot);
/// A `Ref`: null when that node is gone.
Node *VeinRef(uint32_t slot, uint64_t id);
Window *VeinNodeWindow(const Node *n);
void VeinNodeRedraw(Node *n);
Matrix VeinNodeToWindow(const Node *n);
plain::Point VeinNodeLocal(const Node *n, plain::Point inWindow);
ID2D1Geometry *VeinNodeOutline(const Node *n, float inset);
bool VeinNodeRounded(const Node *n);
bool VeinNodeLive(const Node *n);
Node *VeinNodeOutward(const Node *n);
void VeinRelease(Node *n);
Matrix VeinPoseMatrix(const Pose *p, plain::Size size);
Matrix VeinPlaceOf(const Node *n);
Matrix VeinDrawnAt(const Node *n);
/// Null: how the app runs.
bool VeinRightToLeft(const Node *n);
void VeinPutIn(Node *n, Node *to);
void VeinSeat(Node *n);
void VeinPutAway(Node *n);
bool VeinIsIn(const Node *n, const Node *around);
Node *VeinUnder(Window *w, plain::Point p);
Node *VeinUnderWhere(Window *w, plain::Point p, bool (*wanted)(Node *n, IUnknown *data), IUnknown *data);
plain::Rect VeinSeenOf(const Node *n);
bool VeinCanFocus(Node *n);
bool VeinClips(const Node *n);

// ---- Windows

HWND VeinWindowHwnd(const Window *w);
float VeinWindowScale(const Window *w);
Node *VeinWindowRoot(const Window *w);
plain::Size VeinWindowSize(const Window *w);
void VeinWindowRedraw(Window *w);
Node *VeinWindowFocused(const Window *w);
void VeinWindowFocus(Window *w, Node *n, uint32_t how);
void VeinWindowSeeThrough(Window *w, bool on);
IDCompositionVisual *VeinWindowLayer(Window *w);
POINT VeinWindowScreen(const Window *w, plain::Point p);
plain::Point VeinWindowFromScreen(const Window *w, POINT p);
bool VeinWindowPanel(const Window *w);
Window *VeinWindowOwner(const Window *w);
bool VeinWindowFrosted(const Window *w);
bool VeinWindowOpen(const Window *w);
bool VeinWindowActive(const Window *w);
float VeinWindowTitleBar(const Window *w);
float VeinWindowTitleButtons(const Window *w);
void VeinWindowSetToolbar(Window *w, Node *bar, float height);
Node *VeinWindowToolbar(const Window *w);
Window *VeinWindowOf(HWND h);
/// The open ones lie there, `count` of them, until one opens or closes.
Window *const *VeinWindows(uint32_t *count);
Window *VeinFront();
Window *VeinHostOf(Window *w);
Window *VeinOpenPanel(Window *over, bool aside, bool frosted);
void VeinPlacePanel(Window *panel, const RECT *to, float scale);
void VeinThawPanel(Window *panel);
void VeinHidePanel(Window *panel);
void VeinClosePanel(Window *panel);
void VeinActOnFront(uint32_t what);

// ---- Keys, the pointer, fingers

uint32_t VeinMods();
plain::Reader VeinKeyChord(const Key *k);
bool VeinKeyIs(const Key *k, const char *chord, uint64_t length);
/// A key to hand on, until the next call; and the one for a chord.
const Key *VeinKey(uint32_t vk, uint32_t scan, bool down, bool repeat, uint32_t mods, const char *chord, uint64_t length);
const Key *VeinKeyFor(const char *chord, uint64_t length);
bool VeinKeyToFocus(Window *w, const Key *k);
bool VeinKeyTo(Window *w, uint32_t vk, uint32_t scan, bool down, bool repeat);
bool VeinChordToFocus(Window *w, const char *chord, uint64_t length);
/// How many, and of each its slot, menu, title, chord, and whether it is off.
plain::Reader VeinShortcuts();
bool VeinTell(const char *service, uint64_t length, const uint8_t *args, uint64_t size);
void VeinFocusNext(Node *from, bool forward);
void VeinCancelPress();
void VeinPressTaken();
POINT VeinPointerAt();
void VeinCursorChanged(Node *n);
void VeinPenHovers(Window *w, plain::Point p);
uint32_t VeinDragWays(Node *n, plain::Point at);

// ---- Scrolling

bool VeinIsScroll(const Node *n);
Node *VeinScrollAround(Node *n);
plain::Scrolled VeinScrolled(Node *scroll);
plain::Point VeinScrolledAlong(Node *scroll);
/// 1 sideways, 2 up and down.
uint32_t VeinScrollWays(Node *scroll);
Node *const *VeinInReadingOrder(Node *n, uint32_t *count); // until the next call
void VeinScrollTo(Node *scroll, plain::Point to, bool animated);
plain::Scrolls VeinScrolls(Node *scroll);
void VeinScrollHold(Node *scroll, void (*lost)(IUnknown *data), IUnknown *data);
void VeinScrollPlace(Node *scroll, plain::Point to);
void VeinScrollFree(Node *scroll);
plain::Point VeinScrollRest(Node *scroll, plain::Point to, plain::Point from);
void VeinScrollRoom(Node *scroll, float top);
void VeinScrollZoom(Node *scroll, const Zoomed *z, plain::Point of, plain::Point in);
void VeinScrollZoomEnd(Node *scroll);
bool VeinIsSticky(const Node *n);
void VeinScrollIntoView(Node *n);
void VeinShowPart(Node *n, const Rect *part);
bool VeinScrollBy(Node *n, plain::Point by);

// ---- Registering, in the `load` of a file

void VeinOnFacet(uint32_t id, void (*f)(uint32_t slot, Node *n, plain::Reader bytes));
void VeinOnKind(uint32_t kind, Node *(*make)(uint32_t slot, uint32_t parent));
void VeinOnNative(const char *name, uint64_t length, Node *(*make)());
void VeinOnNativeSized(const char *name, uint64_t length, Node *(*make)(), plain::Size (*size)(plain::Reader args, float maxW));
void VeinOnCall(const char *name, uint64_t length, void (*f)(uint32_t request, plain::Reader args));
void VeinReply(uint32_t request, int32_t status, const uint8_t *body, uint64_t length);
/// `start` answers an object that it hands over, or null, and `stop` gets it.
void VeinOnSource(const char *name, uint64_t length, IUnknown *(*start)(uint32_t slot, plain::Reader args), void (*stop)(IUnknown *data));
/// `words` is a list, the verb first.
void VeinOnVerb(const char *name, uint64_t length, void (*f)(plain::Reader words));

void VeinEmit(uint32_t slot, uint32_t code, float b, const uint8_t *body, uint64_t length);
void VeinEvent(uint32_t kind, uint32_t slot, float a, float b, const uint8_t *body, uint64_t length);
void VeinAfterCommit(void (*f)(IUnknown *data), IUnknown *data);
bool VeinBusy();
void VeinEnvironmentChanged();

// ---- `Hooks`: `VeinHook…` listens, `VeinAsk…` and `VeinTold…` are for who asks. Those that answer false or null when nobody listens
// are not told apart from it.

void VeinHookInstead(bool (*f)());
bool VeinAskInstead();
/// `args` is a list, `input` bytes.
void VeinHookExec(void (*f)(uint32_t request, plain::Reader args, plain::Reader input));
void VeinHookPickFolder(void (*f)(uint32_t request));
void VeinHookCopy(void (*f)(plain::Reader text));
/// A list.
void VeinHookWatch(void (*f)(plain::Reader paths));
void VeinHookRound(void (*f)(plain::Reader events, uint64_t blood, uint64_t applying, uint64_t bytes));
void VeinHookComing(void (*f)(plain::Reader operations));
void VeinHookMayQuit(bool (*f)());
/// True when nobody minds.
bool VeinAskMayQuit();
void VeinHookKeepsRunning(bool (*f)());
bool VeinAskKeepsRunning();
void VeinHookMessage(bool (*f)(Window *w, uint32_t message, WPARAM wp, LPARAM lp, LRESULT *result));
bool VeinAskMessage(Window *w, uint32_t message, WPARAM wp, LPARAM lp, LRESULT *result);
void VeinHookHand(bool (*f)(Window *w, uint32_t message, WPARAM wp, LPARAM lp, LRESULT *result));
bool VeinAskHand(Window *w, uint32_t message, WPARAM wp, LPARAM lp, LRESULT *result);
void VeinHookKey(bool (*f)(Window *w, const Key *k));
bool VeinAskKey(Window *w, const Key *k);
void VeinHookSelected(bool (*f)(Window *w, const Key *k));
bool VeinAskSelected(Window *w, const Key *k);
void VeinHookUnused(bool (*f)(Window *w, const Key *k));
bool VeinAskUnused(Window *w, const Key *k);
void VeinHookStage(Node *(*f)(Window *w));
Node *VeinAskStage(Window *w);
void VeinHookMoving(bool (*f)(Node *n, const Rect *to, bool animate));
bool VeinAskMoving(Node *n, const Rect *to, bool animate);
/// `text` is where a `VeinText` lies, or 0.
void VeinHookChanging(void (*f)(Node *n, uint64_t text));
void VeinToldChanging(Node *n, uint64_t text);
void VeinHookLook(void (*f)(Node *n, Seen *now));
void VeinToldLook(Node *n, Seen *now);
void VeinHookScrolled(void (*f)(Node *n));
void VeinToldScrolled(Node *n);
void VeinHookScrolls(void (*f)(Node *n));
void VeinToldScrolls(Node *n);
void VeinHookPointer(void (*f)(Window *w, uint32_t phase, plain::Point p, Node *under));
void VeinToldPointer(Window *w, uint32_t phase, plain::Point p, Node *under);
void VeinHookLeaves(bool (*f)(Node *n));
bool VeinAskLeaves(Node *n);
void VeinHookObject(LRESULT (*f)(Window *w, WPARAM wp, LPARAM lp));
LRESULT VeinAskObject(Window *w, WPARAM wp, LPARAM lp);
void VeinHookFocused(void (*f)(Window *w));
void VeinToldFocused(Window *w);
void VeinHookSettled(void (*f)());
void VeinHookPlates(void (*f)(Node *anchor, OutNodes *out));
Node *const *VeinAskPlates(Node *anchor, uint32_t *count); // until the next call
void VeinHookMenu(void (*f)(Node *n, bool byKey));
void VeinToldMenu(Node *n, bool byKey);
void VeinHookDrawing(void (*f)(Window *w));
void VeinToldDrawing(Window *w);
void VeinHookClosing(void (*f)(Window *w));
void VeinToldClosing(Window *w);

// ---- Time. `VeinPost` is in core/time.blood

/// On a thread of Windows' pool.
void VeinWork(void (*f)(uint64_t data), uint64_t data);

/// The app's Blood has a runtime beside the host's, with the same names, which is reached by these. The code of the trap that ended
/// the last call into the app on this thread, or 0, and what it said; and that the thread needs none of the app's memory any more.
int32_t VeinAppTrap();
plain::Reader VeinAppTrapMessage();
/// After a trap in code of the app's that is tried out: the app may be called again.
void VeinAppAgain();
void VeinAppThreadLeave();

double VeinNow();
Timer VeinAfter(uint32_t ms, void (*f)(IUnknown *data), IUnknown *data);
Timer VeinEvery(uint32_t ms, void (*f)(IUnknown *data), IUnknown *data);
void VeinCancel(Timer t);
Ticket VeinFrames(bool (*f)(double ms, IUnknown *data), IUnknown *data);
void VeinStopFrames(Ticket t);

// ---- The environment

bool VeinReduceMotion();
float VeinTextScale();
plain::Reader VeinLanguage();
uint32_t VeinSpeaksIn();
plain::Reader VeinLocaleTag();
plain::Reader VeinLanguages();
}
#pragma clang diagnostic pop
}
