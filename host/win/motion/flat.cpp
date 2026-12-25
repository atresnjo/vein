// The C++ side of blood.h, what `Drive` of moves.h does for drive.blood, and the drags of motion.h for C++.
#include "moves.h"

namespace vein {
namespace {
/// Of a scroll view: its id.
struct Called : Extra {
    uint64_t id = 0;
    void gone(Node &) override { VeinDriveLookAgain(); }
};
/// What C++ gives `onDragged`.
struct Follows final : DraggedCalls {
    explicit Follows(std::function<void(float, bool)> fn) : fn(std::move(fn)) {}
    std::function<void(float, bool)> fn;
    ULONG count = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) || iid == __uuidof(DraggedCalls) ? this : nullptr;
        if (!*o) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
    void STDMETHODCALLTYPE dragged(float by, bool released) override { fn(by, released); }
};
}

extern "C" {
void VeinScrollCall(Node *n, uint64_t id) { n->ensure<Called>().id = id; }
uint64_t VeinScrollId(const Node *n) { const Called *c = n->get<Called>(); return c ? c->id : 0; }
bool VeinShownAt(const Node *n, plain::Point inWindow) { return motion::shownAt(*n, inWindow); }
}

namespace motion {

Node *Drive::Asked::node() { return d.of->node; }
void Drive::Asked::way(DriveWay *out) { const Way &w = d.of->move; *out = {w.what, w.kind, w.a, w.b, w.c, w.d, w.secs, w.delay}; }
void Drive::Asked::timed() { d.of->went = true; }
void Drive::Asked::dissolve() {
    Moves &m = *d.of;
    m.faded = false;
    m.dissolve();
    m.faded = m.pending;
}
void Drive::Asked::went(double rested) {
    Moves &m = *d.of;
    m.went = m.dragged = true;
    m.rested = rested;
    m.wake();
    m.watch();
}
void Drive::Asked::caught() {
    Moves &m = *d.of;
    m.dragged = false;
    m.stale = true;
    m.watch();
}
void Drive::Asked::wake() { d.of->wake(); }
void Drive::Asked::step(double ms, bool reduced) { d.of->step(ms, reduced); }

Stop onDragged(Node &n, bool across, std::function<void(float by, bool released)> fn) {
    Com<Follows> f;
    f.Attach(new Follows(std::move(fn)));
    const uint64_t id = VeinDragFollow(&n, across, f.Get());
    return [id] { VeinDragStop(id); };
}
void pointer(Window &w, uint32_t phase, Point at, Node *under) { VeinDragPointer(&w, phase, plain::of(at), under); }

}
}
