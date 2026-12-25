// The C++ side of blood.h.
#include "blood.h"
#include "system.h"

namespace vein {
extern "C" void VeinDisk(void (*f)(uint64_t), uint64_t data) { sys::disk().run([=] { f(data); }); }

// desktop
extern "C" HWND VeinEar() { return sys::ear(); }
extern "C" void VeinOnEar(uint32_t message, bool (*f)(WPARAM, LPARAM, LRESULT *)) {
    sys::onMessage(message, [f](WPARAM a, LPARAM b) -> std::optional<LRESULT> { LRESULT r = 0; if (f(a, b, &r)) return r; return std::nullopt; });
}
extern "C" uint32_t VeinOwnMessage() { return sys::ownMessage(); }
extern "C" void VeinDiskFinish() { sys::disk().finish(); }

// settings_win.blood
extern "C" void VeinDiskReady() { sys::disk(); }
extern "C" void VeinAside(void (*f)(uint64_t), uint64_t data) { sys::aside([=] { f(data); }); }
}
