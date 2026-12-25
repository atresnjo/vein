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
}
}
