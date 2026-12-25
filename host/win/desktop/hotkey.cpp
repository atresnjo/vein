// Adapted from other work and changed; see THIRD_PARTY.md.
// Shortcuts that work in every app.
#include "desktop.h"
#pragma comment(lib, "user32.lib")

namespace vein::desk {

namespace {
enum { ON_HOTKEY = 3303 };
constexpr float PRESSED = 0, RELEASED = 1, TAKEN = 2;

struct Hot { uint32_t slot = 0; UINT vk = 0; Timer held = 0; };
std::map<int, Hot> &hots() { static auto &all = *new std::map<int, Hot>; return all; }

/// Windows tells of the press alone: the key is watched until it is up.
void pressed(int id) {
    auto it = hots().find(id);
    if (it == hots().end() || it->second.held) return;
    Hot &h = it->second;
    h.held = every(20, [id] {
        auto it = hots().find(id);
        if (it == hots().end() || GetAsyncKeyState(int(it->second.vk)) & 0x8000) return;
        cancel(std::exchange(it->second.held, 0));
        emit(it->second.slot, ON_HOTKEY, RELEASED);
    });
    emit(h.slot, ON_HOTKEY, PRESSED);
}
Stop listen(uint32_t slot, Reader r) {
    static int last = 0;
    if (scripted()) return nullptr;
    const Key k = keyFor(r.str());
    const UINT mods = (k.mods & M_CTRL ? MOD_CONTROL : 0) | (k.mods & M_SHIFT ? MOD_SHIFT : 0) | (k.mods & M_ALT ? MOD_ALT : 0) | (k.mods & M_WIN ? MOD_WIN : 0);
    // Without a modifier it would take a key away from all other apps; those of the top row are nobody's text.
    const bool fine = k.vk && (mods & ~UINT(MOD_SHIFT) || (k.vk >= VK_F1 && k.vk <= VK_F24));
    do last = last % 0xBFFF + 1; while (hots().count(last));
    const int id = last;
    if (!fine || !RegisterHotKey(sys::ear(), id, mods | MOD_NOREPEAT, k.vk)) { emit(slot, ON_HOTKEY, TAKEN); return nullptr; }
    hots()[id] = {slot, k.vk};
    return [id] {
        UnregisterHotKey(sys::ear(), id);
        auto it = hots().find(id);
        if (it == hots().end()) return;
        cancel(it->second.held);
        hots().erase(it);
    };
}
}

VEIN_LOAD {
    onSource("hotkey", listen);
    sys::onMessage(WM_HOTKEY, [](WPARAM id, LPARAM) -> std::optional<LRESULT> { pressed(int(id)); return 0; });
}
}
