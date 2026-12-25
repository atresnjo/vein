// The host as its Blood sees it: the functions with C names that one file of it offers to all others. Nothing is compiled from this file:
// tools/windows/bind reads it and host.h, and writes host/win/api.blood, where they are `host.C.Vein…`; host/win/node.blood and
// blood.blood make of them what a file in Blood uses. Their bodies are exports of the core, and of a part where it says so.
// docs/windows-blood-host.md tells the rest.
//
// - Only plain types cross: numbers, addresses, structs. A text goes in as its address and a `uint64_t` with its length: one argument
//   in Blood, a `[u8]`.
// - A text or a list comes back as a `Reader` on memory that is good until the thread asks for the next one.
// - What comes back that is an interface is lent, but for what `VeinPicture`, `VeinShape` and `VeinNodeOutline` give, which the caller
//   lets go of (`win.owned`).
// - A callback is a function and the object with its state, which is held for as long as it may be called. One without an
//   object is a function that is there for good.
#pragma once
#include "host.h"

namespace vein {

/// Places for what a method answers with: node.blood has their `push`.
struct OutPieces; // a Blood list, `win.List<host.Piece>`
struct OutNodes;  // the same of nodes
/// What `WordsCalls` puts its answers into: boxes of access/words.blood.
struct WordsUnits;
struct WordsRects;
struct WordsLooks;
/// A stretch of text, in UTF-16 units.
struct Range { uint32_t at, length; };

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
/// Interfaces: access/speakers.blood and words.blood have them.
struct SpeaksCalls;
struct WordsCalls;
struct ActsCalls;
/// What an Edit menu has, for `ActsCalls`.
enum { Act_Undo, Act_Redo, Act_Cut, Act_Copy, Act_Paste, Act_Delete, Act_SelectAll };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage" // Blood takes these structs as it takes those of C
extern "C" {

// ---- What a node says of itself

/// Objects that are there for good. The plain ones do what a node, or words, do by themselves, for `win.like`; the others ask the node
/// they are given, and do nothing for one that has nothing of its own to say or no menu.
SpeaksCalls *VeinPlainSpeaks();
SpeaksCalls *VeinAnySpeaks();
WordsCalls *VeinPlainWords();
ActsCalls *VeinAnyActs();
bool VeinSpeaks(Node *n);
bool VeinActs(Node *n);
/// Texts of an `About`: access/about.blood has them.
void VeinAboutSay(About *a, uint32_t what, const char *text, uint64_t length);
Reader VeinAboutText(const About *a, uint32_t what);

// ---- The app

enum { APP_ID, APP_NAME, APP_VERSION, APP_BUILD, FOLDER_DATA, FOLDER_CACHE, FOLDER_RESOURCES };
enum { APP_SCHEMES, APP_LANGUAGES, APP_FILES };
/// APP_* and FOLDER_*, and the lists.
Reader VeinAppText(uint32_t which);
Reader VeinAppList(uint32_t which);
/// The size of its first window, and the smallest of any.
Size VeinAppSize(bool smallest);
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
Matrix VeinNodeToWindow(const Node *n);
Point VeinNodeLocal(const Node *n, Point inWindow);
ID2D1Geometry *VeinNodeOutline(const Node *n, float inset);
bool VeinNodeRounded(const Node *n);
bool VeinNodeLive(const Node *n);
Node *VeinNodeOutward(const Node *n);
void VeinRelease(Node *n);
Matrix VeinPoseMatrix(const Pose *p, Size size);
Matrix VeinPlaceOf(const Node *n);
Matrix VeinDrawnAt(const Node *n);
/// Null: how the app runs.
bool VeinRightToLeft(const Node *n);
void VeinPutIn(Node *n, Node *to);
void VeinSeat(Node *n);
void VeinPutAway(Node *n);
bool VeinIsIn(const Node *n, const Node *around);
Node *VeinUnder(Window *w, Point p);
Node *VeinUnderWhere(Window *w, Point p, bool (*wanted)(Node *n, IUnknown *data), IUnknown *data);
Rect VeinSeenOf(const Node *n);
bool VeinCanFocus(Node *n);
bool VeinClips(const Node *n);

// ---- Windows

HWND VeinWindowHwnd(const Window *w);
float VeinWindowScale(const Window *w);
Node *VeinWindowRoot(const Window *w);
Size VeinWindowSize(const Window *w);
void VeinWindowRedraw(Window *w);
Node *VeinWindowFocused(const Window *w);
void VeinWindowFocus(Window *w, Node *n, uint32_t how);
POINT VeinWindowScreen(const Window *w, Point p);
Point VeinWindowFromScreen(const Window *w, POINT p);
bool VeinWindowPanel(const Window *w);
Window *VeinWindowOwner(const Window *w);
bool VeinWindowFrosted(const Window *w);
bool VeinWindowOpen(const Window *w);
bool VeinWindowActive(const Window *w);
float VeinWindowTitleBar(const Window *w);
float VeinWindowTitleButtons(const Window *w);
Node *VeinWindowToolbar(const Window *w);
Window *VeinWindowOf(HWND h);
/// The open ones lie there, `count` of them, until one opens or closes.
Window *VeinFront();
Window *VeinHostOf(Window *w);
Window *VeinOpenPanel(Window *over, bool aside, bool frosted);
void VeinPlacePanel(Window *panel, const RECT *to, float scale);
void VeinHidePanel(Window *panel);
void VeinClosePanel(Window *panel);
void VeinActOnFront(uint32_t what);

// ---- Keys, the pointer, fingers

uint32_t VeinMods();
bool VeinKeyIs(const Key *k, const char *chord, uint64_t length);
bool VeinKeyTo(Window *w, uint32_t vk, uint32_t scan, bool down, bool repeat);
bool VeinTell(const char *service, uint64_t length, const uint8_t *args, uint64_t size);
void VeinFocusNext(Node *from, bool forward);
void VeinCancelPress();
void VeinPressTaken();
POINT VeinPointerAt();
void VeinCursorChanged(Node *n);
void VeinPenHovers(Window *w, Point p);
uint32_t VeinDragWays(Node *n, Point at);

// ---- Scrolling

bool VeinIsScroll(const Node *n);
Node *VeinScrollAround(Node *n);
Scrolled VeinScrolled(Node *scroll);
Point VeinScrolledAlong(Node *scroll);
/// 1 sideways, 2 up and down.
uint32_t VeinScrollWays(Node *scroll);
void VeinScrollTo(Node *scroll, Point to, bool animated);
void VeinScrollHold(Node *scroll, void (*lost)(IUnknown *data), IUnknown *data);
bool VeinIsSticky(const Node *n);
void VeinShowPart(Node *n, const Rect *part);
bool VeinScrollBy(Node *n, Point by);

// ---- Registering, in the `load` of a file

void VeinOnFacet(uint32_t id, void (*f)(uint32_t slot, Node *n, Reader bytes));
void VeinOnKind(uint32_t kind, Node *(*make)(uint32_t slot, uint32_t parent));
void VeinOnNative(const char *name, uint64_t length, Node *(*make)());
void VeinOnNativeSized(const char *name, uint64_t length, Node *(*make)(), Size (*size)(Reader args, float maxW));
void VeinOnCall(const char *name, uint64_t length, void (*f)(uint32_t request, Reader args));
void VeinReply(uint32_t request, int32_t status, const uint8_t *body, uint64_t length);
/// `start` answers an object that it hands over, or null, and `stop` gets it.
void VeinOnSource(const char *name, uint64_t length, IUnknown *(*start)(uint32_t slot, Reader args), void (*stop)(IUnknown *data));
/// `words` is a list, the verb first.
void VeinOnVerb(const char *name, uint64_t length, void (*f)(Reader words));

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
void VeinHookExec(void (*f)(uint32_t request, Reader args, Reader input));
void VeinHookPickFolder(void (*f)(uint32_t request));
void VeinHookCopy(void (*f)(Reader text));
/// A list.
void VeinHookWatch(void (*f)(Reader paths));
void VeinHookRound(void (*f)(Reader events, uint64_t blood, uint64_t applying, uint64_t bytes));
void VeinHookComing(void (*f)(Reader operations));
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
void VeinHookPointer(void (*f)(Window *w, uint32_t phase, Point p, Node *under));
void VeinToldPointer(Window *w, uint32_t phase, Point p, Node *under);
void VeinHookLeaves(bool (*f)(Node *n));
bool VeinAskLeaves(Node *n);
void VeinHookObject(LRESULT (*f)(Window *w, WPARAM wp, LPARAM lp));
LRESULT VeinAskObject(Window *w, WPARAM wp, LPARAM lp);
void VeinHookFocused(void (*f)(Window *w));
void VeinToldFocused(Window *w);
void VeinHookSettled(void (*f)());
/// It is asked by `host.win.core.hooks.plates`.
void VeinHookPlates(void (*f)(Node *anchor, OutNodes *out));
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
Reader VeinAppTrapMessage();
/// After a trap in code of the app's that is tried out: the app may be called again.
void VeinAppAgain();
void VeinAppThreadLeave();

double VeinNow();
uint64_t VeinAfter(uint32_t ms, void (*f)(IUnknown *data), IUnknown *data);
uint64_t VeinEvery(uint32_t ms, void (*f)(IUnknown *data), IUnknown *data);
void VeinCancel(uint64_t timer);
uint64_t VeinFrames(bool (*f)(double ms, IUnknown *data), IUnknown *data);
void VeinStopFrames(uint64_t ticket);

// ---- The environment

bool VeinReduceMotion();
float VeinTextScale();
uint32_t VeinSpeaksIn();
}
#pragma clang diagnostic pop
}
