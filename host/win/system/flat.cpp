// The C++ side of blood.h.
#include "blood.h"
#include "system.h"
#include "http.h"
#include <map>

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
extern "C" uint32_t VeinMoveOver(const char *from, uint64_t n, const char *to, uint64_t m) { return sys::moveOver(wide({from, n}), wide({to, m})) ? 0 : GetLastError(); }

// updates
static auto &fetches() { static auto &all = *new std::map<uint64_t, std::shared_ptr<sys::Fetch>>; return all; }
static plain::Reader readerOf(const std::string &s) { return {reinterpret_cast<const uint8_t *>(s.data()), reinterpret_cast<const uint8_t *>(s.data() + s.size())}; }
extern "C" uint64_t VeinFetch(const char *url, uint64_t n, const uint8_t *headers, uint64_t size, uint32_t patience, bool whole, void (*heard)(uint32_t, plain::Reader, uint64_t, uint64_t, IUnknown *), IUnknown *data, plain::Reader *why) {
    const auto to = sys::address({url, n});
    if (!to || !(to->secure || to->host == "localhost" || to->host == "127.0.0.1")) { *why = lend("not an https address"); return 0; }
    static uint64_t last;
    const uint64_t id = ++last;
    sys::Ask ask;
    ask.to = *to;
    ask.patience = patience;
    ask.follow = false;
    ask.whole = whole;
    ask.plain = !whole;
    Reader h{headers, headers + size};
    ask.headers = sys::takePairs(h);
    auto tell = [heard, data = Com<IUnknown>(data)](uint32_t what, const std::string &with, uint64_t got = 0, uint64_t all = 0) { heard(what, readerOf(with), got, all, data.Get()); };
    auto head = [](const sys::Answer &a) { Bytes b; b.u32(a.status); b.str(a.header("Location")); return b; };
    sys::Fetch::Ear ear;
    if (!whole) {
        ear.head = [=] { if (const auto f = fetches().find(id); f != fetches().end()) tell(FETCH_HEAD, head(f->second->answer()).b); };
        ear.part = [=](const std::string &bytes, uint64_t got, uint64_t all) { tell(FETCH_PART, bytes, got, all); };
    }
    ear.end = [=](const sys::Failure *wrong) {
        const auto me = fetches().extract(id);
        if (wrong || !me) { tell(FETCH_FAILED, wrong ? wrong->words : std::string()); return; }
        Bytes b = head(me.mapped()->answer());
        b.str(whole ? me.mapped()->body() : std::string());
        tell(FETCH_END, b.b);
    };
    sys::Failure failed;
    auto f = sys::fetch(std::move(ask), std::move(ear), failed);
    if (!f) { *why = lend(failed.words); return 0; }
    fetches()[id] = std::move(f);
    return id;
}
extern "C" void VeinFetchDrop(uint64_t fetch) { if (const auto f = fetches().extract(fetch)) f.mapped()->drop(); }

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
