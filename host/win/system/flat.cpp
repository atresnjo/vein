// The C++ side of blood.h.
#include "blood.h"
#include "system.h"
#include "settings.h"
#include "dialogs.h"
#include "http.h"
#include "network.h"

namespace vein {
extern "C" bool VeinMakeFolder(const char *path, uint64_t n) { return sys::makeFolder(wide({path, n})); }
extern "C" plain::Reader VeinFileOf(const char *path, uint64_t n) { return lend(narrow(sys::fileOf({path, n}))); }
extern "C" plain::Reader VeinUniqueName() { return lend(narrow(sys::uniqueName())); }

// Shared by the files that moved
extern "C" plain::Reader VeinFailureWords(uint32_t error) { return lend(sys::failure(error).words); }
extern "C" plain::Reader VeinReadFile(const char *path, uint64_t n, bool *there) {
    auto all = sys::readFile(wide({path, n}));
    *there = all.has_value();
    return lend(all.value_or(""));
}
extern "C" plain::Reader VeinRealPath(const char *path, uint64_t n) { return lend(narrow(sys::realPath(wide({path, n})))); }
extern "C" bool VeinWriteFile(const char *path, uint64_t n, const char *bytes, uint64_t size) { return sys::writeFile(wide({path, n}), {bytes, size}); }
extern "C" void VeinDisk(void (*f)(uint64_t), uint64_t data) { sys::disk().run([=] { f(data); }); }

// desktop
extern "C" HWND VeinEar() { return sys::ear(); }
extern "C" void VeinOnEar(uint32_t message, bool (*f)(WPARAM, LPARAM, LRESULT *)) {
    sys::onMessage(message, [f](WPARAM a, LPARAM b) -> std::optional<LRESULT> { LRESULT r = 0; if (f(a, b, &r)) return r; return std::nullopt; });
}
extern "C" uint32_t VeinOwnMessage() { return sys::ownMessage(); }

// settings.blood
extern "C" void VeinDiskReady() { sys::disk(); }
extern "C" bool VeinMoveOver(const char *from, uint64_t n, const char *to, uint64_t m) { return sys::moveOver(wide({from, n}), wide({to, m})); }
static sys::Queue &vault() { static auto &q = *new sys::Queue; return q; }
extern "C" void VeinVault(void (*f)(uint64_t), uint64_t data) { vault().run([=] { f(data); }); }
extern "C" void VeinVaultReady() { vault(); }
extern "C" void VeinAside(void (*f)(uint64_t), uint64_t data) { sys::aside([=] { f(data); }); }

// files
extern "C" plain::Reader VeinRealPathOf(HANDLE open) { return lend(narrow(sys::realPath(open))); }
extern "C" uint32_t VeinPlaceFile(const char *from, uint64_t n, const char *to, uint64_t m, bool copy) { return sys::placeFile(wide({from, n}), wide({to, m}), copy); }

// dialogs
extern "C" void VeinShareSheet(HWND over, const char *text, uint64_t textLength, const char *link, uint64_t linkLength, const char *title, uint64_t titleLength,
                          const char *files, uint64_t filesLength, void (*end)(int32_t, const char *, uint64_t, IUnknown *), IUnknown *data) {
    sys::Sharing s{{text, textLength}, {link, linkLength}, {title, titleLength}, {}};
    Reader r{reinterpret_cast<const uint8_t *>(files), reinterpret_cast<const uint8_t *>(files) + filesLength};
    for (auto &f : sys::takeList(r)) s.files.push_back(wide(f));
    Com<IUnknown> held(data);
    sys::share(over, std::move(s), [end, held](int32_t status, const std::string &words) { end(status, words.data(), words.size(), held.Get()); });
}

// network: socket.blood, http.blood
extern "C" bool VeinOffline() { return sys::offline(); }
}
