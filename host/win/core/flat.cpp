// host.h for the host's Blood: what ../blood.h declares, a line each. flat_access.cpp has what assistive technology and the
// menus of texts ask of a node.
#include "../blood.h"
#include "../system/system.h"

using namespace vein;

// host/win/node.blood reads these where they lie. When one moved, the number there and here is another.
#pragma clang diagnostic ignored "-Winvalid-offsetof"
#define LIES(type, field, at) static_assert(offsetof(type, field) == at, #type "::" #field " is not where node.blood reads it")
LIES(Node, slot, 8); LIES(Node, kind, 12); LIES(Node, component, 16); LIES(Node, id, 24); LIES(Node, parent, 32);
LIES(Node, host, 56); LIES(Node, frame, 88); LIES(Node, drawn, 104); LIES(Node, pinned, 120); LIES(Node, fade, 128);
LIES(Node, state, 132); LIES(Node, paint, 136); LIES(Node, pose, 176); LIES(Node, posed, 224);
LIES(Node, leaving, 284); LIES(Node, corners, 288); LIES(Node, smooth, 304); LIES(Node, widths, 308);
LIES(Node, sides, 324); LIES(Node, line, 356); LIES(Node, dash, 360); LIES(Node, gap, 364); LIES(Node, sided, 368);
LIES(Node, cornered, 369); LIES(Node, clip, 372); LIES(Node, hidden, 376); LIES(Node, carries, 377);
LIES(Node, heeds, 378); LIES(Node, rowsMove, 379); LIES(Node, role, 380); LIES(Node, dir, 384);
LIES(Node, floats, 388);
LIES(Draw, dc, 0); LIES(Draw, window, 8); LIES(Draw, scale, 16); LIES(Draw, opacity, 20); LIES(Draw, at, 24);
LIES(Draw, picture, 48); LIES(Draw, paper, 49); LIES(Draw, sheet, 52); LIES(Draw, layers, 56);
LIES(Key, vk, 0); LIES(Key, scan, 4); LIES(Key, down, 8); LIES(Key, repeat, 9); LIES(Key, mods, 12);

namespace {
thread_local std::string lent;
plain::Reader readerOf(std::string_view s) { return {(const uint8_t *)s.data(), (const uint8_t *)s.data() + s.size()}; }
Bytes listed(const std::vector<std::string> &all) {
    Bytes b;
    b.u32(uint32_t(all.size()));
    for (const std::string &s : all) b.str(s);
    return b;
}
std::string_view view(const void *at, uint64_t length) { return {(const char *)at, size_t(length)}; }

/// A callback with its state, for a `std::function`.
template <class R, class... A> auto held(R (*f)(A..., IUnknown *), IUnknown *data) {
    return [f, data = Com<IUnknown>(data)](A... a) { return f(a..., data.Get()); };
}

struct BloodExtra final : Extra {
    explicit BloodExtra(IUnknown *d) : data(d) {}
    const Com<IUnknown> data;
};
struct BloodDecor final : Decor {
    explicit BloodDecor(DecorCalls *c) : calls(c) {}
    const Com<DecorCalls> calls;
    void push(Draw &d, Node &n) override { calls->push(&n, &d); }
    void under(Draw &d, Node &n) override { calls->under(&n, &d); }
    bool fill(Draw &d, Node &n) override { return calls->fill(&n, &d); }
    void filled(Draw &d, Node &n) override { calls->filled(&n, &d); }
    void over(Draw &d, Node &n) override { calls->over(&n, &d); }
    bool edge(Draw &d, Node &n) override { return calls->edge(&n, &d); }
    void pop(Draw &d, Node &n) override { calls->pop(&n, &d); }
    bool reaches(Node &n, Point p) override { return calls->reaches(&n, plain::of(p)); }
    float reach(Node &n) override { return calls->reach(&n); }
    float reads(Node &n) override { return calls->reads(&n); }
    bool tops(Node &n, Rect part) override { return calls->tops(&n, &part); }
    void gone(Node &n) override { calls->gone(&n); }
};
Extra *extraOf(Node *n, uint64_t key) {
    for (auto &e : n->extras) if (uint64_t(e.first) == key) return e.second.get();
    return nullptr;
}
void setExtra(Node *n, uint64_t key, std::unique_ptr<Extra> to) {
    std::unique_ptr<Extra> old; // it goes last: what it holds may ask for the node
    for (size_t i = 0; i < n->extras.size(); i++) if (uint64_t(n->extras[i].first) == key) {
        old = std::move(n->extras[i].second);
        n->undecorate(old.get());
        if (to) n->extras[i].second = std::move(to); else n->extras.erase(n->extras.begin() + i);
        return;
    }
    if (to) n->extras.emplace_back(reinterpret_cast<const void *>(key), std::move(to));
}

/// The methods of a node, `Node`'s own or those of the node's class.
template <bool own> struct Methods final : Standing<NodeCalls> {
#define DOES(call) (own ? n->Node::call : n->call)
    void STDMETHODCALLTYPE setFrame(Node *n, const Rect *r, bool animate) override { DOES(setFrame(*r, animate)); }
    void STDMETHODCALLTYPE setPaint(Node *n, const VeinPaint *p) override { DOES(setPaint(*p)); }
    void STDMETHODCALLTYPE setText(Node *n, const VeinText *t) override { DOES(setText(*t)); }
    void STDMETHODCALLTYPE setValue(Node *n, uint32_t value, bool disabled) override { DOES(setValue(value, disabled)); }
    void STDMETHODCALLTYPE setContent(Node *n, plain::Size size) override { DOES(setContent(size)); }
    void STDMETHODCALLTYPE args(Node *n, plain::Reader r) override { DOES(args(r)); }
    Node *STDMETHODCALLTYPE inside(Node *n) override { return DOES(inside()); }
    void STDMETHODCALLTYPE gone(Node *n) override { DOES(gone()); }
    bool STDMETHODCALLTYPE leaves(Node *n) override { return DOES(leaves()); }
    void STDMETHODCALLTYPE draw(Node *n, Draw *d) override { DOES(draw(*d)); }
    float STDMETHODCALLTYPE reach(Node *n) override { return DOES(reach()); }
    bool STDMETHODCALLTYPE hits(Node *n, plain::Point p) override { return DOES(hits(p)); }
    bool STDMETHODCALLTYPE covers(Node *n, plain::Point p) override { return DOES(covers(p)); }
    bool STDMETHODCALLTYPE focusable(Node *n) override { return DOES(focusable()); }
    bool STDMETHODCALLTYPE focuses(Node *n, plain::Point p) override { return DOES(focuses(p)); }
    bool STDMETHODCALLTYPE types(Node *n) override { return DOES(types()); }
    void STDMETHODCALLTYPE focus(Node *n, bool on, uint32_t how) override { DOES(focus(on, Focused(how))); }
    bool STDMETHODCALLTYPE key(Node *n, const Key *k) override { return DOES(key(*k)); }
    bool STDMETHODCALLTYPE message(Node *n, uint32_t m, WPARAM w, LPARAM l, LRESULT *result) override { return DOES(message(m, w, l, *result)); }
    bool STDMETHODCALLTYPE press(Node *n, const Press *p) override { return DOES(press(*p)); }
    uint32_t STDMETHODCALLTYPE drags(Node *n, plain::Point p) override { return DOES(drags(p)); }
    uint32_t STDMETHODCALLTYPE rolls(Node *n) override { return DOES(rolls()); }
    bool STDMETHODCALLTYPE pinch(Node *n, uint32_t phase, plain::Point between, float wider) override { return DOES(pinch(phase, between, wider)); }
    uint32_t STDMETHODCALLTYPE cursor(Node *n, plain::Point p) override { return DOES(cursor(p)); }
    HCURSOR STDMETHODCALLTYPE systemCursor(Node *n, plain::Point p) override { return DOES(systemCursor(p)); }
    IDCompositionVisual *STDMETHODCALLTYPE visual(Node *n) override { return DOES(visual()); }
    void STDMETHODCALLTYPE placed(Node *n, const Placement *p) override { DOES(placed(*p)); }
};
struct PlainDecor final : Standing<DecorCalls> {
    void STDMETHODCALLTYPE push(Node *, Draw *) override {}
    void STDMETHODCALLTYPE under(Node *, Draw *) override {}
    bool STDMETHODCALLTYPE fill(Node *, Draw *) override { return false; }
    void STDMETHODCALLTYPE filled(Node *, Draw *) override {}
    void STDMETHODCALLTYPE over(Node *, Draw *) override {}
    bool STDMETHODCALLTYPE edge(Node *, Draw *) override { return false; }
    void STDMETHODCALLTYPE pop(Node *, Draw *) override {}
    bool STDMETHODCALLTYPE reaches(Node *, plain::Point) override { return true; }
    float STDMETHODCALLTYPE reach(Node *) override { return 0; }
    float STDMETHODCALLTYPE reads(Node *) override { return -1; }
    bool STDMETHODCALLTYPE tops(Node *, const Rect *) override { return false; }
    void STDMETHODCALLTYPE gone(Node *) override {}
};
}

namespace vein {
plain::Reader lend(std::string bytes) { lent = std::move(bytes); return readerOf(lent); }
plain::Reader lend(const std::vector<std::string> &all) { return lend(listed(all).b); }

extern "C" {

// ---- Nodes made in Blood

NodeCalls *VeinNodeCalls(Node *n) { auto *b = dynamic_cast<BloodNode *>(n); return b ? b->calls.Get() : nullptr; }
NodeCalls *VeinPlainNode() { static Methods<true> all; return &all; }
NodeCalls *VeinAnyNode() { static Methods<false> all; return &all; }
DecorCalls *VeinPlainDecor() { static PlainDecor all; return &all; }

void VeinPutText(OutText *o, const char *text, uint64_t length) { reinterpret_cast<std::string *>(o)->assign(text, length); }
void VeinPutWide(OutWide *o, const char *text, uint64_t length) { *reinterpret_cast<std::wstring *>(o) = wide(view(text, length)); }
void VeinPutRect(OutRects *o, const Rect *r) { reinterpret_cast<std::vector<Rect> *>(o)->push_back(*r); }
void VeinPutPiece(OutPieces *o, uint32_t part, Node *node) { reinterpret_cast<std::vector<access::Piece> *>(o)->push_back({part, node}); }
void VeinPutNode(OutNodes *o, Node *n) { reinterpret_cast<std::vector<Node *> *>(o)->push_back(n); }

// ---- Data that parts keep on a node

IUnknown *VeinNodeSide(Node *n, uint64_t key) { auto *e = static_cast<BloodExtra *>(extraOf(n, key)); return e ? e->data.Get() : nullptr; }
void VeinNodeSetSide(Node *n, uint64_t key, IUnknown *data) { setExtra(n, key, data ? std::make_unique<BloodExtra>(data) : nullptr); }
DecorCalls *VeinNodeDecor(Node *n, uint64_t key) { auto *e = static_cast<BloodDecor *>(extraOf(n, key)); return e ? e->calls.Get() : nullptr; }
void VeinNodeSetDecor(Node *n, uint64_t key, DecorCalls *calls) {
    setExtra(n, key, calls ? std::make_unique<BloodDecor>(calls) : nullptr);
    if (calls) n->decorate(extraOf(n, key));
}
bool VeinNodeLit(Node *n, VeinColor *words, VeinColor *on) { auto *l = n->get<Lit>(); if (l) { *words = l->words; *on = l->on; } return l; }
void VeinNodeSetLit(Node *n, VeinColor words, VeinColor on) { auto &l = n->ensure<Lit>(); l.words = words; l.on = on; }

// ---- The app

plain::Reader VeinAppText(uint32_t which) {
    switch (which) {
        case APP_ID: return readerOf(app().id);
        case APP_NAME: return readerOf(app().name);
        case APP_VERSION: return readerOf(app().version);
        case APP_BUILD: return readerOf(app().build);
        case FOLDER_DATA: return lend(narrow(dataFolder()));
        case FOLDER_CACHE: return lend(narrow(cacheFolder()));
        case FOLDER_RESOURCES: return lend(narrow(resourceFolder()));
    }
    return {};
}
plain::Reader VeinAppList(uint32_t which) { return lend(which == APP_SCHEMES ? app().schemes : which == APP_LANGUAGES ? app().languages : app().files); }
plain::Size VeinAppSize(bool smallest) { return smallest ? plain::Size{app().minWidth, app().minHeight} : plain::Size{app().width, app().height}; }
plain::Reader VeinFile(const char *path, uint64_t length) { return lend(narrow(file(view(path, length)))); }
bool VeinDeveloping() { return developing(); }
bool VeinScripted() { return scripted(); }
void VeinAtLaunch(bool (*f)()) { atLaunch(f); }
void VeinAtEnd(void (*f)()) { atEnd(f); }
void VeinQuit() { quit(); }
uint32_t VeinOpenOutside(const char *what, uint64_t length) { return openOutside(wide(view(what, length))); }
void VeinNotYet(const char *what, uint64_t length) { notYet(view(what, length)); }

// ---- Colors and devices

bool VeinDark() { return dark(); }
bool VeinContrast() { return contrast(); }
uint32_t VeinContrastColor(int which) { return contrastColor(which); }
bool VeinTranslucent() { return translucent(); }
uint32_t VeinArgb(VeinColor c) { return argb(c); }
uint32_t VeinArgbIn(VeinColor c, bool dark) { return argb(c, dark); }
D2D1_COLOR_F VeinColorNow(VeinColor c) { return color(c); }
const Gfx *VeinGfx() { return &gfx(); }

// ---- Drawing

void VeinEnterLayer(Draw *d, const D2D1_LAYER_PARAMETERS1 *layer) { enter(*d, *layer); }
void VeinEnterClip(Draw *d, const D2D1_RECT_F *clip) { enter(*d, *clip); }
void VeinLeave(Draw *d) { leave(*d); }
void VeinOutside(Draw *d, void (*f)(IUnknown *), IUnknown *data) { outside(*d, [&] { f(data); }); }
bool VeinPunch(Draw *d, Node *n) { return punch(*d, *n); }
ID2D1SolidColorBrush *VeinBrush(const D2D1_COLOR_F *c) { return brush(*c); }
ID2D1Image *VeinPicture(Node *n) { return picture(*n).Detach(); }
ID2D1Geometry *VeinShape(const Rect *r, const Corners *corners, bool smooth) { return shape(*r, corners->of, smooth).Detach(); }
void VeinDrawForPaper(ID2D1DeviceContext *dc, Window *w) { drawForPaper(dc, *w); }
bool VeinTint(const Node *n, VeinColor *out) { return tint(n, *out); }

// ---- Nodes

Node *VeinAt(uint32_t slot) { return at(slot); }
Node *VeinRef(uint32_t slot, uint64_t id) { Ref r; r.slot = slot; r.id = id; return r.get(); }
Node *VeinNodeFrom(const Node *n) { return n->from.get(); }
void VeinNodeSetFrom(Node *n, Node *from) { n->from = Ref(from); }
Node *const *VeinNodeChildren(const Node *n, uint32_t *count) { *count = uint32_t(n->children.size()); return n->children.data(); }
bool VeinNodeWay(const Node *n, bool rests, Matrix *out) { const auto &m = rests ? n->rests : n->way; if (m) *out = *m; return m.has_value(); }
void VeinNodeSetWay(Node *n, bool rests, const Matrix *m) { (rests ? n->rests : n->way) = *m; }
void VeinNodeEndWay(Node *n, bool rests) { (rests ? n->rests : n->way).reset(); }
Window *VeinNodeWindow(const Node *n) { return n->window(); }
void VeinNodeRedraw(Node *n) { n->redraw(); }
Matrix VeinNodeToWindow(const Node *n) { return n->toWindow(); }
plain::Point VeinNodeLocal(const Node *n, plain::Point p) { return plain::of(n->local(p)); }
ID2D1Geometry *VeinNodeOutline(const Node *n, float inset) { return n->outline(inset).Detach(); }
bool VeinNodeRounded(const Node *n) { return n->rounded(); }
bool VeinNodeLive(const Node *n) { return n->live(); }
Node *VeinNodeOutward(const Node *n) { return n->outward(); }
void VeinRelease(Node *n) { release(*n); }
Matrix VeinPoseMatrix(const Pose *p, plain::Size size) { return poseMatrix(*p, size); }
Matrix VeinPlaceOf(const Node *n) { return placeOf(*n); }
Matrix VeinDrawnAt(const Node *n) { return drawnAt(*n); }
bool VeinRightToLeft(const Node *n) { return rightToLeft(n); }
void VeinPutIn(Node *n, Node *to) { putIn(n, to); }
void VeinSeat(Node *n) { seat(n); }
void VeinPutAway(Node *n) { putAway(n); }
bool VeinIsIn(const Node *n, const Node *around) { return isIn(n, around); }
Node *VeinUnder(Window *w, plain::Point p) { return under(*w, p); }
Node *VeinUnderWhere(Window *w, plain::Point p, bool (*wanted)(Node *, IUnknown *), IUnknown *data) { return under(*w, p, [&](Node &n) { return wanted(&n, data); }); }
plain::Rect VeinSeenOf(const Node *n) { return plain::of(seenOf(*n)); }
bool VeinCanFocus(Node *n) { return canFocus(*n); }
bool VeinClips(const Node *n) { return clips(*n); }

// ---- Windows

HWND VeinWindowHwnd(const Window *w) { return w->hwnd(); }
float VeinWindowScale(const Window *w) { return w->scale(); }
Node *VeinWindowRoot(const Window *w) { return w->root(); }
plain::Size VeinWindowSize(const Window *w) { return plain::of(w->size()); }
void VeinWindowRedraw(Window *w) { w->redraw(); }
Node *VeinWindowFocused(const Window *w) { return w->focused(); }
void VeinWindowFocus(Window *w, Node *n, uint32_t how) { w->focus(n, Focused(how)); }
void VeinWindowSeeThrough(Window *w, bool on) { w->seeThrough(on); }
IDCompositionVisual *VeinWindowLayer(Window *w) { return w->layer(); }
POINT VeinWindowScreen(const Window *w, plain::Point p) { return w->screen(p); }
plain::Point VeinWindowFromScreen(const Window *w, POINT p) { return plain::of(w->fromScreen(p)); }
bool VeinWindowPanel(const Window *w) { return w->panel(); }
Window *VeinWindowOwner(const Window *w) { return w->owner(); }
bool VeinWindowFrosted(const Window *w) { return w->frosted(); }
bool VeinWindowOpen(const Window *w) { return w->open(); }
bool VeinWindowActive(const Window *w) { return w->active(); }
float VeinWindowTitleBar(const Window *w) { return w->titleBar(); }
float VeinWindowTitleButtons(const Window *w) { return w->titleButtons(); }
void VeinWindowSetToolbar(Window *w, Node *bar, float height) { w->setToolbar(bar, height); }
Node *VeinWindowToolbar(const Window *w) { return w->toolbar(); }
Window *VeinWindowOf(HWND h) { return Window::of(h); }
Window *const *VeinWindows(uint32_t *count) { const auto &all = windows(); *count = uint32_t(all.size()); return all.data(); }
Window *VeinFront() { return front(); }
Window *VeinHostOf(Window *w) { return hostOf(w); }
Window *VeinOpenPanel(Window *over, bool aside, bool frosted) { return openPanel(over, aside, frosted); }
void VeinPlacePanel(Window *panel, const RECT *to, float scale) { placePanel(panel, *to, scale); }
void VeinThawPanel(Window *panel) { thawPanel(panel); }
void VeinHidePanel(Window *panel) { hidePanel(panel); }
void VeinClosePanel(Window *panel) { closePanel(panel); }
void VeinActOnFront(uint32_t what) { actOnFront(what); }

// ---- Keys, the pointer, fingers

uint32_t VeinMods() { return mods(); }
plain::Reader VeinKeyChord(const Key *k) { return readerOf(k->chord); }
bool VeinKeyIs(const Key *k, const char *chord, uint64_t length) { return k->is(view(chord, length)); }
const Key *VeinKey(uint32_t vk, uint32_t scan, bool down, bool repeat, uint32_t mods, const char *chord, uint64_t length) {
    static Key k;
    k = {vk, scan, down, repeat, mods, std::string(view(chord, length))};
    return &k;
}
const Key *VeinKeyFor(const char *chord, uint64_t length) { static Key k; k = keyFor(view(chord, length)); return &k; }
bool VeinKeyToFocus(Window *w, const Key *k) { return keyToFocus(*w, *k); }
bool VeinKeyTo(Window *w, uint32_t vk, uint32_t scan, bool down, bool repeat) { return keyTo(*w, vk, scan, down, repeat); }
bool VeinChordToFocus(Window *w, const char *chord, uint64_t length) { return chordToFocus(*w, view(chord, length)); }
plain::Reader VeinShortcuts() {
    Bytes b;
    const auto all = shortcuts();
    b.u32(uint32_t(all.size()));
    for (const Shortcut &s : all) { b.u32(s.slot); b.str(s.menu); b.str(s.title); b.str(s.chord); b.u32(s.off); }
    return lend(std::move(b.b));
}
bool VeinTell(const char *service, uint64_t length, const uint8_t *args, uint64_t size) { return tell(view(service, length), view(args, size)); }
void VeinFocusNext(Node *from, bool forward) { focusNext(from, forward); }
void VeinCancelPress() { cancelPress(); }
void VeinPressTaken() { pressTaken(); }
bool VeinAskMenu(Node *under) { return askMenu(under); }
POINT VeinPointerAt() { return pointerAt(); }
void VeinCursorChanged(Node *n) { cursorChanged(n); }
Node *VeinUnderFinger(Window *w, plain::Point p) { return underFinger(*w, p); }
void VeinHandDown(Window *w, plain::Point p, Node *under, uint32_t hand, uint32_t button, bool waits) { handDown(*w, p, under, hand, button, waits); }
void VeinHandMoved(Window *w, plain::Point p, bool up) { handMoved(*w, p, up); }
void VeinHandDrags() { handDrags(); }
bool VeinHandSelects() { return handSelects(); }
void VeinPenHovers(Window *w, plain::Point p) { penHovers(w, p); }
uint32_t VeinDragWays(Node *n, plain::Point at) { return dragWays(*n, at); }
bool VeinHearsHold(const Node *n) { return hearsHold(*n); }

// ---- Scrolling

bool VeinIsScroll(const Node *n) { return isScroll(n); }
Node *VeinScrollAround(Node *n) { return scrollAround(n); }
plain::Scrolled VeinScrolled(Node *scroll) { const Scrolled s = scrolled(scroll); return {plain::of(s.at), plain::of(s.content), plain::of(s.view), {s.inset[0], s.inset[1], s.inset[2], s.inset[3]}, s.zoom}; }
plain::Point VeinScrolledAlong(Node *scroll) { return plain::of(scrolledAlong(scroll)); }
uint32_t VeinScrollWays(Node *scroll) { const auto [x, y] = scrollWays(scroll); return (x ? 1 : 0) | (y ? 2 : 0); }
Node *const *VeinInReadingOrder(Node *n, uint32_t *count) {
    static std::vector<Node *> all;
    all = inReadingOrder(n);
    *count = uint32_t(all.size());
    return all.data();
}
void VeinScrollTo(Node *scroll, plain::Point to, bool animated) { scrollTo(scroll, to, animated); }
plain::Scrolls VeinScrolls(Node *scroll) { const Scrolls s = scrolls(scroll); return {s.flags, s.dismiss, s.slows, s.snaps}; }
void VeinScrollHold(Node *scroll, void (*lost)(IUnknown *), IUnknown *data) { scrollHold(scroll, held<void>(lost, data)); }
void VeinScrollPlace(Node *scroll, plain::Point to) { scrollPlace(scroll, to); }
void VeinScrollFree(Node *scroll) { scrollFree(scroll); }
plain::Point VeinScrollRest(Node *scroll, plain::Point to, plain::Point from) { return plain::of(scrollRest(scroll, to, from)); }
void VeinScrollRoom(Node *scroll, float top) { scrollRoom(scroll, top); }
void VeinScrollZoom(Node *scroll, const Zoomed *z, plain::Point of, plain::Point in) { scrollZoom(scroll, z, of, in); }
void VeinScrollZoomEnd(Node *scroll) { scrollZoom(scroll, nullptr, {}, {}); }
bool VeinIsSticky(const Node *n) { return isSticky(*n); }
void VeinScrollIntoView(Node *n) { scrollIntoView(n); }
void VeinShowPart(Node *n, const Rect *part) { showPart(n, *part); }
bool VeinScrollBy(Node *n, plain::Point by) { return scrollBy(n, by); }

// ---- Registering

void VeinOnFacet(uint32_t id, void (*f)(uint32_t, Node *, plain::Reader)) { onFacet(id, [f](uint32_t slot, Node *n, Reader bytes) { f(slot, n, plain::of(bytes)); }); }
void VeinOnKind(uint32_t kind, Node *(*make)(uint32_t, uint32_t)) { onKind(kind, make); }
void VeinOnNative(const char *name, uint64_t length, Node *(*make)()) { onNative(view(name, length), make); }
void VeinOnNativeSized(const char *name, uint64_t length, Node *(*make)(), plain::Size (*size)(plain::Reader, float)) { onNative(view(name, length), make, [size](Reader args, float maxW) -> Size { return size(plain::of(args), maxW); }); }
void VeinOnCall(const char *name, uint64_t length, void (*f)(uint32_t, plain::Reader)) { onCall(view(name, length), [f](uint32_t request, Reader args) { f(request, plain::of(args)); }); }
void VeinReply(uint32_t request, int32_t status, const uint8_t *body, uint64_t length) { reply(request, status, view(body, length)); }
void VeinOnSource(const char *name, uint64_t length, IUnknown *(*start)(uint32_t, plain::Reader), void (*stop)(IUnknown *)) {
    onSource(view(name, length), [=](uint32_t slot, Reader args) -> Stop {
        Com<IUnknown> it;
        it.Attach(start(slot, plain::of(args)));
        if (!it) return nullptr;
        return [=] { stop(it.Get()); };
    });
}
void VeinOnVerb(const char *name, uint64_t length, void (*f)(plain::Reader)) { onVerb(view(name, length), [f](const std::vector<std::string> &words) { f(readerOf(listed(words))); }); }

void VeinEmit(uint32_t slot, uint32_t code, float b, const uint8_t *body, uint64_t length) { emit(slot, code, b, view(body, length)); }
void VeinEvent(uint32_t kind, uint32_t slot, float a, float b, const uint8_t *body, uint64_t length) { event(kind, slot, a, b, view(body, length)); }
void VeinAfterCommit(void (*f)(IUnknown *), IUnknown *data) { afterCommit(held<void>(f, data)); }
bool VeinBusy() { return busy(); }
void VeinEnvironmentChanged() { environmentChanged(); }

// ---- `Hooks`

void VeinHookInstead(bool (*f)()) { hooks().instead = f; }
bool VeinAskInstead() { return hooks().instead(); }
void VeinHookExec(void (*f)(uint32_t, plain::Reader, plain::Reader)) {
    hooks().exec = [f](uint32_t request, const std::vector<std::string> &args, std::string_view input) { f(request, readerOf(listed(args)), readerOf(input)); };
}
void VeinHookPickFolder(void (*f)(uint32_t)) { hooks().pickFolder = f; }
void VeinHookCopy(void (*f)(plain::Reader)) { hooks().copy = [f](std::string_view text) { f(readerOf(text)); }; }
void VeinHookWatch(void (*f)(plain::Reader)) { hooks().watch = [f](const std::vector<std::string> &paths) { f(readerOf(listed(paths))); }; }
void VeinHookRound(void (*f)(plain::Reader, uint64_t, uint64_t, uint64_t)) { hooks().round = [f](std::string_view events, uint64_t blood, uint64_t applying, uint64_t bytes) { f(readerOf(events), blood, applying, bytes); }; }
void VeinHookComing(void (*f)(plain::Reader)) { hooks().coming = [f](std::string_view operations) { f(readerOf(operations)); }; }
void VeinHookMayQuit(bool (*f)()) { hooks().mayQuit = f; }
bool VeinAskMayQuit() { return !hooks().mayQuit || hooks().mayQuit(); }
void VeinHookKeepsRunning(bool (*f)()) { hooks().keepsRunning = f; }
bool VeinAskKeepsRunning() { return hooks().keepsRunning && hooks().keepsRunning(); }

using MessageHook = bool (*)(Window *, uint32_t, WPARAM, LPARAM, LRESULT *);
static auto messages(MessageHook f) { return [f](Window &w, UINT m, WPARAM wp, LPARAM lp, LRESULT &r) { return f(&w, m, wp, lp, &r); }; }
void VeinHookMessage(MessageHook f) { hooks().message = messages(f); }
bool VeinAskMessage(Window *w, uint32_t m, WPARAM wp, LPARAM lp, LRESULT *r) { return hooks().message(*w, m, wp, lp, *r); }
void VeinHookHand(MessageHook f) { hooks().hand = messages(f); }
bool VeinAskHand(Window *w, uint32_t m, WPARAM wp, LPARAM lp, LRESULT *r) { return hooks().hand(*w, m, wp, lp, *r); }

using KeyHook = bool (*)(Window *, const Key *);
static auto keys(KeyHook f) { return [f](Window &w, const Key &k) { return f(&w, &k); }; }
void VeinHookKey(KeyHook f) { hooks().key = keys(f); }
bool VeinAskKey(Window *w, const Key *k) { return hooks().key(*w, *k); }
void VeinHookSelected(KeyHook f) { hooks().selected = keys(f); }
bool VeinAskSelected(Window *w, const Key *k) { return hooks().selected(*w, *k); }
void VeinHookUnused(KeyHook f) { hooks().unused = keys(f); }
bool VeinAskUnused(Window *w, const Key *k) { return hooks().unused(*w, *k); }

void VeinHookStage(Node *(*f)(Window *)) { hooks().stage = [f](Window &w) { return f(&w); }; }
Node *VeinAskStage(Window *w) { return hooks().stage ? hooks().stage(*w) : nullptr; }
void VeinHookMoving(bool (*f)(Node *, const Rect *, bool)) { hooks().moving = [f](Node &n, Rect to, bool animate) { return f(&n, &to, animate); }; }
bool VeinAskMoving(Node *n, const Rect *to, bool animate) { return hooks().moving && hooks().moving(*n, *to, animate); }
void VeinHookChanging(void (*f)(Node *, uint64_t)) { hooks().changing = [f](Node &n, const VeinText *text) { f(&n, uint64_t(text)); }; }
void VeinToldChanging(Node *n, uint64_t text) { if (hooks().changing) hooks().changing(*n, reinterpret_cast<const VeinText *>(text)); }
void VeinHookLook(void (*f)(Node *, Seen *)) { hooks().look = [f](Node &n, Seen &now) { f(&n, &now); }; }
void VeinToldLook(Node *n, Seen *now) { if (hooks().look) hooks().look(*n, *now); }
void VeinHookLeaves(bool (*f)(Node *)) { hooks().leaves = [f](Node &n) { return f(&n); }; }
bool VeinAskLeaves(Node *n) { return hooks().leaves && hooks().leaves(*n); }
void VeinHookObject(LRESULT (*f)(Window *, WPARAM, LPARAM)) { hooks().object = [f](Window &w, WPARAM wp, LPARAM lp) { return f(&w, wp, lp); }; }
LRESULT VeinAskObject(Window *w, WPARAM wp, LPARAM lp) { return hooks().object ? hooks().object(*w, wp, lp) : 0; }

using NodeHook = void (*)(Node *);
static auto nodes(NodeHook f) { return [f](Node &n) { f(&n); }; }
void VeinHookScrolled(NodeHook f) { hooks().scrolled = nodes(f); }
void VeinToldScrolled(Node *n) { hooks().scrolled(*n); }
void VeinHookScrolls(NodeHook f) { hooks().scrolls = nodes(f); }
void VeinToldScrolls(Node *n) { hooks().scrolls(*n); }
void VeinHookPointer(void (*f)(Window *, uint32_t, plain::Point, Node *)) { hooks().pointer = [f](Window &w, uint32_t phase, Point p, Node *under) { f(&w, phase, plain::of(p), under); }; }
void VeinToldPointer(Window *w, uint32_t phase, plain::Point p, Node *under) { hooks().pointer(*w, phase, p, under); }
void VeinHookSettled(void (*f)()) { hooks().settled = f; }
void VeinToldSettled() { hooks().settled(); }
void VeinHookPlates(void (*f)(Node *, OutNodes *)) { hooks().plates = [f](Node &anchor) { std::vector<Node *> all; f(&anchor, out(all)); return all; }; }
Node *const *VeinAskPlates(Node *anchor, uint32_t *count) {
    static std::vector<Node *> all;
    all = hooks().plates ? hooks().plates(*anchor) : std::vector<Node *>();
    *count = uint32_t(all.size());
    return all.data();
}
void VeinHookMenu(void (*f)(Node *, bool)) { hooks().menu = [f](Node &n, bool byKey) { f(&n, byKey); }; }
void VeinToldMenu(Node *n, bool byKey) { hooks().menu(*n, byKey); }

using WindowHook = void (*)(Window *);
static auto ofWindow(WindowHook f) { return [f](Window &w) { f(&w); }; }
void VeinHookFocused(WindowHook f) { hooks().focused = ofWindow(f); }
void VeinToldFocused(Window *w) { hooks().focused(*w); }
void VeinHookDrawing(WindowHook f) { hooks().drawing = ofWindow(f); }
void VeinToldDrawing(Window *w) { hooks().drawing(*w); }
void VeinHookClosing(WindowHook f) { hooks().closing = ofWindow(f); }
void VeinToldClosing(Window *w) { hooks().closing(*w); }

// ---- Time

void VeinWork(void (*f)(uint64_t), uint64_t data) {
    struct Job { void (*f)(uint64_t); uint64_t data; };
    auto run = [](PTP_CALLBACK_INSTANCE, void *p) { const std::unique_ptr<Job> j(static_cast<Job *>(p)); j->f(j->data); };
    auto *j = new Job{f, data};
    if (!TrySubmitThreadpoolCallback(run, j, nullptr)) run(nullptr, j);
}
void VeinApart(void (*f)(uint64_t), uint64_t data) { sys::apart([=] { f(data); }); }
int32_t VeinAppTrap() { return blood_cdylib_last_trap(); }
plain::Reader VeinAppTrapMessage() { const char *why = blood_last_trap_msg(); return lend(std::string(why ? why : "")); }
void VeinAppThreadLeave() { blood_thread_leave(); }
double VeinNow() { return now(); }
Timer VeinAfter(uint32_t ms, void (*f)(IUnknown *), IUnknown *data) { return after(ms, held<void>(f, data)); }
Timer VeinEvery(uint32_t ms, void (*f)(IUnknown *), IUnknown *data) { return every(ms, held<void>(f, data)); }
void VeinCancel(Timer t) { cancel(t); }
Ticket VeinFrames(bool (*f)(double, IUnknown *), IUnknown *data) { return frames(held<bool, double>(f, data)); }
void VeinStopFrames(Ticket t) { stopFrames(t); }

// ---- The environment

bool VeinReduceMotion() { return reduceMotion(); }
float VeinTextScale() { return textScale(); }
plain::Reader VeinLanguage() { return lend(language()); }
uint32_t VeinSpeaksIn() { return speaks(); }
plain::Reader VeinLocaleTag() { return lend(localeTag()); }
plain::Reader VeinLanguages() { return lend(languages()); }
}
}
