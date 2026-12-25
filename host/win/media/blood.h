// What the media files in Blood use of system/, access/ and drop/ for as long as those are C++.
#pragma once
#include "../blood.h"
#include "../drop/clipboard.h"

namespace vein {

/// The method of `media::Doer`, for a node made in Blood: an object with `NodeCalls` that has this too. It answers `request`, once.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10031") DoerCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE act(Node *n, uint32_t op, plain::Reader args, uint32_t request) = 0;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// `sys::readFile`. Any thread.
plain::Reader VeinMediaRead(const char *path, uint64_t length, bool *there);
/// `sys::writeFile`. Any thread.
bool VeinMediaWrite(const char *path, uint64_t length, const uint8_t *bytes, uint64_t size);
/// `sys::disk().run`.
void VeinMediaDisk(void (*f)(uint64_t data), uint64_t data);
/// Gets a web address whole. `end` comes once, on the main thread and never from within this call: the status and the bytes, or
/// -1 and the words for why there are none.
uint64_t VeinMediaFetch(const char *address, uint64_t length, const char *accept, uint64_t size, void (*end)(int32_t status, plain::Reader body, IUnknown *data), IUnknown *data);
/// Nothing comes any more.
void VeinMediaDrop(uint64_t fetch);
/// `access::nameOf`.
plain::Reader VeinNameOf(Node *n);

/// `sys::realPath`: a path without links in it; the same one when there is no such file.
plain::Reader VeinMediaRealPath(const char *path, uint64_t length);
/// `sys::moveOver`.
bool VeinMediaMoveOver(const char *from, uint64_t length, const char *to, uint64_t size);
/// What a drag holds, for a web page: a copy with its files, its text and its HTML, which the caller releases; null when there is
/// no memory for it.
IDataObject *VeinMediaCarried(board::Held *what);
}
#pragma clang diagnostic pop
}
