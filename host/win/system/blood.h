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
bool VeinWriteFile(const char *path, uint64_t length, const char *bytes, uint64_t size);
/// `f` off the UI thread, after the file work that came before.
void VeinDisk(void (*f)(uint64_t data), uint64_t data);
/// Moves a file over what is there, and tries again while something else has it open. The error, or 0.
uint32_t VeinMoveOver(const char *from, uint64_t fromLength, const char *to, uint64_t toLength);

// http_win.blood, for the C++ that uses http.h
enum { FETCH_HEAD, FETCH_SENT, FETCH_PART, FETCH_END, FETCH_FAILED };
/// What the fetch `id` of `sys::fetch` tells, as an `Event` of http_win.blood; at FETCH_HEAD, `with` is the status, the address and the
/// headers.
void VeinWebTold(uint64_t id, uint32_t what, plain::Reader with, uint64_t done, uint64_t all);

// network: cookies.blood
/// Encrypted for this user of this computer, and open again; none when that fails.
plain::Reader VeinSealed(const uint8_t *bytes, uint64_t size);
plain::Reader VeinUnsealed(const uint8_t *bytes, uint64_t size);

// notices: notices_win.blood
/// The pairs of a kept file: how many, then each name and value.
plain::Reader VeinKeptPairs(const char *file, uint64_t length);
void VeinKeepPairs(const char *file, uint64_t length, const uint8_t *pairs, uint64_t size);

// dialogs: dialogs.blood, dialogs_panel.blood, dialogs_look.blood
/// Where an open file or folder really is, with links followed.
plain::Reader VeinRealPathOf(HANDLE open);
/// Where a path really is, with links followed; the path itself when there is nothing.
plain::Reader VeinRealPath(const char *path, uint64_t length);
/// `sys::placeFile`: moves or copies a file or a folder, in place of what is there. What went wrong, or 0.
uint32_t VeinPlaceFile(const char *from, uint64_t fromLength, const char *to, uint64_t toLength, bool copy);

// desktop
/// The window nobody sees, which hears what Windows tells every window and what is sent to this app: `sys::ear`.
HWND VeinEar();
/// `f` hears `message` when it reaches the ear, as with `sys::onMessage`. When it answers true, `*result` is the answer.
void VeinOnEar(uint32_t message, bool (*f)(WPARAM wp, LPARAM lp, LRESULT *result));
/// A message for the ear that no other file has: `sys::ownMessage`.
uint32_t VeinOwnMessage();
/// Events that wait for a view to listen, the one that launched the app among them: `sys::onMail` and `sys::mail`.
void VeinOnMail(const char *name, uint64_t length);
void VeinMail(const char *name, uint64_t length, const uint8_t *body, uint64_t size);
/// Waits for the file work that was asked for: `sys::disk().finish()`.
void VeinDiskFinish();
}

// dialogs: dialogs_panel.blood
/// Who hears the color panel or the font panel, for the C++ of dialogs.h: a color, 0xAARRGGBB, or a family and a size, and that
/// the user closed it.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10091") PanelCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE color(uint32_t argb) = 0;
    virtual void STDMETHODCALLTYPE font(const char *family, uint64_t length, float size) = 0;
    virtual void STDMETHODCALLTYPE closed() = 0;
};
}
