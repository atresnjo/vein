// Pictures from the web: a queue where what is on the screen goes first, over the app's one session (system/http.h), and
// what is kept on the disk.
#include "inside.h"
#include "../system/http.h"
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace vein::pics {

const size_t MOST_BODY = 512u << 20;
const uint64_t MOST_KEPT = 256u << 20, LARGEST_KEPT = 32u << 20;
const int AT_ONCE = 32, PER_SITE = 6, REDIRECTS = 20;

// ---- Sites

static std::string siteOf(const sys::Address &a) { return a.scheme + "://" + a.host + ":" + std::to_string(a.port); }
std::string siteOf(const std::string &url) { auto a = sys::address(url); return a ? siteOf(*a) : std::string(); }

struct Headers { sys::Pairs all; uint32_t number = 0; };
static struct { std::mutex turn; std::map<std::string, Headers> of; uint32_t last = 0; } headed;
static Headers headersFor(const std::string &site) {
    std::lock_guard l(headed.turn);
    auto it = headed.of.find(site);
    return it == headed.of.end() ? Headers{} : it->second;
}
uint32_t headersOf(const std::string &url) {
    { std::lock_guard l(headed.turn); if (headed.of.empty()) return 0; }
    return headersFor(siteOf(url)).number;
}
bool setHeaders(const std::string &site, sys::Pairs all) {
    std::lock_guard l(headed.turn);
    auto it = headed.of.find(site);
    if (it == headed.of.end() ? all.empty() : it->second.all == all) return false;
    headed.last++;
    if (all.empty()) headed.of.erase(it); else headed.of[site] = {std::move(all), headed.last};
    return true;
}

// ---- On the disk: a file for each address, with what its server said of it before the bytes

struct Kept {
    std::string url, tag, changed; // ETag, Last-Modified
    uint64_t until = 0;            // it is fresh to then, in seconds since 1970
    bool strict = false;           // it is no good without asking, even when the network fails
    std::shared_ptr<const std::string> body;
};
static uint64_t seconds() { FILETIME f; GetSystemTimeAsFileTime(&f); return ((uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10000000; }
static const std::wstring &shelf() { static const auto &path = *new std::wstring(cacheFolder() + L"\\images"); return path; }
static std::wstring placeOf(const std::string &url) {
    uint8_t sum[32] = {};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char *>(url.data())), ULONG(url.size()), sum, sizeof sum);
    std::wstring name = shelf() + L"\\";
    for (int i = 0; i < 20; i++) { name += L"0123456789abcdef"[sum[i] >> 4]; name += L"0123456789abcdef"[sum[i] & 15]; }
    return name;
}
/// Writes, one after the other; the app waits for them when it ends.
static sys::Queue &clerk() { static auto &q = *new sys::Queue; return q; }
const uint32_t MARK = 0x31504956; // "VIP1"

static std::optional<Kept> take(const std::string &url) {
    const std::wstring path = placeOf(url);
    auto all = sys::readFile(path);
    if (!all) return {};
    Reader r{reinterpret_cast<const uint8_t *>(all->data()), reinterpret_cast<const uint8_t *>(all->data() + all->size())};
    if (r.u32() != MARK) return {};
    Kept k;
    k.url = r.str(); k.tag = r.str(); k.changed = r.str();
    k.until = sys::take64(r);
    k.strict = r.flag();
    if (k.url != url || r.at >= r.end) return {};
    k.body = std::make_shared<const std::string>(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at));
    // Its time says when it was used last.
    if (sys::Handle f(CreateFileW(sys::longPath(path).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr)); f && f.get() != INVALID_HANDLE_VALUE) {
        FILETIME t;
        GetSystemTimeAsFileTime(&t);
        SetFileTime(f.get(), nullptr, nullptr, &t);
    }
    return k;
}
struct Lying { std::wstring path; uint64_t size, used; };
static std::vector<Lying> lying() {
    std::vector<Lying> all;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW((shelf() + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return all;
    do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        all.push_back({shelf() + L"\\" + d.cFileName, uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow, uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime});
    while (FindNextFileW(h, &d));
    FindClose(h);
    return all;
}
static void keep(Kept k) {
    clerk().run([k = std::move(k)] {
        Bytes b;
        b.u32(MARK); b.str(k.url); b.str(k.tag); b.str(k.changed); sys::put64(b, k.until); b.u32(k.strict);
        b.b += *k.body;
        if (!sys::makeFolder(shelf()) || !sys::writeFile(placeOf(k.url), b.b)) return;
        // Counted once, then as it grows.
        static uint64_t total;
        static bool known;
        if (!known) { known = true; for (auto &one : lying()) total += one.size; } else total += b.b.size();
        if (total <= MOST_KEPT) return;
        auto all = lying();
        std::sort(all.begin(), all.end(), [](auto &x, auto &y) { return x.used < y.used; });
        total = 0;
        for (auto &one : all) total += one.size;
        for (auto &one : all) { if (total <= MOST_KEPT / 10 * 9) break; if (DeleteFileW(sys::longPath(one.path).c_str())) total -= one.size; }
    });
}
static void drop(const std::string &url) { clerk().run([url] { DeleteFileW(sys::longPath(placeOf(url)).c_str()); }); }
void clearDisk(std::function<void()> done) {
    clerk().run([done = std::move(done)] {
        for (auto &one : lying()) DeleteFileW(sys::longPath(one.path).c_str());
        post(done);
    });
}

// ---- What a server's words mean

static std::optional<uint64_t> number(std::string_view all, std::string_view name) {
    // `max-age=60`, alone or among others
    for (size_t at = 0; at < all.size();) {
        size_t to = std::min(all.find(',', at), all.size());
        std::string_view one = all.substr(at, to - at);
        while (!one.empty() && one[0] == ' ') one.remove_prefix(1);
        if (one.size() > name.size() && one.substr(0, name.size()) == name && one[name.size()] == '=') {
            uint64_t n = 0;
            for (char c : one.substr(name.size() + 1)) { if (c == '"') continue; if (c < '0' || c > '9') break; n = std::min<uint64_t>(n * 10 + uint64_t(c - '0'), 1u << 31); }
            return n;
        }
        at = to + 1;
    }
    return {};
}
static std::optional<uint64_t> date(std::string_view s) {
    SYSTEMTIME t;
    FILETIME f;
    if (s.empty() || !WinHttpTimeToSystemTime(wide(s).c_str(), &t) || !SystemTimeToFileTime(&t, &f)) return {};
    const uint64_t n = uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime;
    return n < 116444736000000000ull ? 0 : (n - 116444736000000000ull) / 10000000;
}
static bool says(const std::string &words, const char *word) { return words.find(word) != std::string::npos; }
static std::string controlOf(const sys::Answer &a) { return sys::lower(a.header("Cache-Control")); }
/// It has to be asked for again before each use, even when the network fails.
static bool isStrict(const sys::Answer &a) { const auto c = controlOf(a); return says(c, "no-cache") || says(c, "must-revalidate"); }
/// To when an answer is as good as a new one.
static uint64_t freshUntil(const sys::Answer &a) {
    const uint64_t now = seconds(), sent = date(a.header("Date")).value_or(now);
    const std::string control = controlOf(a);
    if (says(control, "no-cache")) return 0;
    uint64_t age = 0;
    for (char c : a.header("Age")) if (c >= '0' && c <= '9') age = std::min<uint64_t>(age * 10 + uint64_t(c - '0'), 1u << 31);
    if (auto n = number(control, "max-age")) return *n > age ? now + *n - age : 0;
    if (auto x = a.header("Expires"); !x.empty()) { auto e = date(x); return e && *e > sent ? now + (*e - sent) : 0; }
    // It does not say: a tenth of the time it has been the same, a week at most.
    if (auto c = date(a.header("Last-Modified")); c && sent > *c) return now + std::min<uint64_t>((sent - *c) / 10, 7 * 86400);
    return 0;
}

// ---- The queue. The main thread's

struct Waiting {
    std::string url, site;
    Headers headers;
    bool urgent = false, going = false;
    Fetched got;
    std::shared_ptr<sys::Fetch> call;
    std::string body;
    int hops = 0;
    std::optional<Kept> kept;
};
static std::map<uint64_t, Waiting> &fetches() { static auto &all = *new std::map<uint64_t, Waiting>; return all; }

/// Not what a site gives only to those with its headers, nor what is behind a password.
static bool mayKeep(const Waiting &w) { auto a = sys::address(w.url); return !w.headers.number && a && a->user.empty(); }

static void pump();
static void answered(uint64_t id, std::shared_ptr<const std::string> body, const std::string &error) {
    auto it = fetches().find(id);
    if (it == fetches().end()) return;
    auto got = std::move(it->second.got);
    fetches().erase(it);
    pump();
    got(std::move(body), error);
}
static void go(uint64_t id, const sys::Address &to);
/// `why` is null when the server answered.
static void arrived(uint64_t id, const sys::Failure *why) {
    auto it = fetches().find(id);
    if (it == fetches().end()) return;
    Waiting &w = it->second;
    const auto call = std::move(w.call); // which has the answer
    const sys::Answer none, &a = call && !why ? call->answer() : none;
    const uint32_t s = a.status;
    if (w.headers.number && (s == 301 || s == 302 || s == 303 || s == 307 || s == 308)) {
        const auto from = sys::address(a.url), to = from ? from->to(a.header("Location")) : std::nullopt;
        // From a safe place to an open one: no.
        if (to && ++w.hops <= REDIRECTS && (to->secure || !from->secure)) { w.body.clear(); return go(id, *to); }
    }
    auto kept = std::move(w.kept);
    if (kept && s == 304) {
        kept->until = freshUntil(a);
        kept->strict = isStrict(a);
        if (auto tag = a.header("ETag"); !tag.empty()) kept->tag = tag;
        if (auto changed = a.header("Last-Modified"); !changed.empty()) kept->changed = changed;
        auto body = kept->body;
        keep(std::move(*kept));
        return answered(id, body, {});
    }
    // A kept copy stands in when the network fails, unless the server said it must not.
    if (kept && !kept->strict && (why || s >= 500)) return answered(id, kept->body, {});
    if (why) return answered(id, nullptr, why->words);
    if (s >= 300) return answered(id, nullptr, "HTTP " + std::to_string(s));
    if (w.body.empty()) return answered(id, nullptr, "The response was empty.");
    auto body = std::make_shared<const std::string>(std::move(w.body));
    if (mayKeep(w)) {
        const uint64_t until = freshUntil(a);
        const std::string tag(a.header("ETag")), changed(a.header("Last-Modified")), varies = sys::lower(a.header("Vary"));
        // Kept when it may be, when it is the same for everyone, and when there is a way to use it again.
        if (s == 200 && !says(controlOf(a), "no-store") && !says(varies, "*") && !says(varies, "cookie") && body->size() <= LARGEST_KEPT && (until || !tag.empty() || !changed.empty()))
            keep({w.url, tag, changed, until, isStrict(a), body});
        else if (kept) drop(w.url);
    }
    answered(id, std::move(body), {});
}
/// One request. A redirect of a site with headers is followed here: they belong to the site and go no further.
static void go(uint64_t id, const sys::Address &to) {
    Waiting &w = fetches().at(id);
    sys::Ask ask;
    ask.to = to;
    ask.follow = !w.headers.number;
    if (w.headers.number && siteOf(to) == w.site) ask.headers = w.headers.all;
    if (w.kept && !w.kept->tag.empty()) ask.headers.emplace_back("If-None-Match", w.kept->tag);
    if (w.kept && !w.kept->changed.empty()) ask.headers.emplace_back("If-Modified-Since", w.kept->changed);
    sys::Fetch::Ear ear;
    ear.part = [id](const std::string &bytes, uint64_t got, uint64_t all) {
        auto it = fetches().find(id);
        if (it == fetches().end()) return;
        if (std::max(got, all) > MOST_BODY) {
            if (auto call = std::move(it->second.call)) call->drop();
            return answered(id, nullptr, sys::failure(ERROR_FILE_TOO_LARGE).words);
        }
        if (it->second.body.empty()) it->second.body.reserve(size_t(all));
        it->second.body += bytes;
    };
    ear.end = [id](const sys::Failure *why) { arrived(id, why); };
    sys::Failure why;
    w.call = sys::fetch(std::move(ask), std::move(ear), why);
    if (!w.call) arrived(id, &why);
}
static void send(uint64_t id, std::optional<Kept> kept) {
    auto it = fetches().find(id);
    if (it == fetches().end()) return;
    if (kept && kept->until > seconds()) { auto body = kept->body; return answered(id, std::move(body), {}); }
    const auto to = sys::address(it->second.url);
    if (!to) return answered(id, nullptr, "This is not a URL.");
    it->second.kept = std::move(kept);
    go(id, *to);
}
static void pump() {
    std::map<std::string, int> busy;
    int all = 0;
    for (auto &[id, w] : fetches()) if (w.going) { busy[w.site]++; all++; }
    for (bool urgent : {true, false}) for (auto &[id, w] : fetches()) {
        if (all >= AT_ONCE) return;
        if (w.going || w.urgent != urgent || busy[w.site] >= PER_SITE) continue;
        w.going = true;
        busy[w.site]++; all++;
        // Never from within the call that asked.
        if (!mayKeep(w)) post([id = id] { send(id, {}); });
        else work(urgent, [id = id, url = w.url] { auto k = std::make_shared<std::optional<Kept>>(take(url)); post([id, k] { send(id, std::move(*k)); }); });
    }
}
uint64_t fetch(const std::string &url, bool urgent, Fetched got) {
    static uint64_t last;
    const uint64_t id = ++last;
    // An address that has its bytes in itself.
    if (sys::same(std::string_view(url).substr(0, 5), "data:")) {
        const size_t comma = url.find(',');
        std::string bytes;
        if (comma != url.npos) {
            const std::string_view rest = std::string_view(url).substr(comma + 1);
            auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
            for (size_t i = 0; i < rest.size(); i++) {
                if (rest[i] == '%' && i + 2 < rest.size() && digit(rest[i + 1]) >= 0 && digit(rest[i + 2]) >= 0) { bytes += char(digit(rest[i + 1]) * 16 + digit(rest[i + 2])); i += 2; }
                else bytes += rest[i];
            }
            if (sys::lower(std::string_view(url).substr(0, comma)).find(";base64") != std::string::npos) bytes = unbase64(bytes);
        }
        Waiting &w = fetches()[id];
        w.url = url; w.going = true; w.got = std::move(got);
        post([id, body = bytes.empty() ? nullptr : std::make_shared<const std::string>(std::move(bytes))] { answered(id, body, body ? "" : "The response was empty."); });
        return id;
    }
    const std::string site = siteOf(url);
    Waiting &w = fetches()[id];
    w.url = url; w.site = site; w.urgent = urgent; w.got = std::move(got);
    if (!site.empty()) w.headers = headersFor(site);
    pump();
    return id;
}
void urge(uint64_t id) {
    auto it = fetches().find(id);
    if (it != fetches().end()) it->second.urgent = true;
}
void stopFetch(uint64_t id) {
    auto it = fetches().find(id);
    if (it == fetches().end()) return;
    auto call = std::move(it->second.call);
    fetches().erase(it);
    if (call) call->drop();
    pump();
}
}
