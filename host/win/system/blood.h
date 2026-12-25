// What the Blood of system declares in C: who hears the color and font panels.
#pragma once
#include "../blood.h"

namespace vein {
// dialogs: dialogs_panel.blood
/// Who hears the color panel or the font panel: a color, 0xAARRGGBB, or a family and a size, and that the user closed it.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10091") PanelCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE color(uint32_t argb) = 0;
    virtual void STDMETHODCALLTYPE font(const char *family, uint64_t length, float size) = 0;
    virtual void STDMETHODCALLTYPE closed() = 0;
};
}
