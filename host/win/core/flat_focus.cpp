// The focus, keys and shortcuts are focus.blood and keys.blood. This is what they use in blood.h, and the functions of host.h
// that the C++ calls, a line each.
#include "blood.h"
#include "core.h"

namespace vein {
extern "C" {
// Exports of keys.blood that only C++ calls. Those that Blood calls too are in ../blood.h.
void VeinShortcutsSaid(OutText *out);
// As ../blood.h has it, in words that tools/windows/exports.pl reads.
Key const *VeinKeyFor(const char *chord, uint64_t length);
}
}

using namespace vein;

extern "C" {
void VeinWinSetFocused(Window *w, Node *n) { static_cast<Win *>(w)->focusedNode = Ref(n); }
void VeinWinSetKey(Window *w, bool on) { static_cast<Win *>(w)->key = on; }
Key *VeinKeyNew(uint32_t vk, uint32_t scan, bool down, bool repeat, uint32_t mods, const char *chord, uint64_t length) {
    return new Key{vk, scan, down, repeat, mods, std::string(chord, length)};
}
void VeinKeyFree(Key *k) { delete k; }
plain::Reader VeinShortcuts() { std::string said; VeinShortcutsSaid(out(said)); return lend(std::move(said)); }
}

namespace vein {
bool Key::is(std::string_view c) const { return VeinKeyIs(this, c.data(), c.size()); }
Key keyFor(std::string_view chord) { return *VeinKeyFor(chord.data(), chord.size()); }
std::vector<Shortcut> shortcuts() {
    Reader r = VeinShortcuts();
    std::vector<Shortcut> all(r.u32());
    for (Shortcut &s : all) {
        s.slot = r.u32();
        s.menu = r.str();
        s.title = r.str();
        s.chord = r.str();
        s.off = r.flag();
    }
    return all;
}
bool keyToFocus(Window &w, const Key &k) { return VeinKeyToFocus(&w, &k); }
bool keyTo(Window &w, UINT vk, UINT scan, bool down, bool repeat) { return VeinKeyTo(&w, vk, scan, down, repeat); }
bool chordToFocus(Window &w, std::string_view chord) { return VeinChordToFocus(&w, chord.data(), chord.size()); }
void focusNext(Node *from, bool forward) { VeinFocusNext(from, forward); }
bool canFocus(Node &n) { return VeinCanFocus(&n); }
}
