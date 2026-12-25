// The C++ side of blood.h.
#include "blood.h"
#include "../picture/picture.h"

namespace vein {

// icon: decoding a picture is C++ of picture/ (pics::decoded) for now.
extern "C" plain::Reader VeinPixelsOfBytes(const uint8_t *file, uint64_t n, uint32_t longest) {
    std::string why = "the picture cannot be read";
    const auto p = pics::decoded({reinterpret_cast<const char *>(file), n}, longest, &why);
    Bytes b;
    if (!p || !p->bits) { b.u32(0); b.u32(0); b.str(why); return lend(std::string(b.b)); }
    b.u32(p->w);
    b.u32(p->h);
    std::string all(b.b);
    all.append(reinterpret_cast<const char *>(p->bits.get()), p->size());
    return lend(std::move(all));
}

}
