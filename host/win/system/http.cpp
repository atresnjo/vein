// Requests, on one session of WinHTTP with the user's proxies; the cookies are in cookies.blood. Certificates are checked as
// Windows does it by itself; nothing here changes that.
#include "http.h"
#include "network.h"
#include <atomic>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "normaliz.lib")

namespace vein::sys {

// ---- Addresses

namespace {
bool isHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int hexOf(char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }
std::string_view trimmed(std::string_view s) {
    while (!s.empty() && uint8_t(s.front()) <= ' ') s.remove_prefix(1);
    while (!s.empty() && uint8_t(s.back()) <= ' ') s.remove_suffix(1);
    return s;
}
/// What an address may not have in it is written as %XX. What is written so already stays.
std::string escaped(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        const uint8_t c = uint8_t(s[i]);
        const bool half = c == '%' && !(i + 2 < s.size() && isHex(s[i + 1]) && isHex(s[i + 2]));
        if (c > ' ' && c < 0x7f && !half && !strchr("\"<>\\^`{|}", c)) { out += char(c); continue; }
        out += '%'; out += "0123456789ABCDEF"[c >> 4]; out += "0123456789ABCDEF"[c & 15];
    }
    return out;
}
std::string unescaped(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isHex(s[i + 1]) && isHex(s[i + 2])) { out += char(hexOf(s[i + 1]) << 4 | hexOf(s[i + 2])); i += 2; }
        else out += s[i];
    }
    return out;
}
/// How long the scheme before a colon is, 0 when there is none.
size_t schemeOf(std::string_view s) {
    for (size_t i = 0; i < s.size(); i++) {
        const char c = s[i], low = char(c | 32);
        if (low >= 'a' && low <= 'z') continue;
        if (i && ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.')) continue;
        return c == ':' ? i : 0;
    }
    return 0;
}
/// Without its `.` and `..`; `path` begins with a stroke.
std::string plainPath(std::string_view path) {
    std::vector<std::string_view> kept;
    bool folder = false;
    for (size_t at = 1; at <= path.size();) {
        const size_t end = std::min(path.find('/', at), path.size());
        const auto one = path.substr(at, end - at);
        folder = one == "." || one == "..";
        if (one == "..") { if (!kept.empty()) kept.pop_back(); }
        else if (one != ".") kept.push_back(one);
        at = end + 1;
    }
    std::string out;
    for (auto one : kept) { out += '/'; out += one; }
    if (folder || out.empty()) out += '/';
    return out;
}
std::string base64(std::string_view s) {
    static const char *const letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        const size_t n = std::min<size_t>(s.size() - i, 3);
        uint32_t b = uint32_t(uint8_t(s[i])) << 16;
        if (n > 1) b |= uint32_t(uint8_t(s[i + 1])) << 8;
        if (n > 2) b |= uint8_t(s[i + 2]);
        for (size_t k = 0; k < 4; k++) out += k <= n ? letters[b >> (18 - 6 * k) & 63] : '=';
    }
    return out;
}
}

std::optional<Address> address(std::string_view url, std::string_view plain, std::string_view secure) {
    url = trimmed(url);
    const size_t colon = schemeOf(url);
    Address a;
    a.scheme = lower(url.substr(0, colon));
    a.secure = a.scheme == secure;
    if (!colon || (!a.secure && a.scheme != plain) || url.substr(colon, 3) != "://") return std::nullopt;
    url.remove_prefix(colon + 3);
    if (size_t cut = url.find('#'); cut != url.npos) { a.fragment = escaped(url.substr(cut + 1)); url = url.substr(0, cut); }
    std::string_view server = url.substr(0, url.find_first_of("/?"));
    a.path = escaped(url.substr(server.size()));
    if (a.path.empty() || a.path[0] != '/') a.path.insert(0, "/");
    if (size_t cut = server.rfind('@'); cut != server.npos) { a.user = escaped(server.substr(0, cut)); server.remove_prefix(cut + 1); }

    const size_t closing = server.find(']');
    if (server.empty() || (server[0] == '[') != (closing != server.npos)) return std::nullopt;
    const size_t cut = server.find(':', closing == server.npos ? 0 : closing);
    const auto host = server.substr(0, cut), port = cut == server.npos ? std::string_view() : server.substr(cut + 1);
    if (host.empty() || (closing != server.npos && host.back() != ']')) return std::nullopt;
    bool ascii = true;
    for (char c : host) {
        if (uint8_t(c) <= ' ' || c == 0x7f || strchr("\"<>\\^`{|}%", c)) return std::nullopt;
        ascii = ascii && uint8_t(c) < 0x80;
    }
    a.host = lower(host);
    if (!ascii) {
        const std::wstring name = wide(host);
        wchar_t written[256];
        const int n = IdnToAscii(0, name.c_str(), int(name.size()), written, 256);
        if (n <= 0) return std::nullopt;
        a.host = narrow({written, size_t(n)});
    }
    uint32_t number = 0;
    for (char c : port) if (c < '0' || c > '9' || (number = number * 10 + uint32_t(c - '0')) > 65535) return std::nullopt;
    if (!port.empty() && !number) return std::nullopt;
    a.port = uint16_t(number ? number : a.secure ? 443 : 80);
    return a;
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
bool Address::sameServer(const Address &o) const { return scheme == o.scheme && host == o.host && port == o.port; }
std::optional<Address> Address::to(std::string_view link) const {
    link = trimmed(link);
    std::optional<Address> a;
    if (schemeOf(link)) a = address(link);
    else if (link.substr(0, 2) == "//") a = address(scheme + ":" + std::string(link));
    else {
        a = *this;
        std::string_view on = link;
        if (size_t cut = on.find('#'); cut != on.npos) { a->fragment = escaped(on.substr(cut + 1)); on = on.substr(0, cut); }
        if (on.empty()) return a;
        const std::string way = path.substr(0, path.find('?'));
        const std::string rest = escaped(on);
        const size_t query = std::min(rest.find('?'), rest.size());
        if (query == 0) a->path = way + rest;
        else a->path = plainPath(rest[0] == '/' ? rest.substr(0, query) : way.substr(0, way.rfind('/') + 1) + rest.substr(0, query)) + rest.substr(query);
        return a;
    }
    if (!a) return a;
    if (a->fragment.empty()) a->fragment = fragment;
    if (a->user.empty() && a->sameServer(*this)) a->user = user;
    return a;
}

// ---- Headers

namespace {
/// A word that may name a header or a verb.
bool isToken(std::string_view s) {
    for (char c : s) if (uint8_t(c) <= ' ' || uint8_t(c) >= 0x7f || strchr("()<>@,;:\\\"/[]?={}", c)) return false;
    return !s.empty();
}
/// Several of one name become one, as Apple's do it.
void put(Pairs &all, std::string_view name, std::string value) {
    for (auto &h : all) if (same(h.first, name)) { h.second += (same(name, "Cookie") ? "; " : ", ") + value; return; }
    all.emplace_back(name, std::move(value));
}
std::string languagesAccepted() {
    std::string s;
    int weight = 10;
    for (auto &one : languages()) {
        if (weight < 10) s += "," + one + ";q=0." + std::to_string(weight); else s = one;
        if (--weight == 4) break;
    }
    return s;
}
std::string whoAsks() {
    std::string s;
    for (char c : app().name + "/" + (app().version.empty() ? "1" : app().version)) if (c == '/' || isToken({&c, 1})) s += c;
    return s[0] == '/' ? "Vein" + s : s;
}
std::wstring sentence(HINTERNET request, DWORD what) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, what, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    std::wstring s(size / 2, 0);
    if (s.empty() || !WinHttpQueryHeaders(request, what, WINHTTP_HEADER_NAME_BY_INDEX, s.data(), &size, WINHTTP_NO_HEADER_INDEX)) return {};
    s.resize(size / 2);
    return s;
}
Pairs headersOf(HINTERNET request) {
    const std::string all = narrow(sentence(request, WINHTTP_QUERY_RAW_HEADERS_CRLF));
    Pairs out;
    bool first = true; // the line with the status
    for (size_t at = 0; at < all.size();) {
        const size_t end = std::min(all.find('\n', at), all.size());
        const auto line = std::string_view(all).substr(at, end - at);
        at = end + 1;
        if (std::exchange(first, false)) continue;
        if (size_t colon = line.find(':'); colon != line.npos && colon) put(out, trimmed(line.substr(0, colon)), std::string(trimmed(line.substr(colon + 1))));
    }
    return out;
}
}

std::string_view Answer::header(std::string_view name) const {
    for (auto &h : headers) if (same(h.first, name)) return h.second;
    return {};
}
Pairs tidyHeaders(const Pairs &headers, const Address &to) {
    Pairs all;
    for (auto &[name, value] : headers) {
        // How long the body is and how it is sent is not the app's to say.
        if (!isToken(name) || same(name, "Content-Length") || same(name, "Transfer-Encoding")) continue;
        std::string line = value;
        for (char &c : line) if (c == '\r' || c == '\n' || c == 0) c = ' ';
        put(all, name, std::string(trimmed(line)));
    }
    auto unless = [&](const char *name, std::string value) {
        for (auto &h : all) if (same(h.first, name)) return;
        if (!value.empty()) all.emplace_back(name, std::move(value));
    };
    unless("User-Agent", whoAsks());
    unless("Accept", "*/*");
    unless("Accept-Language", languagesAccepted());
    if (!to.user.empty()) {
        std::string who = unescaped(to.user);
        if (who.find(':') == who.npos) who += ':';
        unless("Authorization", "Basic " + base64(who));
    }
    return all;
}
DWORD addHeaders(HINTERNET request, const Pairs &headers) {
    for (auto &[name, value] : headers) {
        const std::wstring line = wide(name + ": " + value);
        if (!WinHttpAddRequestHeaders(request, line.c_str(), DWORD(line.size()), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) return GetLastError();
    }
    return 0;
}
uint32_t statusOf(HINTERNET request) {
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    return status;
}

// ---- The session

static void choose(HINTERNET h, DWORD option, DWORD value) { WinHttpSetOption(h, option, &value, sizeof value); }

HINTERNET newSession() {
    HINTERNET s = WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!s) { log("no requests: WinHTTP does not open: %lu", GetLastError()); return s; }
    // How long to wait is counted here, from the last sign of the server.
    WinHttpSetTimeouts(s, 0, 0, 0, 0);
    choose(s, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, 0x7fffffff);
    choose(s, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, WINHTTP_PROTOCOL_FLAG_HTTP2);
    choose(s, WINHTTP_OPTION_IPV6_FAST_FALLBACK, TRUE);
    return s;
}
HINTERNET webSession() {
    static const HINTERNET session = newSession();
    return session;
}
DWORD openRequest(const Address &to, const std::string &verb, HINTERNET &connection, HINTERNET &request, HINTERNET session) {
    connection = request = nullptr;
    if (!session) return ERROR_WINHTTP_CANNOT_CONNECT;
    connection = WinHttpConnect(session, wide(to.host).c_str(), to.port, 0);
    if (!connection) return GetLastError();
    request = WinHttpOpenRequest(connection, wide(verb).c_str(), wide(to.path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 WINHTTP_FLAG_ESCAPE_DISABLE | WINHTTP_FLAG_ESCAPE_DISABLE_QUERY | (to.secure ? WINHTTP_FLAG_SECURE : 0));
    if (request) {
        // Redirections are followed here, which leaves out what was meant for the first server alone. WinHTTP's cookies would
        // end with the app.
        choose(request, WINHTTP_OPTION_DISABLE_FEATURE, WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES);
        // A server may ask who we are, and do without. Otherwise the request would fail.
        if (to.secure) WinHttpSetOption(request, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0);
        return 0;
    }
    const DWORD e = GetLastError();
    WinHttpCloseHandle(std::exchange(connection, nullptr));
    return e;
}
Failure webFailure(DWORD error, DWORD secure) {
    Failure f = failure(error);
    if (error == ERROR_WINHTTP_SECURE_FAILURE) {
        static const std::pair<DWORD, const char *> all[] = {
            {WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA, "it comes from nobody this computer trusts"},
            {WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID, "it is for another name"},
            {WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID, "it has expired or is not valid yet"},
            {WINHTTP_CALLBACK_STATUS_FLAG_CERT_REVOKED, "it was revoked"},
            {WINHTTP_CALLBACK_STATUS_FLAG_CERT_REV_FAILED, "nobody can say whether it was revoked"},
            {WINHTTP_CALLBACK_STATUS_FLAG_CERT_WRONG_USAGE, "it is not one for a server"},
            {WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CERT, "it is not valid"},
        };
        std::vector<std::string> why;
        for (auto &[flag, words] : all) if (secure & flag) why.push_back(words);
        f.words = why.empty() ? "no secure connection can be made to the server" : "the server's certificate is refused: " + joined(why, ", ");
    }
    const bool unreached = error == ERROR_WINHTTP_NAME_NOT_RESOLVED || error == ERROR_WINHTTP_CANNOT_CONNECT || error == ERROR_WINHTTP_CONNECTION_ERROR;
    if (offline() && unreached) f.outcome = OFFLINE;
    return f;
}

// ---- A fetch

namespace {
constexpr size_t FULL = 1 << 20;     // so much may wait unread before the network is held back
constexpr size_t PIECE = 64 << 10;   // what is read and sent at once
constexpr int REDIRECTS = 20, RESENDS = 5;

/// Every change is made under `turn`. WinHTTP may call back from within a call of ours, so one thread may take it twice.
/// It ends once, in `finish`: when the last request handle is gone, for until then WinHTTP may use what lies here.
class Going final : public Fetch, public std::enable_shared_from_this<Going> {
public:
    Going(Ask a, Ear e) : ask(std::move(a)), ear(std::move(e)) {
        ask.headers = tidyHeaders(ask.headers, ask.to);
        for (auto &h : ask.headers) ask.plain = ask.plain || same(h.first, "Accept-Encoding");
        if (ask.verb.empty()) ask.verb = ask.body.empty() && ask.from.empty() ? "GET" : "POST";
        if (!ask.patience) ask.patience = 60000;
        room.resize(PIECE);
        all.url = ask.to.whole();
    }
    /// The error, or 0.
    DWORD ready() {
        if (!isToken(ask.verb)) return ERROR_WINHTTP_INVALID_HEADER;
        toSend = ask.body.size();
        if (ask.from.empty()) return 0;
        source.reset(CreateFileW(longPath(ask.from).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
        LARGE_INTEGER size;
        if (source.get() == INVALID_HANDLE_VALUE || !GetFileSizeEx(source.get(), &size)) return GetLastError();
        toSend = uint64_t(size.QuadPart);
        ask.body.clear();
        return 0;
    }
    void start() {
        last = now();
        watch(ask.patience);
        begin();
    }

    const Answer &answer() const override { return all; }
    std::string &body() override { return bytes; }
    void cancel() override { alone([&] { fail(ERROR_CANCELLED); }); }
    void drop() override {
        dropped = true;
        ear = {};
        cancel();
    }

private:
    Ask ask;
    Ear ear;                 // the main thread's
    std::recursive_mutex turn;
    HINTERNET connection = nullptr, request = nullptr;
    std::atomic<bool> dropped = false;
    bool over = false;       // nothing more is asked of the server; `error` says why, 0 when all of it came
    bool moving = false;     // to where a redirection points
    DWORD error = 0, secure = 0;
    double last = 0;         // when the server gave its last sign
    int redirects = 0, resends = 0;
    Handle source;
    uint64_t toSend = 0, sentDone = 0;
    Answer all;
    std::string room, bytes; // what is read or sent now; what came and was not told yet
    uint64_t got = 0, size = 0;
    bool due = false, held = false, newSent = false, newPart = false;
    Handle half;             // the file that is being filled
    std::wstring halfPath;
    Later wait;              // the main thread's

    /// Closing may call back at once, and wait for nobody: it is done when the turn is over.
    template <class F> void alone(F work) {
        HINTERNET gone = nullptr;
        {
            std::lock_guard l(turn);
            work();
            if (over || moving) gone = std::exchange(request, nullptr);
        }
        if (gone) WinHttpCloseHandle(gone);
    }
    void fail(DWORD e) { if (!over) { over = true; error = e; } }

    // ---- Asking

    void begin() {
        bool owned = false; // WinHTTP says when it is done with the request
        alone([&] {
            if (over) return;
            if (DWORD e = go(owned)) fail(e);
        });
        if (!owned) { leave(); finish(); }
    }
    DWORD go(bool &owned) {
        if (DWORD e = openRequest(ask.to, ask.verb, connection, request)) return e;
        auto holder = std::make_unique<std::shared_ptr<Going>>(shared_from_this());
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(holder.get());
        constexpr DWORD told = WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE
                             | WINHTTP_CALLBACK_FLAG_RESOLVE_NAME | WINHTTP_CALLBACK_FLAG_CONNECT_TO_SERVER;
        if (WinHttpSetStatusCallback(request, tell, told, 0) == WINHTTP_INVALID_STATUS_CALLBACK || !WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context)) {
            const DWORD e = GetLastError();
            WinHttpSetStatusCallback(request, nullptr, 0, 0);
            WinHttpCloseHandle(std::exchange(request, nullptr));
            return e;
        }
        holder.release();
        owned = true;
        if (!ask.plain) choose(request, WINHTTP_OPTION_DECOMPRESSION, WINHTTP_DECOMPRESSION_FLAG_ALL);
        if (DWORD e = addHeaders(request, withCookies(ask.headers, ask.to))) return e;
        if (toSend > MAXDWORD) {
            const std::wstring length = L"Content-Length: " + std::to_wstring(toSend);
            if (!WinHttpAddRequestHeaders(request, length.c_str(), DWORD(length.size()), WINHTTP_ADDREQ_FLAG_ADD)) return GetLastError();
        }
        return send(context);
    }
    DWORD send(DWORD_PTR context) {
        sentDone = 0;
        if (source && !SetFilePointerEx(source.get(), {}, nullptr, FILE_BEGIN)) return GetLastError();
        const DWORD length = toSend > MAXDWORD ? WINHTTP_IGNORE_REQUEST_TOTAL_LENGTH : DWORD(toSend);
        return WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, length, context) ? 0 : GetLastError();
    }
    DWORD write() {
        if (sentDone >= toSend) return WinHttpReceiveResponse(request, nullptr) ? 0 : GetLastError();
        DWORD n = DWORD(std::min<uint64_t>(PIECE, toSend - sentDone));
        const char *from = ask.body.data() + sentDone;
        if (source) {
            if (!ReadFile(source.get(), room.data(), n, &n, nullptr)) return GetLastError();
            if (!n) return ERROR_HANDLE_EOF; // it became shorter
            from = room.data();
        }
        return WinHttpWriteData(request, from, n, nullptr) ? 0 : GetLastError();
    }

    // ---- WinHTTP's threads

    static void CALLBACK tell(HINTERNET, DWORD_PTR context, DWORD what, void *info, DWORD length) {
        if (!context) return;
        auto *holder = reinterpret_cast<std::shared_ptr<Going> *>(context);
        if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
            auto me = std::move(*holder);
            delete holder;
            me->closed();
        } else {
            auto me = *holder;
            me->hear(what, info, length, context);
        }
    }
    void hear(DWORD what, void *info, DWORD length, DWORD_PTR context) {
        alone([&] {
            if (!request || over || moving) return;
            last = now();
            auto number = [&] { DWORD n = 0; if (info && length >= sizeof n) memcpy(&n, info, sizeof n); return n; };
            DWORD e = 0;
            switch (what) {
                case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE: e = write(); break;
                case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE:
                    sentDone += number();
                    newSent = true;
                    soon();
                    e = write();
                    break;
                case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: e = answered(); break;
                // What is there is asked for first: reading more than that waits until it came.
                case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE:
                    if (DWORD n = number()) e = WinHttpReadData(request, room.data(), std::min(n, DWORD(room.size())), nullptr) ? 0 : GetLastError();
                    else e = complete();
                    break;
                case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: e = length ? came(length) : complete(); break;
                case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE: secure |= number(); break;
                case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
                    e = info ? static_cast<WINHTTP_ASYNC_RESULT *>(info)->dwError : ERROR_WINHTTP_INTERNAL_ERROR;
                    // It has to prove who it is to the server or a proxy, and says all of it once more.
                    if (e == ERROR_WINHTTP_RESEND_REQUEST && resends++ < RESENDS) e = send(context);
                    break;
            }
            if (e) fail(e);
        });
    }
    DWORD next() { return WinHttpQueryDataAvailable(request, nullptr) ? 0 : GetLastError(); }

    DWORD answered() {
        Answer a;
        a.status = statusOf(request);
        a.headers = headersOf(request);
        takeCookies(ask.to, request);
        a.url = ask.to.whole();
        if (ask.follow && redirect(a)) return redirects > REDIRECTS ? DWORD(ERROR_WINHTTP_REDIRECT_FAILED) : 0;
        const bool empty = ask.verb == "HEAD" || a.status == 204 || a.status == 304;
        // The length of what was compressed is not that of what comes out.
        const auto packed = a.header("Content-Encoding");
        if (!empty && (packed.empty() || same(packed, "identity"))) size = strtoull(std::string(a.header("Content-Length")).c_str(), nullptr, 10);
        all = std::move(a);
        if (!ask.into.empty() && all.status >= 200 && all.status < 300) if (DWORD e = openHalf()) return e;
        if (!ask.whole) post([me = shared_from_this()] { if (auto f = me->ear.head) f(); });
        return next();
    }
    /// Whether it goes on elsewhere. What was said of the user goes to the first server alone, and a secure request is
    /// never followed by one that is not.
    bool redirect(const Answer &a) {
        if (a.status != 301 && a.status != 302 && a.status != 303 && a.status != 307 && a.status != 308) return false;
        const auto link = a.header("Location");
        const auto to = link.empty() ? std::nullopt : ask.to.to(link);
        if (!to || (ask.to.secure && !to->secure)) return false;
        redirects++;
        auto lose = [&](std::initializer_list<const char *> names) {
            ask.headers.erase(std::remove_if(ask.headers.begin(), ask.headers.end(), [&](auto &h) { return std::any_of(names.begin(), names.end(), [&](auto *n) { return same(h.first, n); }); }), ask.headers.end());
        };
        if (!to->sameServer(ask.to)) lose({"Authorization", "Cookie", "Proxy-Authorization", "Host"});
        if ((a.status == 303 && ask.verb != "HEAD") || ((a.status == 301 || a.status == 302) && ask.verb == "POST")) {
            ask.verb = "GET";
            ask.body.clear();
            source.reset();
            toSend = 0;
            lose({"Content-Type", "Content-Encoding", "Content-Language", "Content-Location"});
        }
        ask.to = *to;
        secure = 0;
        moving = redirects <= REDIRECTS;
        return true;
    }
    DWORD openHalf() {
        if (const auto folder = folderOf(ask.into); !makeFolder(folder)) return GetLastError();
        halfPath = ask.into + L"." + uniqueName().substr(0, 8) + L".part";
        half.reset(CreateFileW(longPath(halfPath).c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (half.get() == INVALID_HANDLE_VALUE) { const DWORD e = GetLastError(); half.reset(); return e; }
        passing(true);
        return 0;
    }
    /// A file that is passing goes with the app, however that ends.
    bool passing(bool on) {
        FILE_DISPOSITION_INFO how{on};
        return SetFileInformationByHandle(half.get(), FileDispositionInfo, &how, sizeof how);
    }
    DWORD came(DWORD n) {
        got += n;
        newPart = true;
        if (half) {
            for (DWORD at = 0, done = 0; at < n; at += done) if (!WriteFile(half.get(), room.data() + at, n - at, &done, nullptr)) return GetLastError();
        } else {
            bytes.append(room.data(), n);
            held = !ask.whole && bytes.size() > FULL;
        }
        soon();
        return held ? 0 : next();
    }
    DWORD complete() {
        // It broke off. The length may be that of what was compressed, which is a little more when it did not shrink.
        const uint64_t slack = ask.plain ? 0 : 64 + size / 500;
        if (got + slack < size) return ERROR_WINHTTP_CONNECTION_ERROR;
        over = true;
        return 0;
    }

    void leave() { if (HINTERNET h = std::exchange(connection, nullptr)) WinHttpCloseHandle(h); }
    /// WinHTTP is done with the request.
    void closed() {
        leave();
        bool on;
        {
            std::lock_guard l(turn);
            on = !over && moving;
            moving = false;
            if (!on) fail(ERROR_WINHTTP_OPERATION_CANCELLED); // unless it is over, which is why it was closed
        }
        if (on) aside([me = shared_from_this()] { me->begin(); });
        else finish();
    }
    void finish() {
        auto me = shared_from_this();
        if (half) aside([me] { me->settle(); post([me] { me->end(); }); });
        else post([me] { me->end(); });
    }
    /// Puts the file in its place, or away.
    void settle() {
        if (error || dropped) {
            half.reset();
            DeleteFileW(longPath(halfPath).c_str());
            return;
        }
        passing(false);
        if (!FlushFileBuffers(half.get())) error = GetLastError();
        half.reset();
        if (!error && !moveOver(halfPath, ask.into)) error = GetLastError();
        if (error) DeleteFileW(longPath(halfPath).c_str());
    }

    // ---- The main thread

    /// Gathers what comes within a frame, and mere numbers within a tenth of a second. Under `turn`, on any thread.
    void soon() {
        if (due || ask.whole) return;
        due = true;
        const uint32_t ms = half || !newPart ? 100 : 16;
        post([me = weak_from_this(), ms] { after(ms, [me] { if (auto f = me.lock()) f->flush(); }); });
    }
    void flush() {
        std::string fresh;
        bool sent, part;
        uint64_t done, sending, have, whole;
        alone([&] {
            due = false;
            sent = std::exchange(newSent, false);
            part = std::exchange(newPart, false);
            done = sentDone; sending = toSend; have = got; whole = size;
            fresh.swap(bytes);
            if (!std::exchange(held, false)) return;
            last = now();
            if (request && !over) if (DWORD e = next()) fail(e);
        });
        // What these tell may end in `drop`, which lets go of them.
        if (auto f = ear.sent; f && sent) f(done, sending);
        if (auto f = ear.part; f && part) f(fresh, have, whole);
    }
    void end() {
        wait.stop();
        if (!ask.whole) flush();
        auto f = std::move(ear.end);
        ear = {};
        if (!f) return;
        if (!error) { f(nullptr); return; }
        const Failure why = webFailure(error, secure);
        f(&why);
    }
    void watch(double ms) { wait = Later(uint32_t(std::max(ms, 1.0)), [me = weak_from_this()] { if (auto f = me.lock()) f->check(); }); }
    void check() {
        double left = 0;
        alone([&] {
            if (over) return;
            const double t = now();
            // While we hold the server back, or the computer slept, its silence says nothing.
            if (held || t - last > ask.patience + 1000.0) last = t;
            left = last + ask.patience - t;
            if (left <= 0) fail(ERROR_WINHTTP_TIMEOUT);
        });
        if (left > 0) watch(left);
    }
};
}

std::shared_ptr<Fetch> fetch(Ask ask, Fetch::Ear ear, Failure &why) {
    offline(); // to know it when this fails
    auto f = std::make_shared<Going>(std::move(ask), std::move(ear));
    if (DWORD e = f->ready()) { why = failure(e); return nullptr; }
    f->start();
    return f;
}

// ---- The services of system/http.blood

namespace {
enum : uint32_t { ON_HEAD = 3200, ON_SENT, ON_PART, ON_DONE, ON_LOST };

/// Those of `http` that have a name.
auto &named() { static auto &all = *new std::map<std::string, std::weak_ptr<Fetch>, std::less<>>; return all; }

bool asked(Reader &r, Ask &ask, Failure &why) {
    const auto url = r.str();
    ask.verb = r.str();
    const auto from = r.str(), into = r.str();
    ask.patience = r.u32();
    ask.follow = r.flag();
    ask.headers = takePairs(r);
    ask.body = r.data();
    const auto to = address(url);
    if (!to) { why = {FAILED, "not a web address: " + std::string(url)}; return false; }
    ask.to = *to;
    if (!from.empty() && (ask.from = fileOf(from)).empty()) { why = {FAILED, "no such place: " + std::string(from)}; return false; }
    if (!into.empty() && (ask.into = fileOf(into)).empty()) { why = {FAILED, "no such place: " + std::string(into)}; return false; }
    return true;
}
/// The head of the answer, for system/http.blood.
Bytes headOf(const Answer &a) {
    std::string lines;
    for (auto &h : a.headers) lines += h.first + ": " + h.second + "\n";
    Bytes b;
    b.u32(a.status); b.str(a.url); b.str(lines);
    return b;
}
void lost(uint32_t slot, const Failure &why) {
    Bytes b;
    b.u32(uint32_t(why.outcome)); b.str(why.words);
    emit(slot, ON_LOST, 0, b);
}
void cancelNamed(std::string_view key) {
    auto i = key.empty() ? named().end() : named().find(key);
    if (i == named().end()) return;
    auto f = i->second.lock();
    named().erase(i);
    if (f) f->cancel();
}
}

VEIN_LOAD {
    onCall("http", [](uint32_t request, Reader r) {
        const std::string key(r.str());
        cancelNamed(key);
        Ask ask;
        Failure why;
        ask.whole = true;
        if (!asked(r, ask, why)) { answer(request, why); return; }
        auto me = std::make_shared<std::weak_ptr<Fetch>>();
        Fetch::Ear ear;
        ear.end = [=](const Failure *why) {
            auto f = me->lock();
            if (auto i = named().find(key); i != named().end() && i->second.lock() == f) named().erase(i);
            if (why) { reply(request, why->outcome, why->words); return; }
            Bytes b = headOf(f->answer());
            b.str(f->body());
            reply(request, DONE, b);
        };
        auto f = fetch(std::move(ask), std::move(ear), why);
        if (!f) { answer(request, why); return; }
        *me = f;
        if (!key.empty()) named()[key] = f;
    });
    onCall("http.cancel", [](uint32_t, Reader r) { cancelNamed(r.str()); });
    onSource("http", [](uint32_t slot, Reader r) -> Stop {
        Ask ask;
        Failure why;
        if (!asked(r, ask, why)) { lost(slot, why); return {}; }
        auto me = std::make_shared<std::weak_ptr<Fetch>>();
        Fetch::Ear ear;
        ear.head = [=] { if (auto f = me->lock()) { Bytes b = headOf(f->answer()); b.str({}); emit(slot, ON_HEAD, 0, b); } };
        ear.sent = [=](uint64_t done, uint64_t all) { Bytes b; put64(b, done); put64(b, all); emit(slot, ON_SENT, 0, b); };
        ear.part = [=](const std::string &bytes, uint64_t got, uint64_t all) { Bytes b; put64(b, got); put64(b, all); b.str(bytes); emit(slot, ON_PART, 0, b); };
        ear.end = [=](const Failure *why) { if (why) lost(slot, *why); else emit(slot, ON_DONE); };
        auto f = fetch(std::move(ask), std::move(ear), why);
        if (!f) { lost(slot, why); return {}; }
        *me = f;
        return [f] { f->drop(); };
    });
}
}
