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

// network: socket.blood
extern "C" bool VeinOffline() { return sys::offline(); }
static std::optional<sys::Address> addressOf(const char *url, uint64_t n, const char *plain, uint64_t p, const char *secure, uint64_t s) { return sys::address({url, n}, {plain, p}, {secure, s}); }
static sys::Pairs pairsOf(const uint8_t *b, uint64_t size) { Reader r{b, b + size}; return sys::takePairs(r); }
static plain::Reader lendPairs(const sys::Pairs &all) {
    Bytes b;
    b.u32(uint32_t(all.size()));
    for (auto &[name, value] : all) { b.str(name); b.str(value); }
    return lend(std::move(b.b));
}
extern "C" plain::Reader VeinAddress(const char *url, uint64_t n, const char *plain, uint64_t p, const char *secure, uint64_t s) {
    const auto a = addressOf(url, n, plain, p, secure, s);
    if (!a) return {};
    Bytes b;
    b.str(a->scheme); b.str(a->user); b.str(a->host); b.str(a->path); b.str(a->fragment); b.u32(a->port); b.u32(a->secure);
    return lend(std::move(b.b));
}
extern "C" HINTERNET VeinWebSession() { return sys::webSession(); }
extern "C" HINTERNET VeinNewSession() { return sys::newSession(); }
extern "C" uint32_t VeinOpenRequest(const char *url, uint64_t n, const char *plain, uint64_t p, const char *secure, uint64_t s, const char *verb, uint64_t v,
                                    HINTERNET session, HINTERNET *connection, HINTERNET *request) {
    *connection = *request = nullptr;
    const auto a = addressOf(url, n, plain, p, secure, s);
    return a ? sys::openRequest(*a, {verb, v}, *connection, *request, session) : ERROR_WINHTTP_INVALID_URL;
}
extern "C" plain::Reader VeinTidyHeaders(const uint8_t *b, uint64_t size, const char *url, uint64_t n, const char *plain, uint64_t p, const char *secure, uint64_t s) {
    const auto a = addressOf(url, n, plain, p, secure, s);
    return lendPairs(a ? sys::tidyHeaders(pairsOf(b, size), *a) : sys::Pairs());
}
extern "C" uint32_t VeinAddHeaders(HINTERNET request, const uint8_t *b, uint64_t size) { return sys::addHeaders(request, pairsOf(b, size)); }
extern "C" uint32_t VeinStatusOf(HINTERNET request) { return sys::statusOf(request); }
static auto &fetches() { static auto &all = *new std::map<uint64_t, std::shared_ptr<sys::Fetch>>; return all; }
extern "C" plain::Reader VeinFetch(const char *url, uint64_t n, const uint8_t *headers, uint64_t size, uint32_t patience, bool plain, FetchCalls *ear, uint64_t *made) {
    static uint64_t last = 0;
    *made = 0;
    sys::Ask ask;
    sys::Failure why{sys::FAILED, "not a web address: " + std::string(url, n)};
    if (auto a = sys::address({url, n})) ask.to = *a; else { Bytes b; b.u32(uint32_t(why.outcome)); b.str(why.words); return lend(std::move(b.b)); }
    ask.headers = pairsOf(headers, size);
    ask.patience = patience;
    ask.plain = plain;
    const Com<FetchCalls> to(ear);
    auto self = std::make_shared<std::weak_ptr<sys::Fetch>>();
    sys::Fetch::Ear e;
    e.head = [to, self] {
        auto f = self->lock();
        if (!f) return;
        const auto kind = f->answer().header("Content-Type");
        to->head(f->answer().status, kind.data(), kind.size());
    };
    e.part = [to](const std::string &bytes, uint64_t, uint64_t) { to->part(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size()); };
    e.end = [to](const sys::Failure *f) { to->end(f != nullptr, f ? uint32_t(f->outcome) : 0, f ? f->words.data() : "", f ? f->words.size() : 0); };
    auto f = sys::fetch(std::move(ask), std::move(e), why);
    if (!f) { Bytes b; b.u32(uint32_t(why.outcome)); b.str(why.words); return lend(std::move(b.b)); }
    *self = f;
    fetches()[*made = ++last] = f;
    return {};
}
extern "C" void VeinFetchDrop(uint64_t fetch) {
    const auto i = fetches().find(fetch);
    if (i == fetches().end()) return;
    const auto f = i->second;
    fetches().erase(i);
    f->drop();
}
}
