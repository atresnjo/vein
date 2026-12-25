// What Blood uses of system.h.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {
/// Where a path of `files.blood` is, as `temp:` and a name: `file_of` of files.blood, for the Blood of other parts.
plain::Reader VeinFileOf(const char *path, uint64_t length);
/// A name nothing else has.
plain::Reader VeinUniqueName();

// Shared by the files that moved: the words of an error, and the queue of file work.
/// What Windows says of an error, as a failed reply says it.
plain::Reader VeinFailureWords(uint32_t error);
/// `f` off the UI thread, after the file work that came before.
void VeinDisk(void (*f)(uint64_t data), uint64_t data);

// files.blood has these, for the Blood of other parts that calls them so.
/// A folder and those it lies in; on false `GetLastError` says why.
bool VeinMakeFolder(const char *path, uint64_t length);
/// Beside its place first, so that there is never half a file; on false `GetLastError` says why.
bool VeinWriteFile(const char *path, uint64_t length, const char *bytes, uint64_t size);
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

// dialogs: dialogs.blood
/// `sys::ask`: `show` runs on a thread of its own with a COM apartment, once no other dialog is open. On the UI thread.
void VeinAsk(void (*show)(HWND over, IUnknown *data), IUnknown *data);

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
}
