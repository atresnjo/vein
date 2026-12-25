// What menus, overlays and sheets in Blood have of the parts that are C++ still, and what they ask of who opens them.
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

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

// ---- Menus

/// One line of text that is set, for the caller to release, and what it takes. The unit at `mark` is underlined, -1 for none.
IUnknown *VeinOverLine(const char *text, uint64_t length, float size, uint32_t weight, float width, int mark, plain::Size *takes);
void VeinOverLineDraw(IUnknown *line, Draw *d, plain::Point at, uint32_t argb);
/// The window that says what the app is. It comes back when the user closed it, and all else goes on meanwhile. Its struct is a packed
/// one, which Blood cannot have.
void VeinOverAbout(HWND over, const char *title, uint64_t titleLength, const char *name, uint64_t nameLength, const char *version, uint64_t versionLength);
/// The files opened last, a list; opens one of them; forgets them.
plain::Reader VeinOverRecentFiles();
void VeinOverOpened(const char *path, uint64_t length);
void VeinOverForgetRecentFiles();

// ---- Overlays and sheets

/// Puts `n` right below `above`, which is in the same node.
void VeinOverPutBelow(Node *n, Node *above);
/// Has the exit of what is in `n` run, and releases `n` after it. False when there is none.
bool VeinOverLeaves(Node *n);
/// How long that still takes, in milliseconds.
double VeinOverExitLeft(Node *n);
/// Told how much of the backdrop of the overlay that `n` is in should show.
void VeinOverOnBackdrop(void (*f)(Node *n, float share));

}
#pragma clang diagnostic pop
}
