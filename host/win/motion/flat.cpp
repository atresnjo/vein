// The C++ side of blood.h, and of motion.h for C++.
#include "motion.h"
#include "blood.h"
#include <algorithm>

extern "C" {
uint64_t VeinDragFollow(vein::Node *n, bool across, vein::DraggedCalls *fn);
void VeinDragStop(uint64_t follower);
void VeinDriveLookAgain();
}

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
auto &throughShaders() { static auto &fn = *new std::function<bool(Node &)>; return fn; }
}

extern "C" {
void VeinScrollCall(Node *n, uint64_t id) { n->ensure<Called>().id = id; }
uint64_t VeinScrollId(const Node *n) { const Called *c = n->get<Called>(); return c ? c->id : 0; }
void VeinMotionDraws(Node *n, uint64_t key, bool on) {
    for (auto &e : n->extras) if (uint64_t(e.first) == key) {
        auto &all = n->decors;
        const auto it = std::find(all.begin(), all.end(), dynamic_cast<Decor *>(e.second.get()));
        if (on == (it != all.end())) return;
        if (!on) { n->undecorate(e.second.get()); return; }
        n->decorate(e.second.get());
        std::rotate(all.begin(), all.end() - 1, all.end());
        return;
    }
}
bool VeinMotionFirstSheet(const Draw *d, const Node *n) { return d->sheet < 0 || d->sheet == n->last.from; }
bool VeinMotionPasses(Node *n) { return throughShaders() && throughShaders()(*n); }
}

namespace motion {
void onPasses(std::function<bool(Node &)> fn) { throughShaders() = std::move(fn); }
Stop onDragged(Node &n, bool across, std::function<void(float by, bool released)> fn) {
    Com<Follows> f;
    f.Attach(new Follows(std::move(fn)));
    const uint64_t id = VeinDragFollow(&n, across, f.Get());
    return [id] { VeinDragStop(id); };
}
}
}
