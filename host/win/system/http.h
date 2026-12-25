// Requests to a server, for the C++ of this host that loads something: picture/web.cpp and socket.cpp. The Blood is http_win.blood and
// address.blood; the bodies are in flat.cpp.
#pragma once
#include "blood.h"
#include "system.h"
#include <winhttp.h>

namespace vein::sys {
extern "C" {
/// An address taken apart, for `Address`; false when it is none, or on neither of the two schemes. The second is where a link leads.
bool VeinWebAddress(const char *url, uint64_t length, const char *plain, uint64_t plainLength, const char *secure, uint64_t secureLength, OutText *out);
bool VeinWebLink(const char *url, uint64_t length, const char *link, uint64_t linkLength, OutText *out);
/// `headers` as `takePairs` reads them, and the same way back.
void VeinWebTidy(const uint8_t *headers, uint64_t size, const char *user, uint64_t length, OutText *out);
void VeinWithCookies(const uint8_t *headers, uint64_t size, const char *host, uint64_t hostLength, const char *path, uint64_t pathLength, bool secure, OutText *out);
void VeinTakeCookies(HINTERNET request, const char *host, uint64_t hostLength, const char *path, uint64_t pathLength, bool secure);
DWORD VeinWebAddHeaders(HINTERNET request, const uint8_t *headers, uint64_t size);
uint32_t VeinWebStatus(HINTERNET request);
HINTERNET VeinWebSession(bool another);
DWORD VeinWebOpen(const char *host, uint64_t length, uint32_t port, const char *path, uint64_t pathLength, bool secure, HINTERNET session, HINTERNET *connection, HINTERNET *request);
int32_t VeinWebFailure(DWORD error, DWORD secure, OutText *words);
/// Tells `VeinWebTold`, with `id`. The caller releases it; null, and why, when it cannot begin.
IUnknown *VeinWebFetch(const uint8_t *asked, uint64_t size, uint64_t id, int32_t *outcome, OutText *words);
void VeinWebDrop(IUnknown *fetch);
}

/// A web address, taken apart. What may not stand in one is escaped, and its server's name written in ASCII.
struct Address {
    std::string scheme, user, host; // `host` with the brackets of an IPv6 address; `user` as `name:password`
    std::string path, fragment;     // `path` with its query, from its "/"
    uint16_t port = 0;
    bool secure = false;

    std::string whole() const;
    /// Where a link found here leads; nothing when that is not on the web.
    std::optional<Address> to(std::string_view link) const;
};
/// Nothing when `url` is none, or its scheme is neither `plain` nor `secure`.
std::optional<Address> address(std::string_view url, std::string_view plain = "http", std::string_view secure = "https");

struct Ask {
    Address to;
    Pairs headers;
    uint32_t patience = 60000;    // milliseconds the server may stay silent
    bool follow = true;           // go where a redirect points
    bool plain = false;           // no compression, which may keep the parts of a stream back
};
struct Answer {
    uint32_t status = 0;
    std::string url;              // after redirects
    Pairs headers;                // each name once
    /// "" when there is none; `name` in any case.
    std::string_view header(std::string_view name) const;
};

/// A request on its way. Everything here is for the main thread, and what it hears comes there, never from within a call.
class Fetch {
public:
    struct Ear {
        std::function<void()> head;
        /// `all` is 0 when nobody told.
        std::function<void(const std::string &bytes, uint64_t got, uint64_t all)> part;
        /// Null when it went well.
        std::function<void(const Failure *)> end;
    };
    /// Once there is a head.
    const Answer &answer() const { return all; }
    /// Ends without another word.
    void drop();

    // For flat.cpp.
    uint64_t id = 0;
    Ear ear;
    Answer all;
    Com<IUnknown> code;
};
/// Sends it. It goes on by itself until it ends, whether or not anyone keeps it. Null, with the reason in `why`, when it
/// cannot begin.
std::shared_ptr<Fetch> fetch(Ask ask, Fetch::Ear ear, Failure &why);

/// The one session of the app, with the user's proxies.
inline HINTERNET webSession() { return VeinWebSession(false); }
/// Another like it, for what cannot be set once a session is in use. The caller closes it, after what was opened with it.
inline HINTERNET newSession() { return VeinWebSession(true); }
/// Adds the headers, and those that every request has. The error, or 0.
DWORD addHeaders(HINTERNET request, const Pairs &headers);
/// The headers to send for these: each name once, without what would break out of its line, and with who asks, in which
/// language. For the main thread.
Pairs tidyHeaders(const Pairs &headers, const Address &to);
/// The headers with the cookies the app has for that address. They stay between starts. Any thread.
Pairs withCookies(const Pairs &headers, const Address &to);
/// Keeps those an answer of that address sets. Any thread.
inline void takeCookies(const Address &from, HINTERNET request) { VeinTakeCookies(request, from.host.data(), from.host.size(), from.path.data(), from.path.size(), from.secure); }
/// Opens a GET on a connection of its own. Both are closed by who asked, the request first.
inline DWORD openRequest(const Address &to, HINTERNET &connection, HINTERNET &request, HINTERNET session) {
    return VeinWebOpen(to.host.data(), to.host.size(), to.port, to.path.data(), to.path.size(), to.secure, session, &connection, &request);
}
inline uint32_t statusOf(HINTERNET request) { return VeinWebStatus(request); }
/// Why a request ended. `secure` are the flags of WINHTTP_CALLBACK_STATUS_SECURE_FAILURE. For the main thread.
inline Failure webFailure(DWORD error, DWORD secure = 0) { Failure f; f.outcome = VeinWebFailure(error, secure, out(f.words)); return f; }
}
