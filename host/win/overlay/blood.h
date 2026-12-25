// What menus ask of who opens them.
#pragma once
#include "../blood.h"

namespace vein {

/// Who opened a menu, which holds this until it is closed.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10201") MenuCalls : public IUnknown {
    /// The user chose the item that has `Run.Call` with this number. It comes after `closed`.
    virtual void STDMETHODCALLTYPE chose(uint32_t number) = 0;
    /// The menu is gone, with a choice or without. It comes too when nothing opened.
    virtual void STDMETHODCALLTYPE closed() = 0;
};
}
