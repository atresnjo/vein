// The C++ side of blood.h.
#include "blood.h"
#include "../system/system.h"
#include "../picture/picture.h"

namespace vein {

// icon: decoding stays in picture/decode.cpp for now.
extern "C" plain::Reader VeinPixelsOfFile(const char *path, uint64_t n, uint32_t longest) {
    std::string why = "there is no such file";
    const auto bytes = sys::readFile(wide({path, n}));
    const auto p = bytes ? pics::decoded(*bytes, longest, &why) : nullptr;
    Bytes b;
    if (!p || !p->bits) { b.u32(0); b.u32(0); b.str(why); return lend(std::string(b.b)); }
    b.u32(p->w);
    b.u32(p->h);
    std::string all(b.b);
    all.append(reinterpret_cast<const char *>(p->bits.get()), p->size());
    return lend(std::move(all));
}

}
