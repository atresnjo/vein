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

// updates, until http.cpp is Blood
/// What the `heard` of VeinFetch is told. FETCH_HEAD: `with` is the status and the text of the header Location, and more comes.
/// FETCH_PART: `with` is bytes of the body, `got` how many came until now and `all` how many the server said, 0 when it did not.
/// FETCH_END: the status, Location, and with `whole` the body as data. FETCH_FAILED: the words of the failure. Nothing after these two.
enum { FETCH_HEAD, FETCH_PART, FETCH_END, FETCH_FAILED };
/// Gets a file by https, or from this computer: of any other address it answers 0. Redirects are not followed. `headers` is as
/// `takePairs` reads them, `patience` how many milliseconds the server may be silent. With `whole` the body comes at the end alone,
/// without it in parts and not compressed. Begins at once and tells `heard` on the UI thread, never from in here. What comes back
/// is for VeinFetchDrop, or 0 with the reason in `why`, which is lent.
uint64_t VeinFetch(const char *url, uint64_t length, const uint8_t *headers, uint64_t size, uint32_t patience, bool whole, void (*heard)(uint32_t what, plain::Reader with, uint64_t got, uint64_t all, IUnknown *data), IUnknown *data, plain::Reader *why);
/// Ends it without another word. One that ended already is none.
void VeinFetchDrop(uint64_t fetch);

// network: cookies.blood
/// Encrypted for this user of this computer, and open again; none when that fails.
plain::Reader VeinSealed(const uint8_t *bytes, uint64_t size);
plain::Reader VeinUnsealed(const uint8_t *bytes, uint64_t size);

// notices: notices_win.blood
/// The pairs of a kept file: how many, then each name and value.
plain::Reader VeinKeptPairs(const char *file, uint64_t length);
void VeinKeepPairs(const char *file, uint64_t length, const uint8_t *pairs, uint64_t size);

// desktop
/// The window nobody sees, which hears what Windows tells every window and what is sent to this app: `sys::ear`.
HWND VeinEar();
/// `f` hears `message` when it reaches the ear, as with `sys::onMessage`. When it answers true, `*result` is the answer.
void VeinOnEar(uint32_t message, bool (*f)(WPARAM wp, LPARAM lp, LRESULT *result));
/// A message for the ear that no other file has: `sys::ownMessage`.
uint32_t VeinOwnMessage();
}
}
