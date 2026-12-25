// The C++ side of blood.h.
#include "blood.h"
#include "system.h"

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
extern "C" bool VeinWriteFile(const char *path, uint64_t n, const char *bytes, uint64_t size) { return sys::writeFile(wide({path, n}), {bytes, size}); }
extern "C" void VeinDisk(void (*f)(uint64_t), uint64_t data) { sys::disk().run([=] { f(data); }); }

// network: cookies.blood
static plain::Reader lendSome(const std::optional<std::string> &s) { return s ? lend(*s) : plain::Reader{}; }
static std::string_view bytesOf(const uint8_t *b, uint64_t n) { return {reinterpret_cast<const char *>(b), n}; }
extern "C" plain::Reader VeinSealed(const uint8_t *b, uint64_t size) { return lendSome(sys::sealed(bytesOf(b, size))); }
extern "C" plain::Reader VeinUnsealed(const uint8_t *b, uint64_t size) { return lendSome(sys::unsealed(bytesOf(b, size))); }

// notices: notices_win.blood
extern "C" plain::Reader VeinKeptPairs(const char *file, uint64_t n) {
    Bytes b;
    const sys::Pairs all = sys::keptPairs(wide({file, n}).c_str());
    b.u32(uint32_t(all.size()));
    for (auto &[name, value] : all) { b.str(name); b.str(value); }
    return lend(b.b);
}
extern "C" void VeinKeepPairs(const char *file, uint64_t n, const uint8_t *pairs, uint64_t size) {
    Reader r{pairs, pairs + size};
    sys::keepPairs(wide({file, n}).c_str(), sys::takePairs(r));
}

// desktop
extern "C" HWND VeinEar() { return sys::ear(); }
extern "C" void VeinOnEar(uint32_t message, bool (*f)(WPARAM, LPARAM, LRESULT *)) {
    sys::onMessage(message, [f](WPARAM a, LPARAM b) -> std::optional<LRESULT> { LRESULT r = 0; if (f(a, b, &r)) return r; return std::nullopt; });
}
extern "C" uint32_t VeinOwnMessage() { return sys::ownMessage(); }
}
