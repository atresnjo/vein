// Requests to a server, for the parts of this host that load something. http.cpp
#pragma once
#include "system.h"
#include <winhttp.h>

namespace vein::sys {

/// A web address, taken apart. What may not stand in one is escaped, and its server's name written in ASCII.
struct Address {
    std::string scheme, user, host; // `host` with the brackets of an IPv6 address; `user` as `name:password`
    std::string path, fragment;     // `path` with its query, from its "/"
    uint16_t port = 0;
    bool secure = false;

    std::string whole() const;
    bool sameServer(const Address &other) const;
    /// Where a link found here leads; nothing when that is not on the web.
    std::optional<Address> to(std::string_view link) const;
};
/// Nothing when `url` is none, or its scheme is neither `plain` nor `secure`.
std::optional<Address> address(std::string_view url, std::string_view plain = "http", std::string_view secure = "https");

struct Ask {
    Address to;
    std::string verb;             // "" is GET, or POST with something to send
    Pairs headers;
    std::string body;
    std::wstring from, into;      // a file to send instead of `body`; one to save the answer of a status 2xx in
    uint32_t patience = 60000;    // milliseconds the server may stay silent
    bool follow = true;           // go where a redirect points
    bool whole = false;           // the body comes at the end, not in parts
    bool plain = false;           // no compression, which may keep the parts of a stream back
};
struct Answer {
    uint32_t status = 0;
    std::string url;              // after redirects
    Pairs headers;                // each name once
    /// "" when there is none; `name` in any case.
    std::string_view header(std::string_view name) const;
};

/// A request on its way. WinHTTP's threads fill it and the main thread empties it; everything here is for the main
/// thread, and what it hears comes there, never from within a call.
class Fetch {
public:
    struct Ear {
        std::function<void()> head;
        std::function<void(uint64_t done, uint64_t all)> sent;
        /// `bytes` is empty when they go to a file; `all` is 0 when nobody told.
        std::function<void(const std::string &bytes, uint64_t got, uint64_t all)> part;
        /// Null when it went well.
        std::function<void(const Failure *)> end;
    };
    virtual ~Fetch() = default;
    /// Once there is a head.
    virtual const Answer &answer() const = 0;
    /// With `whole`, at the end.
    virtual std::string &body() = 0;
    /// Ends as `CANCELLED`.
    virtual void cancel() = 0;
    /// Ends without another word.
    virtual void drop() = 0;
};
/// Sends it. It goes on by itself until it ends, whether or not anyone keeps it. Null, with the reason in `why`, when it
/// cannot begin.
std::shared_ptr<Fetch> fetch(Ask ask, Fetch::Ear ear, Failure &why);

/// The one session of the app, with the user's proxies.
HINTERNET webSession();
/// Another like it, for what cannot be set once a session is in use. The caller closes it, after what was opened with it.
HINTERNET newSession();
/// Adds the headers, and those that every request has. The error, or 0.
DWORD addHeaders(HINTERNET request, const Pairs &headers);
/// The headers to send for these: each name once, without what would break out of its line, and with who asks, in which
/// language. For the main thread.
Pairs tidyHeaders(const Pairs &headers, const Address &to);
/// The headers with the cookies the app has for that address. They stay between starts. Any thread. cookies.cpp
Pairs withCookies(Pairs headers, const Address &to);
/// Keeps those an answer of that address sets. Any thread.
void takeCookies(const Address &from, HINTERNET request);
/// Opens a request on a connection of its own. Both are closed by who asked, the request first.
DWORD openRequest(const Address &to, const std::string &verb, HINTERNET &connection, HINTERNET &request, HINTERNET session = webSession());
uint32_t statusOf(HINTERNET request);
/// Why a request ended. `secure` are the flags of WINHTTP_CALLBACK_STATUS_SECURE_FAILURE. For the main thread.
Failure webFailure(DWORD error, DWORD secure = 0);
}
