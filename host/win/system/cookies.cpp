// The cookies of the app's requests, kept as RFC 6265 and its successor want it. WinHTTP forgets its own with the session, so it
// has none here. Those with an end that lies ahead are kept between starts, sealed for the user; the others go with the app.
#include "http.h"
#include <atomic>
#include <chrono>
#include <urlmon.h>
#pragma comment(lib, "urlmon.lib")
#pragma comment(lib, "oleaut32.lib")

namespace vein::sys {

namespace {
constexpr size_t LONGEST = 4096, OF_ONE = 180, OF_ALL = 3000; // bytes of a cookie; cookies of a domain, and of all
constexpr int64_t DAY = 86400, FARTHEST = 400 * DAY;

struct Cookie {
    std::string name, value, domain, path;
    int64_t ends = 0;    // seconds since 1970, 0 with the app
    uint64_t made = 0;   // counts up, so that the older one comes first
    uint64_t used = 0;   // counts up, so that the one nobody asked for goes first
    bool secure = false, hostOnly = true;
    bool same(const Cookie &o) const { return name == o.name && domain == o.domain && path == o.path && hostOnly == o.hostOnly; }
};
/// WinHTTP's threads come here, too.
struct Jar {
    std::mutex turn;
    std::vector<Cookie> all;
    uint64_t last = 0;
    bool loaded = false, unread = false; // `unread`: there is a file, and it could not be read: it stays
};
Jar &jar() { static auto &j = *new Jar; return j; }
std::atomic<bool> changed = false;

int64_t today() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// ---- Names

std::string_view bare(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}
bool isNumber(std::string_view host) {
    if (!host.empty() && host[0] == '[') return true;
    const auto last = host.substr(host.rfind('.') + 1);
    return !last.empty() && std::all_of(last.begin(), last.end(), [](char c) { return c >= '0' && c <= '9'; });
}
/// `host` is `domain`, or below it.
bool below(std::string_view host, std::string_view domain) {
    if (host == domain) return true;
    return !isNumber(host) && host.size() > domain.size() && host.ends_with(domain) && host[host.size() - domain.size() - 1] == '.';
}
/// Domains under which anybody may have one, such as `co.uk`: a cookie for all of it would go to strangers. Windows has the list.
bool isPublic(const std::string &domain) {
    if (domain.find('.') == domain.npos) return true;
    Com<IUri> uri;
    BSTR own = nullptr;
    if (FAILED(CreateUri(wide("http://" + domain + "/").c_str(), Uri_CREATE_CANONICALIZE, 0, &uri))) return true;
    const bool none = uri->GetDomain(&own) != S_OK || !SysStringLen(own);
    SysFreeString(own);
    return none;
}
bool leads(std::string_view cookie, std::string_view asked) {
    return asked == cookie || (asked.starts_with(cookie) && (cookie.back() == '/' || asked[cookie.size()] == '/'));
}
std::string_view wayOf(const Address &a) { return std::string_view(a.path).substr(0, a.path.find('?')); }

// ---- What a server sets

/// Any of the ways servers write a date. Nothing when it is none.
std::optional<int64_t> dateOf(std::string_view s) {
    int hour = -1, minute = 0, second = 0, day = 0, month = 0, year = -1;
    // So many digits, and no more of them after.
    auto digits = [](std::string_view s, size_t &at, size_t least, size_t most) {
        int n = 0;
        size_t count = 0;
        for (; at < s.size() && s[at] >= '0' && s[at] <= '9'; at++, count++) if (count < 5) n = n * 10 + (s[at] - '0');
        return count >= least && count <= most ? n : -1;
    };
    for (size_t at = 0; at < s.size();) {
        auto parts = [](char c) { const uint8_t b = uint8_t(c); return b == 9 || (b >= 0x20 && b <= 0x2f) || (b >= 0x3b && b <= 0x40) || (b >= 0x5b && b <= 0x60) || (b >= 0x7b && b <= 0x7e); };
        if (parts(s[at])) { at++; continue; }
        const size_t from = at;
        while (at < s.size() && !parts(s[at])) at++;
        const auto word = s.substr(from, at - from);
        if (hour < 0) {
            size_t i = 0;
            const int h = digits(word, i, 1, 2);
            if (h >= 0 && i < word.size() && word[i] == ':') {
                const int m = digits(word, ++i, 1, 2);
                if (m >= 0 && i < word.size() && word[i] == ':') if (const int z = digits(word, ++i, 1, 2); z >= 0) { hour = h; minute = m; second = z; continue; }
            }
        }
        size_t i = 0;
        if (!day) if (const int n = digits(word, i, 1, 2); n > 0) { day = n; continue; }
        if (!month && word.size() >= 3) {
            static const char *const NAMES[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
            for (int m = 0; m < 12; m++) if (same(word.substr(0, 3), NAMES[m])) month = m + 1;
            if (month) continue;
        }
        i = 0;
        if (year < 0) if (const int n = digits(word, i, 2, 4); n >= 0) year = n < 70 ? n + 2000 : n < 100 ? n + 1900 : n;
    }
    const std::chrono::year_month_day d{std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day))};
    if (hour < 0 || hour > 23 || minute > 59 || second > 59 || year < 1601 || !d.ok()) return std::nullopt;
    return int64_t(std::chrono::sys_days(d).time_since_epoch().count()) * DAY + hour * 3600 + minute * 60 + second;
}
/// What one `Set-Cookie` of `from` says. Nothing when it may not say so.
std::optional<Cookie> read(std::string_view line, const Address &from) {
    for (char c : line) if ((uint8_t(c) < 0x20 && c != '\t') || c == 0x7f) return std::nullopt;
    const size_t end = std::min(line.find(';'), line.size());
    const auto pair = line.substr(0, end);
    const size_t is = pair.find('=');
    Cookie c;
    c.name = bare(is == pair.npos ? std::string_view() : pair.substr(0, is));
    c.value = bare(is == pair.npos ? pair : pair.substr(is + 1));
    if ((c.name.empty() && c.value.empty()) || c.name.size() + c.value.size() > LONGEST) return std::nullopt;

    std::string domain, path;
    std::optional<int64_t> date, age;
    for (size_t at = end; at < line.size();) {
        const size_t next = std::min(line.find(';', at + 1), line.size());
        const auto one = line.substr(at + 1, next - at - 1);
        at = next;
        const size_t cut = one.find('=');
        const auto name = bare(one.substr(0, cut)), value = cut == one.npos ? std::string_view() : bare(one.substr(cut + 1));
        if (value.size() > 1024) continue;
        if (same(name, "Secure")) c.secure = true;
        else if (same(name, "Expires")) { if (auto d = dateOf(value)) date = d; }
        else if (same(name, "Max-Age")) {
            const bool minus = !value.empty() && value[0] == '-';
            const auto number = value.substr(minus);
            if (number.empty() || !std::all_of(number.begin(), number.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
            age = minus ? 0 : number.size() > 9 ? FARTHEST : std::stoll(std::string(number));
        } else if (same(name, "Domain")) domain = lower(!value.empty() && value[0] == '.' ? value.substr(1) : value);
        else if (same(name, "Path")) path = value;
    }

    c.domain = from.host;
    if (!domain.empty()) {
        if (!below(from.host, domain)) return std::nullopt;
        // A site that is a public name itself may have one for itself.
        if (isNumber(domain) || isPublic(domain)) { if (domain != from.host) return std::nullopt; }
        else { c.domain = domain; c.hostOnly = false; }
    }
    const bool whole = path == "/";
    if (path.empty() || path[0] != '/') {
        path = wayOf(from);
        path.resize(std::max<size_t>(path.rfind('/'), 1));
    }
    c.path = path;
    const int64_t now = today();
    if (age) c.ends = now + std::min(*age, FARTHEST); else if (date) c.ends = std::clamp<int64_t>(*date, 1, now + FARTHEST);

    // What its name promises has to be so. One without a name could look like it has such a one.
    const std::string says = lower(c.name.empty() ? c.value : c.name);
    if (c.secure && !from.secure) return std::nullopt;
    const bool host = says.starts_with("__host-");
    if ((host || says.starts_with("__secure-")) && (!c.secure || c.name.empty())) return std::nullopt;
    if (host && (!domain.empty() || !whole)) return std::nullopt;
    return c;
}

// ---- Between starts

const std::wstring &keptAt() { static const auto &path = *new std::wstring(under(dataFolder(), L"cookies.sealed")); return path; }

/// Under `turn`.
void load() {
    Jar &j = jar();
    if (std::exchange(j.loaded, true)) return;
    const auto bytes = readFile(keptAt());
    if (!bytes) { j.unread = GetFileAttributesW(longPath(keptAt()).c_str()) != INVALID_FILE_ATTRIBUTES; return; }
    // Of another user or another computer they are nobody's, and begin anew.
    const auto open = unsealed(*bytes);
    if (!open) { log("the cookies of before cannot be read"); return; }
    auto *at = reinterpret_cast<const uint8_t *>(open->data());
    Reader r{at, at + open->size()};
    if (r.u32() != 1) return;
    while (r.at && r.at < r.end) {
        Cookie c;
        c.name = r.str(); c.value = r.str(); c.domain = r.str(); c.path = r.str();
        c.ends = int64_t(take64(r));
        const uint32_t how = r.u32();
        c.secure = how & 1; c.hostOnly = how & 2;
        c.made = c.used = ++j.last;
        if (c.ends > today() && !c.domain.empty() && !c.path.empty()) j.all.push_back(std::move(c));
    }
}
/// Any thread. The last one to write has the newest.
void save() {
    static std::mutex one;
    std::lock_guard file(one);
    if (!changed.exchange(false)) return;
    Bytes b;
    b.u32(1);
    {
        Jar &j = jar();
        std::lock_guard l(j.turn);
        if (j.unread) return;
        auto all = j.all;
        std::sort(all.begin(), all.end(), [](auto &x, auto &y) { return x.made < y.made; });
        for (auto &c : all) if (c.ends) {
            b.str(c.name); b.str(c.value); b.str(c.domain); b.str(c.path);
            put64(b, uint64_t(c.ends));
            b.u32((c.secure ? 1 : 0) | (c.hostOnly ? 2 : 0));
        }
    }
    const auto closed = sealed(b.b);
    makeFolder(dataFolder());
    if (!closed || !writeFile(keptAt(), *closed)) log("the cookies could not be kept: %s", failureNow().words.c_str());
}
/// Several answers in a row are written once.
void saveSoon() {
    if (changed.exchange(true)) return;
    post([] { after(1000, [] { disk().run(save); }); });
}

/// Under `turn`: without what is over, and what is too much.
void prune(const std::string &domain) {
    auto &all = jar().all;
    const int64_t now = today();
    std::erase_if(all, [&](auto &c) { return c.ends && c.ends <= now; });
    auto least = [&](auto counts, size_t most) {
        while (size_t(std::count_if(all.begin(), all.end(), counts)) > most) {
            auto oldest = all.end();
            for (auto i = all.begin(); i != all.end(); ++i) if (counts(*i) && (oldest == all.end() || i->used < oldest->used)) oldest = i;
            all.erase(oldest);
        }
    };
    least([&](const Cookie &c) { return c.domain == domain; }, OF_ONE);
    least([](const Cookie &) { return true; }, OF_ALL);
}
}

void takeCookies(const Address &from, HINTERNET request) {
    std::vector<Cookie> set;
    for (DWORD index = 0;;) {
        std::wstring line(1024, 0);
        DWORD size = DWORD(line.size() * 2), at = index;
        BOOL ok = WinHttpQueryHeaders(request, WINHTTP_QUERY_SET_COOKIE, WINHTTP_HEADER_NAME_BY_INDEX, line.data(), &size, &at);
        if (!ok && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            line.resize(size / 2 + 1);
            size = DWORD(line.size() * 2);
            at = index;
            ok = WinHttpQueryHeaders(request, WINHTTP_QUERY_SET_COOKIE, WINHTTP_HEADER_NAME_BY_INDEX, line.data(), &size, &at);
        }
        if (!ok) break; // there are no more
        line.resize(size / 2);
        if (auto c = read(narrow(line), from)) set.push_back(std::move(*c));
        index = at > index ? at : index + 1;
    }
    if (set.empty()) return;
    Jar &j = jar();
    std::lock_guard l(j.turn);
    load();
    const int64_t now = today();
    bool keeps = false;
    for (auto &c : set) {
        // Over a plain connection anyone may have said it: it does not take the place of a secure one.
        if (!from.secure && std::any_of(j.all.begin(), j.all.end(), [&](auto &o) { return o.secure && o.name == c.name && (below(o.domain, c.domain) || below(c.domain, o.domain)) && leads(o.path, c.path); })) continue;
        c.made = c.used = ++j.last;
        auto old = std::find_if(j.all.begin(), j.all.end(), [&](auto &o) { return o.same(c); });
        if (old != j.all.end()) { c.made = old->made; keeps |= old->ends != 0; j.all.erase(old); }
        // One that ended is how a server takes it back.
        if (c.ends && c.ends <= now) continue;
        keeps |= c.ends != 0;
        const std::string domain = c.domain;
        j.all.push_back(std::move(c));
        prune(domain);
    }
    if (keeps) saveSoon();
}
Pairs withCookies(Pairs headers, const Address &to) {
    auto own = std::find_if(headers.begin(), headers.end(), [](auto &h) { return same(h.first, "Cookie"); });
    // What the app says itself goes first, and before one of that name in here.
    std::string line = own == headers.end() ? std::string() : own->second;
    std::set<std::string> said;
    for (size_t at = 0; at < line.size();) {
        const size_t end = std::min(line.find(';', at), line.size());
        const auto one = std::string_view(line).substr(at, end - at);
        if (const size_t is = one.find('='); is != one.npos) said.emplace(bare(one.substr(0, is)));
        at = end + 1;
    }
    {
        Jar &j = jar();
        std::lock_guard l(j.turn);
        load();
        const int64_t now = today();
        std::vector<Cookie *> fit;
        for (auto &c : j.all) if ((!c.ends || c.ends > now) && (c.hostOnly ? c.domain == to.host : below(to.host, c.domain)) && (!c.secure || to.secure) && leads(c.path, wayOf(to)) && !said.count(c.name)) fit.push_back(&c);
        std::sort(fit.begin(), fit.end(), [](auto *a, auto *b) { return a->path.size() != b->path.size() ? a->path.size() > b->path.size() : a->made < b->made; });
        for (auto *c : fit) {
            c->used = ++j.last;
            line += (line.empty() ? "" : "; ") + (c->name.empty() ? "" : c->name + "=") + c->value;
        }
    }
    if (line.empty()) return headers;
    if (own == headers.end()) headers.emplace_back("Cookie", std::move(line)); else own->second = std::move(line);
    return headers;
}

VEIN_LOAD {
    // The last ones, which nobody wrote yet.
    atEnd(save);
}
}
