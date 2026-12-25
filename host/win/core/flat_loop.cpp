// The conversation with the app's Blood is loop.blood. This is what it asks of the C++ in blood.h, and host.h's functions that it
// has, a line each. A `std::function` of C++ goes to it as a function and its data.
#include "blood.h"
#include "core.h"

namespace vein {

// ---- What loop.blood has, for the C++

static auto &loads() { static auto &all = *new std::vector<void (*)()>; return all; }
Loader::Loader(void (*f)()) { loads().push_back(f); }

void onFacet(uint32_t id, FacetFn fn) {
    VeinOnFacetHeld(id, [](uint32_t slot, Node *n, plain::Reader r, void *f) { (*static_cast<FacetFn *>(f))(slot, n, r); }, new FacetFn(std::move(fn)));
}
void onKind(uint32_t kind, MakeFn make) {
    VeinOnKindHeld(kind, [](uint32_t slot, uint32_t parent, void *f) { return (*static_cast<MakeFn *>(f))(slot, parent); }, new MakeFn(std::move(make)));
}
void onNative(std::string_view name, std::function<Node *()> make, SizeFn size) {
    struct Both { std::function<Node *()> make; SizeFn size; };
    const bool sized = bool(size);
    VeinOnNativeHeld(name.data(), name.size(), [](void *f) { return static_cast<Both *>(f)->make(); },
                     sized ? [](plain::Reader r, float w, void *f) { return plain::of(static_cast<Both *>(f)->size(r, w)); } : nullptr, new Both{std::move(make), std::move(size)});
}
void onVerb(std::string_view name, std::function<void(const std::vector<std::string> &)> fn) {
    VeinOnVerbHeld(name.data(), name.size(), [](plain::Reader words, void *f) {
        Reader r = words;
        std::vector<std::string> all;
        for (uint32_t n = r.u32(); n && r.at < r.end; n--) all.emplace_back(r.str());
        (*static_cast<std::function<void(const std::vector<std::string> &)> *>(f))(all);
    }, new std::function<void(const std::vector<std::string> &)>(std::move(fn)));
}
void onCall(std::string_view name, CallFn fn) {
    VeinOnCallHeld(name.data(), name.size(), [](uint32_t request, plain::Reader r, void *f) { (*static_cast<CallFn *>(f))(request, r); }, new CallFn(std::move(fn)));
}

namespace {
/// A function that Blood keeps until it ran, or for as long as a source runs.
struct Held final : IUnknown {
    explicit Held(std::function<void()> f) : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override { *o = iid == __uuidof(IUnknown) ? this : nullptr; if (*o) AddRef(); return *o ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
    const std::function<void()> fn;
    ULONG count = 1; // on the UI thread alone
    static void run(IUnknown *it) { static_cast<Held *>(it)->fn(); }
};
Com<IUnknown> held(std::function<void()> f) { Com<IUnknown> it; it.Attach(new Held(std::move(f))); return it; }
}
void onSource(std::string_view name, SourceFn fn) {
    VeinOnSourceHeld(name.data(), name.size(), [](uint32_t slot, plain::Reader r, void *f) -> IUnknown * {
        Stop stop = (*static_cast<SourceFn *>(f))(slot, r);
        return stop ? new Held(std::move(stop)) : nullptr;
    }, Held::run, new SourceFn(std::move(fn)));
}
void afterCommit(std::function<void()> fn) { VeinAfterCommit(Held::run, held(std::move(fn)).Get()); }
void whenIdle(std::function<void()> fn) { VeinWhenIdle(Held::run, held(std::move(fn)).Get()); }

bool tell(std::string_view service, std::string_view args) { return VeinTell(service.data(), service.size(), reinterpret_cast<const uint8_t *>(args.data()), args.size()); }
void reply(uint32_t request, int32_t status, std::string_view body) { VeinReply(request, status, reinterpret_cast<const uint8_t *>(body.data()), body.size()); }
void emit(uint32_t slot, uint32_t code, float b, std::string_view body) { VeinEmit(slot, code, b, reinterpret_cast<const uint8_t *>(body.data()), body.size()); }
void event(uint32_t kind, uint32_t slot, float a, float b, std::string_view body) { VeinEvent(kind, slot, a, b, reinterpret_cast<const uint8_t *>(body.data()), body.size()); }
bool busy() { return VeinBusy(); }
void environmentChanged() { VeinEnvironmentChanged(); }

Node *at(uint32_t slot) { return VeinAt(slot); }
Node *Ref::get() const { return id ? VeinRef(slot, id) : nullptr; }
bool Node::live() const { return VeinNodeLive(this); }
void putIn(Node *n, Node *to) { VeinPutIn(n, to); }
void putAway(Node *n) { VeinPutAway(n); }

// ---- What a node has of C++'s own, for as long as `Node` is a class of it

bool Node::leaves() { return parent && hooks().leaves && hooks().leaves(*this); }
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
}

using namespace vein;

extern "C" {
void VeinLoads() { for (auto f : loads()) f(); }
Node *VeinNodeNew() { return new Node; }
void VeinNodeDelete(Node *n) { delete n; }
void VeinNodePutChild(Node *n, uint32_t at, Node *child) { n->children.insert(n->children.begin() + at, child); }
void VeinNodeTakeChild(Node *n, Node *child) { auto &all = n->children; all.erase(std::remove(all.begin(), all.end(), child), all.end()); }
void VeinNodeSetChildren(Node *n, const uint64_t *all, uint64_t count) { auto *first = reinterpret_cast<Node *const *>(all); n->children.assign(first, first + count); }
void VeinExtrasGone(Node *n) { for (size_t i = 0; i < n->extras.size(); i++) n->extras[i].second->gone(*n); }
void VeinWinLeft(Window *w, Node *n) { Win *one = static_cast<Win *>(w); one->painter.left(*n); one->wake(); }
plain::Reader VeinEnvironment() { return lend(environment()); }
void VeinSetTitle(const char *title, uint64_t length) { setTitle({title, size_t(length)}); }
void VeinWindowsCommitted() { windowsCommitted(); }
}
