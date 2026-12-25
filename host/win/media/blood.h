// What the media files in Blood use of system/ and access/ for as long as those are C++.
#pragma once
#include "../blood.h"

namespace vein {

/// What a media view has beside `NodeCalls` when "media.do" reaches it by its key. It answers `request`, once.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10031") DoerCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE act(Node *n, uint32_t op, plain::Reader args, uint32_t request) = 0;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// `access::nameOf`.
plain::Reader VeinNameOf(Node *n);

/// `sys::realPath`: a path without links in it; the same one when there is no such file.
plain::Reader VeinMediaRealPath(const char *path, uint64_t length);
/// `sys::moveOver`.
bool VeinMediaMoveOver(const char *from, uint64_t length, const char *to, uint64_t size);
}
#pragma clang diagnostic pop
}
