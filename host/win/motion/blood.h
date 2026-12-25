// What the Blood of motion/ uses of what is still C++ here, and what C++ elsewhere gives `onDragged`.
#pragma once
#include "../blood.h"

namespace vein {

/// Who follows a drag (`motion::onDragged`): how far the pointer is from where the drag began, then `released`.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10a02") DraggedCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE dragged(float by, bool released) = 0;
};

extern "C" {
/// `n` is the scroll view with this id (facet 413). When it goes, `VeinDriveLookAgain` is called.
void VeinScrollCall(Node *n, uint64_t id);
/// Its id, 0 for none.
uint64_t VeinScrollId(const Node *n);
/// Whether the decoration of that key takes part in drawing its node: around all the others, as a picture of the whole node takes
/// the place of all they draw.
void VeinMotionDraws(Node *n, uint64_t key, bool on);
/// Whether this is drawn for the first of the sheets of the window that the node is in.
bool VeinMotionFirstSheet(const Draw *d, const Node *n);
/// Whether the node comes and goes through a shader now, and so without its presence.
bool VeinMotionPasses(Node *n);
}
}
