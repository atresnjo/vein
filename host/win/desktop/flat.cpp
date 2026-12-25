// The C++ side of blood.h.
#include "blood.h"
#include "desktop.h"
#include "../picture/picture.h"
#include "../overlay/menu.h"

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

// status
static std::vector<menu::Item> entries(const uint8_t *at, uint64_t n, void (*chosen)(IUnknown *, uint32_t), IUnknown *data) {
    Reader r{n ? at : nullptr, n ? at + n : nullptr};
    Com<IUnknown> held(data);
    return menu::read(r, [chosen, held](int k) { chosen(held.Get(), uint32_t(k)); });
}
extern "C" bool VeinMenuShow(const uint8_t *at, uint64_t n, const RECT *anchor, uint32_t side, bool byKey, void (*chosen)(IUnknown *, uint32_t),
                             void (*closed)(IUnknown *), IUnknown *data) {
    auto all = entries(at, n, chosen, data);
    if (all.empty()) return false;
    menu::Where where;
    where.anchor = *anchor;
    where.side = side;
    where.byKey = byKey;
    Com<IUnknown> held(data);
    where.closed = [closed, held] { closed(held.Get()); };
    menu::open(std::move(all), std::move(where));
    return true;
}
extern "C" void VeinMenuChange(const uint8_t *at, uint64_t n, void (*chosen)(IUnknown *, uint32_t), IUnknown *data) { menu::change(entries(at, n, chosen, data)); }
extern "C" void VeinMenuClose() { menu::close(); }
extern "C" RECT VeinMenuAtPointer() { return menu::anchorAtPointer(); }
extern "C" void VeinDrawSymbol(Draw *d, const char *name, uint64_t n, const Rect *box, float size, uint32_t weight, const D2D1_COLOR_F *ink, bool mirrored) {
    pics::drawSymbol(*d, {name, n}, *box, size, weight, *ink, mirrored);
}

// registry
extern "C" bool VeinPackaged() { return desk::packaged(); }

}
