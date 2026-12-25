// The C++ side of blood.h.
#include "blood.h"
#include "../access/access.h"
#include "../overlay/words.h"
#include "../system/system.h"

namespace vein {
extern "C" plain::Reader VeinNameOf(Node *n) { return lend(access::nameOf(n)); }
// As host/win/media/use/video_screen.blood has them.
static_assert(words::FullScreen == 29 && words::Close == 30);
extern "C" plain::Reader VeinMediaRealPath(const char *path, uint64_t n) { return lend(narrow(sys::realPath(wide({path, n})))); }
extern "C" bool VeinMediaMoveOver(const char *from, uint64_t n, const char *to, uint64_t size) { return sys::moveOver(wide({from, n}), wide({to, size})); }
extern "C" IDataObject *VeinMediaCarried(board::Held *what) {
    board::Clip all;
    all.files = what->files();
    all.text = what->text().value_or("");
    all.html = what->html().value_or("");
    Com<IDataObject> to;
    if (FAILED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&to)))) return nullptr;
    for (const auto &[format, bytes] : board::written(all)) {
        FORMATETC f{CLIPFORMAT(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM m{};
        m.tymed = TYMED_HGLOBAL;
        m.hGlobal = board::memory(bytes);
        if (m.hGlobal && FAILED(to->SetData(&f, &m, TRUE))) GlobalFree(m.hGlobal);
    }
    return to.Detach();
}
}
