// What media views in Blood are for media.blood. Both sides are Blood; it stands here because tools/windows/bind makes the
// interfaces of the host's own out of its headers.
#pragma once
#include "../blood.h"

namespace vein {

/// What a media view has beside `NodeCalls` when "media.do" reaches it by its key. It answers `request`, once.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10031") DoerCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE act(Node *n, uint32_t op, plain::Reader args, uint32_t request) = 0;
};
}
