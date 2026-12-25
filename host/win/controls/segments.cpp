// Several side by side, of which one is chosen: `segmented`, K_SEGMENTS and K_TABS.
#include "segments.h"

namespace vein::controls {

/// K_SEGMENTS and K_TABS: titles a line each, all as wide as each other.
struct OldSegments final : Segments {
    explicit OldSegments(bool tabs) { equal = true; bar = stacked = tabs; }
    void setText(const VeinText &t) override {
        type = {.size = t.size > 0 ? t.size : 14, .weight = t.weight ? t.weight : 400};
        std::vector<std::string> titles;
        const std::string_view all(t.text, t.textLen);
        for (size_t from = 0; from <= all.size();) {
            const size_t end = std::min(all.find('\n', from), all.size());
            titles.emplace_back(all.substr(from, end - from));
            from = end + 1;
        }
        put(titles);
    }
    void setValue(uint32_t value, bool disabled) override { on = value; off = disabled; place(false); redraw(); }
    void tell(int i) override { event(EV_PICK, slot, float(i)); }
};

VEIN_LOAD {
    onNative("segmented", [] { return new Segments; }, Segments::natural);
    onKind(K_SEGMENTS, [](uint32_t, uint32_t) -> Node * { return new OldSegments(false); });
    onKind(K_TABS, [](uint32_t, uint32_t) -> Node * { return new OldSegments(true); });
}
}
