// What the Blood of system declares in C: the ear, and who hears the color and font panels; flat.cpp has the one line of C++.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
// The ear is common.blood's; the Blood of other parts reaches it so.
/// The window nobody sees, which hears what Windows tells every window and what is sent to this app. On the UI thread.
HWND VeinEar();
/// `f` hears `message` when it reaches the ear. When it answers true, `*result` is the answer. On the UI thread.
void VeinOnEar(uint32_t message, bool (*f)(WPARAM wp, LPARAM lp, LRESULT *result));
/// Calls one of `VeinOnEar`'s: flat.cpp, until no Blood hears the ear in C's way and all use `on_ear` of common.blood.
bool VeinEarCall(uint64_t f, WPARAM wp, LPARAM lp, LRESULT *result);
}

// dialogs: dialogs_panel.blood
/// Who hears the color panel or the font panel: a color, 0xAARRGGBB, or a family and a size, and that the user closed it.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10091") PanelCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE color(uint32_t argb) = 0;
    virtual void STDMETHODCALLTYPE font(const char *family, uint64_t length, float size) = 0;
    virtual void STDMETHODCALLTYPE closed() = 0;
};
}
