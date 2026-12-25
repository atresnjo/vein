// host.h for the host's Blood: what ../blood.h declares, a line each. flat_access.cpp has what assistive technology and the
// menus of texts ask of a node. And what a node is in C++ for as long as `Node` is a class: its constructor and destructor, the
// bodies of its own virtual methods, its extras and decorations.
#include "../blood.h"
#include "core.h"

using namespace vein;

// host/win/node.blood reads these where they lie. When one moved, the number there and here is another.
#pragma clang diagnostic ignored "-Winvalid-offsetof"
#define LIES(type, field, at) static_assert(offsetof(type, field) == at, #type "::" #field " is not where node.blood reads it")
LIES(Node, slot, 8); LIES(Node, kind, 12); LIES(Node, component, 16); LIES(Node, id, 24); LIES(Node, parent, 32);
LIES(Node, from, 40); LIES(Ref, id, 8);
LIES(Node, host, 56); LIES(Node, frame, 88); LIES(Node, drawn, 104); LIES(Node, pinned, 120); LIES(Node, fade, 128);
LIES(Node, state, 132); LIES(Node, paint, 136); LIES(Node, pose, 176); LIES(Node, posed, 224);
LIES(Node, leaving, 284); LIES(Node, corners, 288); LIES(Node, smooth, 304); LIES(Node, widths, 308);
LIES(Node, sides, 324); LIES(Node, line, 356); LIES(Node, dash, 360); LIES(Node, gap, 364); LIES(Node, sided, 368);
LIES(Node, cornered, 369); LIES(Node, clip, 372); LIES(Node, hidden, 376); LIES(Node, carries, 377);
LIES(Node, heeds, 378); LIES(Node, rowsMove, 379); LIES(Node, role, 380); LIES(Node, dir, 384);
LIES(Node, floats, 388);
// What holds something of Blood's, or of C++'s that Blood reads: `from`, a list, motion's two matrices, and the core's `last`,
// which comes after `extras` and `decors` and so moves with the size of a std::vector. host/win/core/node_tests.blood has
// the same numbers.
LIES(Node, children, 64); LIES(Node::BloodList, held, 0); LIES(Node::BloodList, raw, 8); LIES(Node, spare, 80);
static_assert(sizeof(Node::BloodList) == 16, "a list of Blood's is two words");
LIES(Node, way, 228); LIES(Node, rests, 256); LIES(Node::Way, at, 0); LIES(Node::Way, has, 24);
static_assert(sizeof(Node::Way) == 28 && alignof(Node::Way) == 4, "Node::Way is not what node.blood reads");
LIES(Node, last, 440); LIES(Node::Last, all, 0); LIES(Node::Last, own, 16); LIES(Node::Last, from, 32); LIES(Node::Last, to, 33);
LIES(Node::Last, touched, 34); LIES(Node::Last, known, 35); LIES(Node::Last, paints, 36); LIES(Node::Last, edged, 37);
static_assert(sizeof(Node::Last) == 40, "Node::Last is not what node.blood reads");
LIES(Ref, slot, 0); static_assert(sizeof(Ref) == 16, "a Ref is not what node.blood reads");
LIES(Draw, dc, 0); LIES(Draw, window, 8); LIES(Draw, scale, 16); LIES(Draw, opacity, 20); LIES(Draw, at, 24);
LIES(Draw, picture, 48); LIES(Draw, paper, 49); LIES(Draw, sheet, 52); LIES(Draw, layers, 56);
LIES(Key, vk, 0); LIES(Key, scan, 4); LIES(Key, down, 8); LIES(Key, repeat, 9); LIES(Key, mods, 12);

namespace vein {
extern "C" {
// Exports of node.blood that only the methods of `Node` below call.
void VeinNodeSetFrame(Node *n, plain::Rect r, bool animate);
void VeinNodeSetPaint(Node *n, const VeinPaint *p);
bool VeinNodeHits(Node *n, plain::Point p);
}
}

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
/// Every `Decor` is one of these: `VeinNodeDecorAt` counts on that.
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
// ---- What a node has of C++'s own, for as long as `Node` is a class of it

static uint64_t lastId;
Node::Node() : id(++lastId) { paint.opacity = 1; }
Node::~Node() {
    if (last.known) VeinPaintEnds(this);
    VeinNodeForgotten(this);
}
void Node::setFrame(Rect r, bool animate) { VeinNodeSetFrame(this, plain::of(r), animate); }
void Node::setPaint(const VeinPaint &p) { VeinNodeSetPaint(this, &p); }
bool Node::hits(Point p) { return VeinNodeHits(this, plain::of(p)); }
bool Node::leaves() { return parent && hooks().leaves && hooks().leaves(*this); }
void Node::redraw() { if (Window *w = window()) w->redraw(*this); }
void Node::decorate(Extra *d) {
    auto *one = dynamic_cast<Decor *>(d);
    if (one && std::find(decors.begin(), decors.end(), one) == decors.end()) decors.push_back(one);
    redraw();
}
void Node::undecorate(Extra *d) {
    auto *one = dynamic_cast<Decor *>(d);
    decors.erase(std::remove(decors.begin(), decors.end(), one), decors.end());
    redraw();
}

plain::Reader lend(std::string bytes) { lent = std::move(bytes); return readerOf(lent); }
plain::Reader lend(const std::vector<std::string> &all) { return lend(listed(all).b); }

extern "C" {

// ---- Nodes made in Blood, and those of no kind of their own: `new_node` and `free_node` of node.blood

Node *VeinNodeNew() { return new Node; }
void VeinNodeDelete(Node *n) { delete n; }
NodeCalls *VeinNodeCalls(Node *n) { auto *b = dynamic_cast<BloodNode *>(n); return b ? b->calls.Get() : nullptr; }
NodeCalls *VeinPlainNode() { static Methods<true> all; return &all; }
NodeCalls *VeinAnyNode() { static Methods<false> all; return &all; }
DecorCalls *VeinPlainDecor() { static PlainDecor all; return &all; }

void VeinPutText(OutText *o, const char *text, uint64_t length) { reinterpret_cast<std::string *>(o)->assign(text, length); }
void VeinPutWide(OutWide *o, const char *text, uint64_t length) { *reinterpret_cast<std::wstring *>(o) = wide(view(text, length)); }
void VeinPutRect(OutRects *o, const Rect *r) { reinterpret_cast<std::vector<Rect> *>(o)->push_back(*r); }
void VeinPutNode(OutNodes *o, Node *n) { reinterpret_cast<std::vector<Node *> *>(o)->push_back(n); }

// ---- Data that parts keep on a node

IUnknown *VeinNodeSide(Node *n, uint64_t key) { auto *e = static_cast<BloodExtra *>(extraOf(n, key)); return e ? e->data.Get() : nullptr; }
void VeinNodeSetSide(Node *n, uint64_t key, IUnknown *data) { setExtra(n, key, data ? std::make_unique<BloodExtra>(data) : nullptr); }
DecorCalls *VeinNodeDecor(Node *n, uint64_t key) { auto *e = static_cast<BloodDecor *>(extraOf(n, key)); return e ? e->calls.Get() : nullptr; }
void VeinNodeSetDecor(Node *n, uint64_t key, DecorCalls *calls) {
    setExtra(n, key, calls ? std::make_unique<BloodDecor>(calls) : nullptr);
    if (calls) n->decorate(extraOf(n, key));
}
void VeinExtrasGone(Node *n) { for (size_t i = 0; i < n->extras.size(); i++) n->extras[i].second->gone(*n); }
DecorCalls *VeinNodeDecorAt(const Node *n, uint32_t i) { return i < n->decors.size() ? static_cast<BloodDecor *>(n->decors[i])->calls.Get() : nullptr; }
void VeinNodeDrawsDecor(Node *n, uint64_t key, bool on) {
    auto *one = dynamic_cast<Decor *>(extraOf(n, key));
    if (!one) return;
    auto &all = n->decors;
    if (on == (std::find(all.begin(), all.end(), one) != all.end())) return;
    if (!on) { n->undecorate(one); return; }
    n->decorate(one);
    std::rotate(all.begin(), all.end() - 1, all.end());
}
bool VeinNodeLit(Node *n, VeinColor *words, VeinColor *on) { auto *l = n->get<Lit>(); if (l) { *words = l->words; *on = l->on; } return l; }
void VeinNodeSetLit(Node *n, VeinColor words, VeinColor on) { auto &l = n->ensure<Lit>(); l.words = words; l.on = on; }

// ---- Colors. The devices are draw.blood's

uint32_t VeinArgb(VeinColor c) { return argb(c); }
uint32_t VeinArgbIn(VeinColor c, bool dark) { return argb(c, dark); }
D2D1_COLOR_F VeinColorNow(VeinColor c) { return color(c); }

// ---- Nodes. What a node is and does by itself is node.blood's

void VeinNodeRedraw(Node *n) { n->redraw(); }
Matrix VeinNodeToWindow(const Node *n) { return n->toWindow(); }
Matrix VeinPoseMatrix(const Pose *p, plain::Size size) { return poseMatrix(*p, size); }
Matrix VeinPlaceOf(const Node *n) { return placeOf(*n); }
Matrix VeinDrawnAt(const Node *n) { return drawnAt(*n); }

// ---- Windows

// The methods of a window are window.blood's.
Window *const *VeinWindows(uint32_t *count) { const auto &all = windows(); *count = uint32_t(all.size()); return all.data(); }

// ---- Keys. The pointer and fingers are pointer.blood's

plain::Reader VeinKeyChord(const Key *k) { return readerOf(k->chord); }
const Key *VeinKey(uint32_t vk, uint32_t scan, bool down, bool repeat, uint32_t mods, const char *chord, uint64_t length) {
    static Key k;
    k = {vk, scan, down, repeat, mods, std::string(view(chord, length))};
    return &k;
}


// ---- `Hooks`

void VeinHookInstead(bool (*f)()) { hooks().instead = f; }
bool VeinAskInstead() { return hooks().instead(); }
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
void VeinToldPointer(Window *w, uint32_t phase, plain::Point p, Node *under) { if (hooks().pointer) hooks().pointer(*w, phase, p, under); }
void VeinHookPlates(void (*f)(Node *, OutNodes *)) { hooks().plates = [f](Node &anchor) { std::vector<Node *> all; f(&anchor, out(all)); return all; }; }
Node *const *VeinAskPlates(Node *anchor, uint32_t *count) {
    static std::vector<Node *> all;
    all = hooks().plates ? hooks().plates(*anchor) : std::vector<Node *>();
    *count = uint32_t(all.size());
    return all.data();
}
void VeinHookMenu(void (*f)(Node *, bool)) { hooks().menu = [f](Node &n, bool byKey) { f(&n, byKey); }; }
void VeinToldMenu(Node *n, bool byKey) { if (hooks().menu) hooks().menu(*n, byKey); }

using WindowHook = void (*)(Window *);
static auto ofWindow(WindowHook f) { return [f](Window &w) { f(&w); }; }
void VeinHookFocused(WindowHook f) { hooks().focused = ofWindow(f); }
void VeinToldFocused(Window *w) { hooks().focused(*w); }
void VeinHookDrawing(WindowHook f) { hooks().drawing = ofWindow(f); }
void VeinToldDrawing(Window *w) { hooks().drawing(*w); }
void VeinHookClosing(WindowHook f) { hooks().closing = ofWindow(f); }
void VeinToldClosing(Window *w) { hooks().closing(*w); }

// ---- The environment

plain::Reader VeinLanguage() { return lend(language()); }
plain::Reader VeinLocaleTag() { return lend(localeTag()); }
plain::Reader VeinLanguages() { return lend(languages()); }
}
}
