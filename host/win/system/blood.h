// What Blood uses of system.h.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
bool VeinMakeFolder(const char *path, uint64_t length);
/// Where a path of `files.blood` is, as `temp:` and a name.
plain::Reader VeinFileOf(const char *path, uint64_t length);
/// A name nothing else has.
plain::Reader VeinUniqueName();

// Shared by the files that moved: what files.cpp keeps in C++ for now, the words of an error, and the queue of file work.
/// What Windows says of an error, as a failed reply says it.
plain::Reader VeinFailureWords(uint32_t error);
/// All of a file; `there` false when it could not be read.
plain::Reader VeinReadFile(const char *path, uint64_t length, bool *there);
/// Where a file or folder really is, with links followed; `path` itself when there is nothing.
plain::Reader VeinRealPath(const char *path, uint64_t length);
bool VeinWriteFile(const char *path, uint64_t length, const char *bytes, uint64_t size);
/// `f` off the UI thread, after the file work that came before.
void VeinDisk(void (*f)(uint64_t data), uint64_t data);

// desktop
/// The window nobody sees, which hears what Windows tells every window and what is sent to this app: `sys::ear`.
HWND VeinEar();
/// `f` hears `message` when it reaches the ear, as with `sys::onMessage`. When it answers true, `*result` is the answer.
void VeinOnEar(uint32_t message, bool (*f)(WPARAM wp, LPARAM lp, LRESULT *result));
/// A message for the ear that no other file has: `sys::ownMessage`.
uint32_t VeinOwnMessage();

// settings.blood
/// Makes the queue of file work, so that the app waits for it at its end before what others keep then.
void VeinDiskReady();
/// `sys::moveOver`: in the place of what is at `to`, tried again while something else has it for a moment.
bool VeinMoveOver(const char *from, uint64_t fromLength, const char *to, uint64_t toLength);
/// `f` in the queue of the secrets, one after the other; the app waits for it at its end. `VeinVaultReady` makes the queue,
/// on the UI thread, before another thread uses it.
void VeinVault(void (*f)(uint64_t data), uint64_t data);
void VeinVaultReady();
/// `sys::aside`: on a thread of Windows' pool that may wait long, with COM there.
void VeinAside(void (*f)(uint64_t data), uint64_t data);

// files
/// Where an open file or folder really is, with links followed.
plain::Reader VeinRealPathOf(HANDLE open);
/// Moves or copies a file or a folder, in place of what is there. What went wrong, or 0.
uint32_t VeinPlaceFile(const char *from, uint64_t length, const char *to, uint64_t toLength, bool copy);

// dialogs
/// `sys::share` of dialogs_share.cpp. `files` is a list of whole paths; `end` hears an outcome and its words, with `data`, which
/// is held until then.
void VeinShareSheet(HWND over, const char *text, uint64_t textLength, const char *link, uint64_t linkLength, const char *title, uint64_t titleLength,
               const char *files, uint64_t filesLength, void (*end)(int32_t status, const char *words, uint64_t length, IUnknown *data), IUnknown *data);

// dialogs_alert: the alert with a field stays C++ in dialogs_alert.cpp until Blood can hand Windows a DLGTEMPLATE with what follows it.
/// Shows it on this thread, which has a COM apartment. `buttons` is a list; `cancel` the one Escape presses, -1 for none. What was
/// typed comes back, the button pressed (-1 for none) and the box in `button` and `checked`.
plain::Reader VeinAlertTyped(HWND over, const char *title, uint64_t titleLength, const char *about, uint64_t aboutLength, const char *buttons,
                             uint64_t buttonsLength, uint32_t tone, uint32_t flags, int32_t cancel, const char *text, uint64_t textLength,
                             const char *hint, uint64_t hintLength, const char *check, uint64_t checkLength, int32_t *button, bool *checked);
}

/// A dialog that waits for its turn: `show` runs on a thread of its own with a COM apartment, with the window it opens over or NULL.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10092") ShowCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE show(HWND over) = 0;
};

/// Who hears the color panel or the font panel: a color, 0xAARRGGBB, or a family and a size, and that the user closed it.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10091") PanelCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE color(uint32_t argb) = 0;
    virtual void STDMETHODCALLTYPE font(const char *family, uint64_t length, float size) = 0;
    virtual void STDMETHODCALLTYPE closed() = 0;
};
}
