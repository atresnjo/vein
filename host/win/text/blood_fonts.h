// What the Blood of spell.blood and fonts.blood uses of the C++.
#pragma once
#include "../blood.h"

namespace vein {

/// Hears what Windows' spell checker found in a text, on the UI thread: `spans` are pairs of where a misspelled word begins and
/// how long it is, in UTF-16, `count` units in all; good during the call. text/spell.h makes one for each text.
MIDL_INTERFACE("d661c59f-5459-4b60-8ee2-64e0acc328cb") SpellCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE found(const uint32_t *spans, uint64_t count) = 0;
};
}
