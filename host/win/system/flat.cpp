// The C++ side of blood.h.
#include "blood.h"
#include "system.h"
#include "http.h"
#include "dialogs.h"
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
    return lend(all ? std::move(*all) : std::string());
}
extern "C" bool VeinWriteFile(const char *path, uint64_t n, const char *bytes, uint64_t size) { return sys::writeFile(wide({path, n}), {bytes, size}); }
extern "C" void VeinDisk(void (*f)(uint64_t), uint64_t data) { sys::disk().run([=] { f(data); }); }
extern "C" uint32_t VeinMoveOver(const char *from, uint64_t n, const char *to, uint64_t m) { return sys::moveOver(wide({from, n}), wide({to, m})) ? 0 : GetLastError(); }

// http.h: http_win.blood
namespace sys {
static Reader readerOf(const std::string &s) { return {reinterpret_cast<const uint8_t *>(s.data()), reinterpret_cast<const uint8_t *>(s.data() + s.size())}; }
static std::optional<Address> addressOf(bool is, const std::string &parts) {
    if (!is) return std::nullopt;
    Reader r = readerOf(parts);
    Address a;
    a.scheme = r.str(); a.user = r.str(); a.host = r.str(); a.path = r.str(); a.fragment = r.str();
    a.port = uint16_t(r.u32());
    a.secure = r.flag();
    return a;
}
std::optional<Address> address(std::string_view url, std::string_view plain, std::string_view secure) {
    std::string parts;
    return addressOf(VeinWebAddress(url.data(), url.size(), plain.data(), plain.size(), secure.data(), secure.size(), out(parts)), parts);
}
std::optional<Address> Address::to(std::string_view link) const {
    const std::string here = whole();
    std::string parts;
    return addressOf(VeinWebLink(here.data(), here.size(), link.data(), link.size(), out(parts)), parts);
}
std::string Address::whole() const {
    std::string s = scheme + "://";
    if (!user.empty()) s += user + "@";
    s += host;
    if (port != (secure ? 443 : 80)) s += ":" + std::to_string(port);
    s += path;
    if (!fragment.empty()) s += "#" + fragment;
    return s;
}
std::string_view Answer::header(std::string_view name) const {
    for (auto &h : headers) if (same(h.first, name)) return h.second;
    return {};
}
static void put(Bytes &b, const Pairs &all) {
    b.u32(uint32_t(all.size()));
    for (auto &[name, value] : all) { b.str(name); b.str(value); }
}
static const uint8_t *at(const Bytes &b) { return reinterpret_cast<const uint8_t *>(b.b.data()); }
DWORD addHeaders(HINTERNET request, const Pairs &headers) { Bytes b; put(b, headers); return VeinWebAddHeaders(request, at(b), b.b.size()); }
Pairs tidyHeaders(const Pairs &headers, const Address &to) {
    Bytes b;
    put(b, headers);
    std::string all;
    VeinWebTidy(at(b), b.b.size(), to.user.data(), to.user.size(), out(all));
    Reader r = readerOf(all);
    return takePairs(r);
}
Pairs withCookies(const Pairs &headers, const Address &to) {
    Bytes b;
    put(b, headers);
    std::string all;
    VeinWithCookies(at(b), b.b.size(), to.host.data(), to.host.size(), to.path.data(), to.path.size(), to.secure, out(all));
    Reader r = readerOf(all);
    return takePairs(r);
}

/// Those on their way. The main thread's.
static auto &fetches() { static auto &all = *new std::map<uint64_t, std::shared_ptr<Fetch>>; return all; }
std::shared_ptr<Fetch> fetch(Ask ask, Fetch::Ear ear, Failure &why) {
    static uint64_t last;
    Bytes b;
    b.str(ask.to.whole()); b.u32(ask.patience); b.u32(ask.follow); b.u32(ask.plain);
    put(b, ask.headers);
    auto f = std::make_shared<Fetch>();
    f->id = ++last;
    f->ear = std::move(ear);
    f->code.Attach(VeinWebFetch(at(b), b.b.size(), f->id, &why.outcome, out(why.words)));
    if (!f->code) return nullptr;
    fetches()[f->id] = f;
    return f;
}
void Fetch::drop() {
    const auto me = fetches().extract(id); // which may be the last to hold it
    ear = {};
    if (code) VeinWebDrop(code.Get());
}
}
extern "C" void VeinWebTold(uint64_t id, uint32_t what, plain::Reader with, uint64_t done, uint64_t all) {
    const auto it = sys::fetches().find(id);
    if (it == sys::fetches().end()) return;
    const auto f = it->second;
    Reader r = with;
    if (what == FETCH_HEAD) {
        f->all.status = r.u32();
        f->all.url = r.str();
        f->all.headers = sys::takePairs(r);
        if (const auto to = f->ear.head) to();
    } else if (what == FETCH_PART) {
        if (const auto to = f->ear.part) to({reinterpret_cast<const char *>(with.at), size_t(with.end - with.at)}, done, all);
    } else if (what == FETCH_END || what == FETCH_FAILED) {
        sys::fetches().erase(it);
        const auto to = std::move(f->ear.end);
        f->ear = {};
        const sys::Failure why{int32_t(done), std::string(reinterpret_cast<const char *>(with.at), size_t(with.end - with.at))};
        if (to) to(what == FETCH_END ? nullptr : &why);
    }
}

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

// dialogs: dialogs.blood, dialogs_panel.blood, dialogs_look.blood
extern "C" plain::Reader VeinRealPathOf(HANDLE open) { return lend(narrow(sys::realPath(open))); }
extern "C" plain::Reader VeinRealPath(const char *path, uint64_t n) { return lend(narrow(sys::realPath(wide({path, n})))); }
extern "C" uint32_t VeinPlaceFile(const char *from, uint64_t n, const char *to, uint64_t m, bool copy) { return sys::placeFile(wide({from, n}), wide({to, m}), copy); }

// desktop
extern "C" HWND VeinEar() { return sys::ear(); }
extern "C" void VeinOnEar(uint32_t message, bool (*f)(WPARAM, LPARAM, LRESULT *)) {
    sys::onMessage(message, [f](WPARAM a, LPARAM b) -> std::optional<LRESULT> { LRESULT r = 0; if (f(a, b, &r)) return r; return std::nullopt; });
}
extern "C" uint32_t VeinOwnMessage() { return sys::ownMessage(); }
extern "C" void VeinOnMail(const char *name, uint64_t n) {
    static auto &names = *new std::deque<std::string>; // `onMail` keeps the name
    sys::onMail(names.emplace_back(name, n).c_str());
}
extern "C" void VeinMail(const char *name, uint64_t n, const uint8_t *body, uint64_t size) { sys::mail(std::string(name, n).c_str(), std::string(reinterpret_cast<const char *>(body), size)); }
extern "C" void VeinDiskFinish() { sys::disk().finish(); }
}
