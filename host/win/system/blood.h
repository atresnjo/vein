// What Blood uses of system.h.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// `f` off the UI thread, after the file work that came before.
void VeinDisk(void (*f)(uint64_t data), uint64_t data);

// desktop
/// The window nobody sees, which hears what Windows tells every window and what is sent to this app: `sys::ear`.
HWND VeinEar();
/// `f` hears `message` when it reaches the ear, as with `sys::onMessage`. When it answers true, `*result` is the answer.
void VeinOnEar(uint32_t message, bool (*f)(WPARAM wp, LPARAM lp, LRESULT *result));
/// A message for the ear that no other file has: `sys::ownMessage`.
uint32_t VeinOwnMessage();
/// Waits for the file work that was asked for: `sys::disk().finish()`.
void VeinDiskFinish();

// settings_win.blood
/// Makes the queue of file work, so that the app waits for it at its end before what others keep then.
void VeinDiskReady();
/// `sys::aside`: on a thread of Windows' pool that may wait long, with COM there.
void VeinAside(void (*f)(uint64_t data), uint64_t data);
}

// dialogs: dialogs_panel.blood
/// Who hears the color panel or the font panel: a color, 0xAARRGGBB, or a family and a size, and that the user closed it.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10091") PanelCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE color(uint32_t argb) = 0;
    virtual void STDMETHODCALLTYPE font(const char *family, uint64_t length, float size) = 0;
    virtual void STDMETHODCALLTYPE closed() = 0;
};
}
