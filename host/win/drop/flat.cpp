// The C++ side of drop.blood: nodes of other parts that take what is dropped. It goes when the last of them is Blood.
#include "blood.h"
#include "drag.h"
#include "../controls/flyout.h"
#include "../overlay/menu.h"

namespace vein::drag {

struct Taker : Extra { Takes how; };

/// What a drag carries.
class Carried final : public board::Held {
public:
    explicit Carried(IDataObject *d) : data(d) {}
    using Held::has;
    bool has(UINT format) override { FORMATETC f = as(format); return data->QueryGetData(&f) == S_OK; }
    std::optional<std::string> bytes(UINT format) override {
        FORMATETC f = as(format);
        STGMEDIUM m{};
        if (FAILED(data->GetData(&f, &m))) return std::nullopt;
        auto b = m.tymed == TYMED_HGLOBAL ? board::bytesOf(m.hGlobal) : std::nullopt;
        ReleaseStgMedium(&m);
        return b;
    }
    std::vector<UINT> formats() override {
        std::vector<UINT> all;
        Com<IEnumFORMATETC> each;
        FORMATETC f;
        if (FAILED(data->EnumFormatEtc(DATADIR_GET, &each)) || !each) return all;
        while (each->Next(1, &f, nullptr) == S_OK) { all.push_back(f.cfFormat); CoTaskMemFree(f.ptd); }
        return all;
    }
private:
    IDataObject *data;
    static FORMATETC as(UINT format) { return {CLIPFORMAT(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }
};

void takes(Node *n, Takes how) { if (n) { n->ensure<Taker>().how = std::move(how); watch(n); } }
void takesNot(Node *n) { if (n) n->drop<Taker>(); }

extern "C" bool VeinTakes(Node *n) { return n->get<Taker>(); }
extern "C" uint32_t VeinTakerOver(Node *n, IDataObject *what, plain::Point at, uint32_t allowed, uint32_t mods) {
    Carried c(what);
    // A copy, as what it does may take it from the node.
    auto over = n->get<Taker>()->how.over;
    return over ? over(*n, {at, c, allowed, mods, carrying()}) : uint32_t(NONE);
}
extern "C" uint32_t VeinTakerDropped(Node *n, IDataObject *what, plain::Point at, uint32_t allowed, uint32_t mods) {
    Carried c(what);
    auto dropped = n->get<Taker>()->how.dropped;
    return dropped ? dropped(*n, {at, c, allowed, mods, carrying()}) : uint32_t(NONE);
}
extern "C" void VeinTakerLeft(Node *n) { if (auto left = n->get<Taker>()->how.left) left(*n); }

extern "C" bool VeinDragMayBegin(Window *w, POINT at) { return !standsIn() && !menu::isOpen() && !controls::flyout::closedBy(*w, at); }
extern "C" void VeinDragPressed(Window *w, plain::Point p) { pressed(*w, p); }
extern "C" bool VeinDragStepped(Window *w, plain::Point p) { return stepped(*w, p); }
extern "C" void VeinDragLetGo() { letGo(); }
}
