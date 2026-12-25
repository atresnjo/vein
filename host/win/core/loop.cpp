// The conversation with Blood: events go in, operations come out and change the nodes.
#include "core.h"
#include "../system/system.h"
#include <set>

namespace vein {

// ---- What the parts registered. They do so before `main`, in no order.

struct Component { std::function<Node *()> make; SizeFn size; };
struct Registry {
    std::unordered_map<uint32_t, FacetFn> facets;
    std::unordered_map<uint32_t, MakeFn> kinds;
    std::unordered_map<std::string, Component> natives;
    std::unordered_map<std::string, CallFn> calls;
    std::unordered_map<std::string, SourceFn> sources;
};
static Registry &registry() { static auto &r = *new Registry; return r; }
void onFacet(uint32_t id, FacetFn fn) { registry().facets[id] = std::move(fn); }
void onKind(uint32_t kind, MakeFn make) { registry().kinds[kind] = std::move(make); }
void onNative(std::string_view name, std::function<Node *()> make, SizeFn size) { registry().natives[std::string(name)] = {std::move(make), std::move(size)}; }
void onCall(std::string_view name, CallFn fn) { registry().calls[std::string(name)] = std::move(fn); }
void onSource(std::string_view name, SourceFn fn) { registry().sources[std::string(name)] = std::move(fn); }
bool tell(std::string_view service, std::string_view args) {
    auto f = registry().calls.find(std::string(service));
    if (f == registry().calls.end()) return false;
    auto *p = reinterpret_cast<const uint8_t *>(args.data() ? args.data() : "");
    f->second(0, {p, p + args.size()});
    return true;
}

// ---- Nodes in their slots

static auto &slots() { static auto &all = *new std::unordered_map<uint32_t, Node *>; return all; }
static auto &running() { static auto &all = *new std::unordered_map<uint32_t, Stop>; return all; } // sources
static std::vector<Node *> left; // destroyed when nothing is at work with them
static bool applying;
Node *at(uint32_t slot) { auto i = slots().find(slot); return i == slots().end() ? nullptr : i->second; }
void put(uint32_t slot, Node *n) { if (n) slots()[slot] = n; else slots().erase(slot); }
size_t nodeCount() { return slots().size(); }
/// Those the host put in the tree without a slot, by their ids: a menu's view, the page of a window, a panel's content.
static auto &unslotted() { static auto &all = *new std::unordered_map<uint64_t, Node *>; return all; }
void forgotten(const Node &n) { unslotted().erase(n.id); }
Node *Ref::get() const {
    if (!id) return nullptr;
    if (slot) { Node *n = vein::at(slot); return n && n->id == id ? n : nullptr; }
    const auto i = unslotted().find(id);
    return i == unslotted().end() ? nullptr : i->second;
}
bool Node::live() const { return slot ? vein::at(slot) == this : unslotted().count(id) > 0; }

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

/// The node Blood's children of `slot` go in; 0 is the app's window.
static Node *insideOf(uint32_t slot) {
    Node *n = slot ? at(slot) : nullptr;
    if (n) return n->inside();
    return mainWindow() ? mainWindow()->content : nullptr;
}
static void detach(Node *n) {
    if (!n->parent) return;
    if (auto *w = static_cast<Win *>(n->window())) { w->painter.left(*n); w->wake(); }
    auto &all = n->parent->children;
    all.erase(std::remove(all.begin(), all.end(), n), all.end());
    n->parent = nullptr;
}
static void leave(Node *n);
static void attach(Node *n, Node *to) {
    detach(n);
    if (!to) return;
    if (!n->slot) unslotted()[n->id] = n;
    n->parent = to;
    auto &all = to->children;
    // What the host put there itself, an overlay's layer, has no slot and stays above.
    all.insert(n->slot ? std::find_if(all.begin(), all.end(), [](Node *c) { return !c->slot; }) : all.end(), n);
    n->redraw();
}
void putIn(Node *n, Node *to) { attach(n, to); }
void putAway(Node *n) {
    detach(n);
    leave(n);
}
/// Slots from here on are the host's own, for nodes Blood removed that are still on their way out.
static const uint32_t OWN = 0xF0000000;
static uint32_t ownSlot() { static uint32_t last = OWN; return last = last == ~0u ? OWN : last + 1; }
void seat(Node *n) { if (!n->slot) put(n->slot = ownSlot(), n); }
bool Node::leaves() { return parent && hooks().leaves && hooks().leaves(*this); }
/// Its slots are free for others at once.
static void depart(Node *n) {
    if (n->slot >= OWN) return; // one in it was on its way before
    pointerGone(*n);
    focusLeaves(*n);
    if (n->slot && at(n->slot) == n) put(n->slot, nullptr);
    put(n->slot = ownSlot(), n);
    for (Node *c : n->children) depart(c);
    if (Node *in = n->inside(); in && in != n) { in->leaving = n->leaving; depart(in); }
}
static int handling;
static std::vector<std::function<void()>> ends; // of windows; they still know their nodes
/// Destroys what left, once nothing that is under way can still use it.
static void sweep() {
    static bool asked;
    if (asked || (left.empty() && ends.empty())) return;
    asked = true;
    post([] {
        asked = false;
        // Inside of another message (a dialog's loop, a drag): the end of that one asks again.
        if (handling > 1 || applying || drawing()) return;
        while (!ends.empty()) for (auto &end : std::exchange(ends, {})) end();
        while (!left.empty()) for (Node *n : std::exchange(left, {})) delete n;
    });
}
void whenIdle(std::function<void()> f) { ends.push_back(std::move(f)); sweep(); }
Handling::Handling() { handling++; }
Handling::~Handling() { if (!--handling) sweep(); }
static bool floats(uint32_t kind) { return kind >= K_SHEET; }
static void create(uint32_t slot, uint32_t kind, uint32_t parent) {
    auto maker = registry().kinds.find(kind);
    Node *n;
    if (maker != registry().kinds.end()) n = maker->second(slot, parent);
    else {
        if (kind != K_BOX && kind != K_MATERIAL && kind != K_NATIVE && kind != K_LISTEN) notYet("kind " + std::to_string(kind));
        n = new Node;
    }
    n->slot = slot;
    n->kind = kind;
    put(slot, n);
    if (floats(kind)) n->from = Ref(at(parent)); else attach(n, insideOf(parent));
}
/// The one that leaves now: what its part still says of it is for nobody, and its slot may be another's in the same batch.
static Node *going;
static void leave(Node *n) {
    for (Node *c : std::vector<Node *>(n->children)) leave(c);
    if (Node *in = n->inside(); in && in != n) leave(in);
    Node *const before = std::exchange(going, n);
    pointerGone(*n);
    focusGone(*n, true);
    n->gone();
    for (size_t i = 0; i < n->extras.size(); i++) n->extras[i].second->gone(*n);
    windowGone(*n);
    paintGone(*n);
    going = before;
    if (n->slot && at(n->slot) == n) put(n->slot, nullptr);
    forgotten(*n);
    left.push_back(n);
    if (!handling) sweep();
}
static void remove(uint32_t slot) {
    if (auto s = running().find(slot); s != running().end()) { Stop stop = std::move(s->second); running().erase(s); if (stop) stop(); }
    if (Node *n = at(slot)) {
        if (n->leaves()) { n->leaving = true; depart(n); n->redraw(); return; }
        detach(n);
        leave(n);
    }
}
void release(Node &n) {
    if (!n.leaving || !n.live()) return;
    detach(&n);
    leave(&n);
    if (!busy()) post([] { if (!busy()) focusCommitted(); });
}
static void order(uint32_t slot, Reader &r, uint32_t count) {
    Node *in = insideOf(slot);
    std::vector<Node *> listed;
    for (uint32_t i = 0; i < count; i++) if (Node *n = at(r.u32()); n && !floats(n->kind)) listed.push_back(n);
    if (!in) return;
    for (Node *n : listed) if (n->parent != in) attach(n, in);
    auto &all = in->children;
    // One on its way out keeps to the one it was above.
    std::vector<std::pair<Node *, Node *>> stays; // it, and what is below it
    for (size_t i = 0; i < all.size(); i++) if (all[i]->leaving) stays.push_back({all[i], i ? all[i - 1] : nullptr});
    all.erase(std::remove_if(all.begin(), all.end(), [](Node *n) { return n->leaving; }), all.end());
    auto isListed = [&](Node *n) { return std::find(listed.begin(), listed.end(), n) != listed.end(); };
    if (listed.size() == all.size()) all = listed;
    else {
        all.erase(std::remove_if(all.begin(), all.end(), isListed), all.end());
        all.insert(all.end(), listed.begin(), listed.end());
    }
    for (auto &[n, below] : stays) all.insert(below ? std::find(all.begin(), all.end(), below) + (std::find(all.begin(), all.end(), below) != all.end()) : all.begin(), n);
    std::stable_partition(all.begin(), all.end(), [](Node *n) { return n->slot != 0; });
    in->redraw();
}
static void facet(uint32_t slot, uint32_t id, Reader r) {
    auto f = registry().facets.find(id);
    if (f == registry().facets.end()) { if (r.has()) notYet("facet " + std::to_string(id)); return; }
    f->second(slot, at(slot), r);
}
static Reader blob(Reader &r) {
    std::string_view s = r.data();
    // An empty one is there all the same: only a facet that goes has no bytes at all.
    static const uint8_t nothing = 0;
    auto *p = s.data() ? reinterpret_cast<const uint8_t *>(s.data()) : &nothing;
    return {p, p + s.size()};
}
static void native(uint32_t slot, uint32_t parent, std::string_view name, Reader args) {
    auto c = registry().natives.find(std::string(name));
    if (c == registry().natives.end()) notYet("component " + std::string(name));
    Node *n = c == registry().natives.end() ? new Node : c->second.make();
    n->slot = slot;
    n->kind = K_NATIVE;
    if (c != registry().natives.end()) n->component = c->first.c_str();
    put(slot, n);
    attach(n, insideOf(parent));
    n->args(args);
}
static void listen(uint32_t slot, std::string_view name, Reader args) {
    if (auto s = running().find(slot); s != running().end()) { Stop stop = std::move(s->second); running().erase(s); if (stop) stop(); }
    auto f = registry().sources.find(std::string(name));
    if (f == registry().sources.end()) { notYet("source " + std::string(name)); return; }
    Stop stop = f->second(slot, args);
    running()[slot] = std::move(stop);
}
extern "C" uint64_t vein_host_measure_native(uint64_t name, uint64_t nameLength, uint64_t args, uint64_t length, float maxW) {
    auto c = registry().natives.find(std::string(reinterpret_cast<const char *>(name), size_t(nameLength)));
    Size s;
    if (c != registry().natives.end() && c->second.size) {
        auto *p = reinterpret_cast<const uint8_t *>(args);
        s = c->second.size(Reader{p, p + length}, maxW);
    }
    float w = std::min(std::ceil(s.w), maxW), h = std::ceil(s.h);
    uint32_t a, b;
    memcpy(&a, &w, 4);
    memcpy(&b, &h, 4);
    return uint64_t(a) << 32 | b;
}

// ---- Events

uint64_t nowMs() {
    static const uint64_t fixed = strtoull(variable("VEIN_NOW_MS").c_str(), nullptr, 10);
    if (fixed) return fixed;
    FILETIME f;
    GetSystemTimePreciseAsFileTime(&f);
    return ((uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10000;
}
int32_t zoneMinutes() {
    TIME_ZONE_INFORMATION z;
    DWORD which = GetTimeZoneInformation(&z);
    return -(z.Bias + (which == TIME_ZONE_ID_DAYLIGHT ? z.DaylightBias : which == TIME_ZONE_ID_STANDARD ? z.StandardBias : 0));
}

static uint64_t blood;
static bool open_, pumping;
static std::string events, operations;
static std::vector<std::function<void()>> committed;
bool started() { return open_; }
bool busy() { return applying; }
void afterCommit(std::function<void()> fn) {
    committed.push_back(std::move(fn));
    // Outside of a batch there is none to wait for, but the caller is not done yet either.
    if (!applying) post([] { if (!applying) for (auto &fn : std::exchange(committed, {})) fn(); });
}

void endTrapped() {
    const int trap = int(blood_cdylib_last_trap());
    if (!trap) die("the app could not be made");
    const char *why = blood_last_trap_msg();
    die("Blood stopped (%d): %s", trap, why && *why ? why : "no reason given");
}
/// After a trap an answer is 0, as it is when there is nothing to do.
static uint64_t sure(uint64_t n) { return blood_cdylib_last_trap() ? ~0ull : n; }
Code code = {
    [] { return sure(vein_open()); },
    [](uint64_t app, const uint8_t *events, uint64_t length) { return sure(vein_send(app, events, size_t(length))); },
    [](uint64_t app, uint8_t *out, uint64_t length) { return sure(vein_take(app, out, size_t(length))); },
    [] { return uint64_t(0); },
    [](uint64_t, const uint8_t *said, uint64_t length) {
        const uint64_t n = sure(vein_send(0, said, size_t(length)));
        if (n == ~0ull && !blood_cdylib_last_trap()) die("`c.work` needs a `vein_send` that calls `vein.send_working` with the same `Job`");
        if (n == ~0ull) endTrapped();
        return n;
    },
    false,
};
static void apply(Reader r);
static void round() {
    std::string batch = std::exchange(events, {});
    const double t0 = now();
    uint64_t n = code.send(blood, reinterpret_cast<const uint8_t *>(batch.data()), batch.size());
    if (n == ~0ull) endTrapped();
    if (n > operations.size()) operations.resize(size_t(n) * 2);
    auto *bytes = reinterpret_cast<uint8_t *>(operations.data());
    if (n) n = code.take(blood, bytes, operations.size());
    if (n == ~0ull) endTrapped();
    const double t1 = now();
    if (n) apply({bytes, bytes + n});
    if (hooks().round) hooks().round(batch, uint64_t((t1 - t0) * 1e6), uint64_t((now() - t1) * 1e6), n);
}
static void pump() {
    if (pumping) return;
    pumping = true;
    while (!events.empty()) round();
    pumping = false;
    if (hooks().settled) hooks().settled();
}
void event(uint32_t kind, uint32_t slot, float a, float b, std::string_view body) {
    if (!open_ || quitting() || (slot >= OWN && kind != EV_REPLY)) return;
    if (going && slot && slot == going->slot && kind != EV_REPLY && kind != EV_ENV) return;
    Bytes e;
    auto header = [&](uint32_t kind, uint32_t slot, float a, float b, size_t length) { e.u32(kind); e.u32(slot); e.f32(a); e.f32(b); e.u32(uint32_t(length)); };
    if (events.empty()) { // a batch begins with the time: it says when its events came, and draws nothing
        const uint64_t ms = nowMs();
        header(EV_ENV, 1, 0, 0, 12);
        e.u32(uint32_t(ms)); e.u32(uint32_t(ms >> 32)); e.u32(uint32_t(zoneMinutes()));
    }
    header(kind, slot, a, b, body.size());
    e.b.append(body);
    while (e.b.size() % 4) e.b.push_back(0);
    events += e.b;
    if (pumping) return;
    if (drawing()) { post(pump); return; }
    pump();
}
void emit(uint32_t slot, uint32_t code, float b, std::string_view body) { event(EV_CUSTOM, slot, float(code), b, body); }
void reply(uint32_t request, int32_t status, std::string_view body) { if (request) event(EV_REPLY, request, float(status), 0, body); }

static std::string lastPlace;
void environmentChanged() {
    if (!open_) return;
    std::string now = environment();
    // The time in it is another each time.
    std::string place = now.substr(0, 32) + now.substr(40);
    if (place == lastPlace) return;
    lastPlace = place;
    event(EV_ENV, 0, 0, 0, now);
}
void startLoop() {
    blood = code.open();
    if (blood == ~0ull) endTrapped();
    open_ = true;
    std::string where = environment();
    lastPlace = where.substr(0, 32) + where.substr(40);
    event(EV_START, developing() ? 1 : 0, 0, 0, where);
    if (std::string path = variable("VEIN_SCRIPT"); !path.empty()) startScript(path);
}

// ---- Operations

static float place(Reader &r) { float f = r.f32(); return std::isfinite(f) ? f : 0; }
static std::vector<std::string> texts(Reader &r) {
    std::vector<std::string> all;
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) all.emplace_back(r.str());
    return all;
}
/// A file of `c.save`, by the last part of its name.
static std::wstring stored(std::string_view name) {
    size_t cut = name.find_last_of("/\\");
    return dataFolder() + L"\\" + wide(cut == name.npos ? name : name.substr(cut + 1));
}
static void change(uint32_t op, Reader &r) {
    const uint32_t slot = r.u32();
    Node *n = at(slot);
    switch (op) {
        case 1: { uint32_t kind = r.u32(); create(slot, kind, r.u32()); return; }
        case 2: remove(slot); return;
        case 3: { uint32_t count = r.u32(); order(slot, r, count); return; }
        case 4: { bool moves = r.flag(); float x = place(r), y = place(r), w = place(r), h = place(r); if (n) n->setFrame({x, y, w, h}, moves); return; }
        case 5: {
            VeinPaint p{};
            if (r.at + sizeof p <= r.end) memcpy(&p, r.at, sizeof p);
            r.at += sizeof p;
            if (n) n->setPaint(p);
            return;
        }
        case 6: {
            VeinText t{};
            t.size = r.f32(); t.weight = r.u32(); t.mono = r.u32(); t.fg = r.color(); t.align = r.u32(); t.lines = r.u32();
            auto text = r.str(), data = r.data();
            t.text = text.data() ? text.data() : ""; t.textLen = uint32_t(text.size());
            t.data = reinterpret_cast<const uint8_t *>(data.data()); t.dataLen = uint32_t(data.size());
            t.slot = slot;
            if (n && hooks().changing) hooks().changing(*n, &t);
            if (n) n->setText(t);
            return;
        }
        case 7: { uint32_t value = r.u32(); bool off = r.flag(); if (n) n->setValue(value, off); return; }
        case 8: { float w = place(r), h = place(r); if (n) n->setContent({w, h}); return; }
        case 9: { uint32_t id = r.u32(); facet(slot, id, blob(r)); return; }
        case 10: facet(slot, r.u32(), {}); return;
        case 11: { uint32_t parent = r.u32(); auto name = r.str(); native(slot, parent, name, blob(r)); return; }
        case 12: { Reader args = blob(r); if (n) n->args(args); return; }
        case 13: { auto name = r.str(); listen(slot, name, blob(r)); return; }
    }
    die("Blood asked for operation %u, which there is not", op);
}
static void ask(uint32_t op, Reader &r) {
    switch (op) {
        case 20: {
            uint32_t request = r.u32();
            auto args = texts(r);
            auto input = r.data();
            if (hooks().exec) hooks().exec(request, args, input); else { notYet("running a program"); reply(request, 127); }
            return;
        }
        case 21: {
            uint32_t request = r.u32();
            post([request, path = stored(r.str())] { auto d = sys::readFile(path); reply(request, d ? 0 : 1, d ? *d : std::string()); });
            return;
        }
        case 22: {
            auto name = r.str();
            auto path = stored(name);
            sys::makeFolder(dataFolder());
            if (!sys::writeFile(path, r.data())) log("could not save %.*s: %s", int(name.size()), name.data(), sys::failureNow().words.c_str());
            return;
        }
        case 23: { uint32_t request = r.u32(), ms = r.u32(); after(ms, [=] { reply(request, 0); }); return; }
        case 24: r.u32(); return; // a haptic
        case 25: {
            uint32_t request = r.u32();
            post([=] { if (hooks().pickFolder) hooks().pickFolder(request); else { notYet("picking a folder"); reply(request, 127); } });
            return;
        }
        case 26: { auto text = r.str(); if (hooks().copy) hooks().copy(text); else notYet("copying"); return; }
        case 27: openOutside(wide(r.str())); return;
        case 28: {
            uint32_t slot = r.u32();
            r.u32();
            post([ref = Ref(at(slot))] { if (Node *n = ref.get()) if (Window *w = n->window()) w->focus(n); });
            return;
        }
        case 29: { uint32_t slot = r.u32(); reveal(at(slot), place(r)); return; }
        case 30: setTitle(r.str()); return;
        case 31: { uint32_t slot = r.u32(); float y = place(r); if (Node *n = at(slot); isScroll(n)) scrollTo(n, {scrolled(n).at.x, y}, true); return; }
        case 32: { auto paths = texts(r); if (hooks().watch) hooks().watch(paths); else if (!paths.empty()) notYet("watching folders"); return; }
        case 33: { auto name = wide(r.str()); _wputenv_s(name.c_str(), wide(r.str()).c_str()); return; }
        case 40: {
            uint32_t request = r.u32();
            std::string name(r.str());
            Reader args = blob(r);
            auto f = registry().calls.find(name);
            if (f != registry().calls.end()) f->second(request, args);
            else { notYet("service " + name); reply(request, 127, "no service named " + name); }
            return;
        }
    }
    die("Blood asked for operation %u, which there is not", op);
}
static void apply(Reader r) {
    applying = true;
    if (hooks().coming) hooks().coming({reinterpret_cast<const char *>(r.at), size_t(r.end - r.at)});
    while (r.at < r.end) { uint32_t op = r.u32(); if (op < 14) change(op, r); else ask(op, r); }
    scrollCommitted();
    while (!committed.empty()) for (auto &fn : std::exchange(committed, {})) fn();
    windowsCommitted();
    extentsCommitted();
    focusCommitted();
    applying = false;
    repick();
}
}
