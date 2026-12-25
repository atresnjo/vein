// The C++ side of blood.h.
#include "blood.h"
#include "system.h"
#include "dialogs.h"

namespace vein {
extern "C" bool VeinMakeFolder(const char *path, uint64_t n) { return sys::makeFolder(wide({path, n})); }
extern "C" plain::Reader VeinFileOf(const char *path, uint64_t n) { return lend(narrow(sys::fileOf({path, n}))); }
extern "C" plain::Reader VeinUniqueName() { return lend(narrow(sys::uniqueName())); }

// Shared by the files that moved
extern "C" plain::Reader VeinFailureWords(uint32_t error) { return lend(sys::failure(error).words); }
extern "C" plain::Reader VeinReadFile(const char *path, uint64_t n, bool *there) {
    auto all = sys::readFile(wide({path, n}));
    *there = all.has_value();
    return lend(all ? std::move(*all) : std::string());
}
extern "C" bool VeinWriteFile(const char *path, uint64_t n, const char *bytes, uint64_t size) { return sys::writeFile(wide({path, n}), {bytes, size}); }
extern "C" void VeinDisk(void (*f)(uint64_t), uint64_t data) { sys::disk().run([=] { f(data); }); }
extern "C" uint32_t VeinMoveOver(const char *from, uint64_t n, const char *to, uint64_t m) { return sys::moveOver(wide({from, n}), wide({to, m})) ? 0 : GetLastError(); }

// dialogs: dialogs.blood, dialogs_panel.blood, dialogs_look.blood, watch_win.blood
extern "C" plain::Reader VeinRealPathOf(HANDLE open) { return lend(narrow(sys::realPath(open))); }
extern "C" plain::Reader VeinRealPath(const char *path, uint64_t n) { return lend(narrow(sys::realPath(wide({path, n})))); }
extern "C" uint32_t VeinPlaceFile(const char *from, uint64_t n, const char *to, uint64_t m, bool copy) { return sys::placeFile(wide({from, n}), wide({to, m}), copy); }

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
