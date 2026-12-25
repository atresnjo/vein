// The C++ side of blood.h.
#include "blood.h"
#include "desktop.h"
#include "../picture/picture.h"

namespace vein {

// icon
static plain::Reader pixels(const pics::PixelsRef &p, const std::string &why = {}) {
    Bytes b;
    if (!p || !p->bits) { b.u32(0); b.u32(0); b.str(why); return lend(std::string(b.b)); }
    b.u32(p->w);
    b.u32(p->h);
    std::string all(b.b);
    all.append(reinterpret_cast<const char *>(p->bits.get()), p->size());
    return lend(std::move(all));
}
extern "C" plain::Reader VeinPixelsDrawn(int32_t side, void (*draw)(Draw *, IUnknown *), IUnknown *data) {
    return pixels(side > 0 ? pics::drawn({float(side), float(side)}, 1, [&](Draw &d) { draw(&d, data); }) : nullptr);
}
extern "C" plain::Reader VeinPixelsOfFile(const char *path, uint64_t n, uint32_t longest) {
    std::string why = "there is no such file";
    const auto bytes = sys::readFile(wide({path, n}));
    const auto p = bytes ? pics::decoded(*bytes, longest, &why) : nullptr;
    return pixels(p, why);
}

// notices
extern "C" void VeinToFront() { desk::toFront(); }
extern "C" bool VeinShows() { return desk::shows(); }
extern "C" void VeinOpenedAgain() { desk::openedAgain(); }
// registry, updates and the installation
extern "C" bool VeinPackaged() { return desk::packaged(); }
extern "C" bool VeinStartNext() { return desk::startNext(); }

}
