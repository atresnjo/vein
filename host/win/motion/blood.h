// What the Blood of motion/ uses of what is still C++ here: the state of a node (`Moves` of moves.h) that a drive moves,
// and what C++ elsewhere gives `onDragged`.
#pragma once
#include "../blood.h"

namespace vein {

/// What C++ reads of a drive of drive.blood: copies, told after each change.
struct DriveHeld { uint32_t source, mask; bool mirrored, dragging; double at, base; };
/// A `Way` of motion.h.
struct DriveWay { uint32_t what, kind; double a, b, c, d, secs, delay; };

/// What a drive of drive.blood asks of the `Moves` it belongs to. `Drive` of moves.h answers it.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10a01") DriveCalls : public IUnknown {
    virtual Node *STDMETHODCALLTYPE node() = 0;
    /// The node's own motion; `what` is 0 when it has none.
    virtual void STDMETHODCALLTYPE way(DriveWay *out) = 0;
    /// Its node leaves: it stays where it is.
    virtual bool STDMETHODCALLTYPE deaf() = 0;
    virtual void STDMETHODCALLTYPE holds(const DriveHeld *now) = 0;
    /// A clock with passes begins.
    virtual void STDMETHODCALLTYPE timed() = 0;
    /// What the node shows now fades, for it goes elsewhere at once with Reduce Motion.
    virtual void STDMETHODCALLTYPE dissolve() = 0;
    /// It sets off to `rested`, or is there already.
    virtual void STDMETHODCALLTYPE went(double rested) = 0;
    /// A finger took hold of it.
    virtual void STDMETHODCALLTYPE caught() = 0;
    virtual void STDMETHODCALLTYPE wake() = 0;
    /// The node is put where it is at `ms` of `now()`.
    virtual void STDMETHODCALLTYPE step(double ms, bool reduced) = 0;
};

/// Who follows a drag (`motion::onDragged`): how far the pointer is from where the drag began, then `released`.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10a02") DraggedCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE dragged(float by, bool released) = 0;
};

extern "C" {
/// `n` is the scroll view with this id (facet 413). When it goes, `VeinDriveLookAgain` is called.
void VeinScrollCall(Node *n, uint64_t id);
/// Its id, 0 for none.
uint64_t VeinScrollId(const Node *n);
/// `motion::shownAt`.
bool VeinShownAt(const Node *n, plain::Point inWindow);
}
}
