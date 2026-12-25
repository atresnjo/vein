// The conversation with the app's Blood is loop.blood. This is what it asks of the C++ in blood.h, and host.h's functions that it
// has, a line each. A `std::function` of C++ goes to it as a function and its data.
#include "blood.h"
#include "core.h"

namespace vein {

// ---- What loop.blood has, for the C++

void onFacet(uint32_t id, FacetFn fn) {
    VeinOnFacetHeld(id, [](uint32_t slot, Node *n, plain::Reader r, void *f) { (*static_cast<FacetFn *>(f))(slot, n, r); }, new FacetFn(std::move(fn)));
}
void onKind(uint32_t kind, MakeFn make) {
    VeinOnKindHeld(kind, [](uint32_t slot, uint32_t parent, void *f) { return (*static_cast<MakeFn *>(f))(slot, parent); }, new MakeFn(std::move(make)));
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
}
