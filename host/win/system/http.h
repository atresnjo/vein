// Requests to a server, for the parts of this host that load something. http.blood does them.
#pragma once
#include "blood.h"
#include "system.h"
#include <atomic>

namespace vein::sys {

extern "C" {
/// http.blood. A text comes back as `Address::of` reads it.
bool VeinHttpAddress(const char *url, uint64_t length, const char *plain, uint64_t plainLength, const char *secure, uint64_t secureLength, OutText *out);
bool VeinHttpTo(const AddressGiven *from, const char *link, uint64_t length, OutText *out);
void VeinHttpWhole(const AddressGiven *address, OutText *out);
/// The request, which the caller releases; null with an outcome and its words in `why`.
IUnknown *VeinHttpFetch(const AskGiven *ask, FetchCalls *ear, OutText *why);
void VeinHttpCancel(IUnknown *fetch);
void VeinHttpDrop(IUnknown *fetch);
}

/// A web address, taken apart. What may not stand in one is escaped, and its server's name written in ASCII.
struct Address {
    std::string scheme, user, host; // `host` with the brackets of an IPv6 address; `user` as `name:password`
    std::string path, fragment;     // `path` with its query, from its "/"
    uint16_t port = 0;
    bool secure = false;

    std::string whole() const { std::string s; const auto g = given(); VeinHttpWhole(&g, out(s)); return s; }
    bool sameServer(const Address &o) const { return scheme == o.scheme && host == o.host && port == o.port; }
    /// Where a link found here leads; nothing when that is not on the web.
    std::optional<Address> to(std::string_view link) const { std::string s; const auto g = given(); return VeinHttpTo(&g, link.data(), link.size(), out(s)) ? of(s) : std::nullopt; }

    AddressGiven given() const {
        return {scheme.data(), scheme.size(), user.data(), user.size(), host.data(), host.size(), path.data(), path.size(), fragment.data(), fragment.size(), port, secure};
    }
    static std::optional<Address> of(const std::string &b) {
        Reader r{reinterpret_cast<const uint8_t *>(b.data()), reinterpret_cast<const uint8_t *>(b.data() + b.size())};
        Address a;
        a.scheme = r.str(); a.user = r.str(); a.host = r.str(); a.path = r.str(); a.fragment = r.str(); a.port = uint16_t(r.u32()); a.secure = r.flag();
        return a;
    }
};
/// Nothing when `url` is none, or its scheme is neither `plain` nor `secure`.
inline std::optional<Address> address(std::string_view url, std::string_view plain = "http", std::string_view secure = "https") {
    std::string s;
    return VeinHttpAddress(url.data(), url.size(), plain.data(), plain.size(), secure.data(), secure.size(), out(s)) ? Address::of(s) : std::nullopt;
}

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
    std::string_view header(std::string_view name) const { for (auto &h : headers) if (same(h.first, name)) return h.second; return {}; }
};

/// A request on its way. Everything here is for the main thread, and what it hears comes there, never from within a call.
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

namespace http {
/// What a request of http.blood tells: the ear, and what is kept of the answer. The request holds it until it ended.
struct Heard final : FetchCalls {
    Fetch::Ear ear;
    Answer all;
    std::string body;
    bool whole = false;
    std::atomic<ULONG> count{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override { *o = iid == __uuidof(IUnknown) || iid == __uuidof(FetchCalls) ? this : nullptr; if (*o) AddRef(); return *o ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG n = --count; if (!n) delete this; return n; }
    void STDMETHODCALLTYPE head(uint32_t status, const char *url, uint64_t n, const uint8_t *headers, uint64_t size) override {
        all.status = status;
        all.url.assign(url, n);
        Reader r{headers, headers + size};
        all.headers = takePairs(r);
        if (auto f = ear.head; f && !whole) f();
    }
    void STDMETHODCALLTYPE sent(uint64_t done, uint64_t of) override { if (auto f = ear.sent) f(done, of); }
    void STDMETHODCALLTYPE part(const uint8_t *b, uint64_t size, uint64_t got, uint64_t of) override { if (auto f = ear.part) f(std::string(reinterpret_cast<const char *>(b), size), got, of); }
    void STDMETHODCALLTYPE end(bool failed, uint32_t outcome, const char *words, uint64_t n, const uint8_t *b, uint64_t size) override {
        body.assign(reinterpret_cast<const char *>(b), size);
        auto f = std::move(ear.end);
        ear = {};
        if (!f) return;
        if (!failed) { f(nullptr); return; }
        const Failure why{int32_t(outcome), std::string(words, n)};
        f(&why);
    }
};
struct Going final : Fetch {
    Com<Heard> heard;
    Com<IUnknown> code;
    const Answer &answer() const override { return heard->all; }
    std::string &body() override { return heard->body; }
    void cancel() override { VeinHttpCancel(code.Get()); }
    void drop() override { heard->ear = {}; VeinHttpDrop(code.Get()); }
};
}
/// Sends it. It goes on by itself until it ends, whether or not anyone keeps it. Null, with the reason in `why`, when it
/// cannot begin.
inline std::shared_ptr<Fetch> fetch(Ask ask, Fetch::Ear ear, Failure &why) {
    Bytes headers;
    headers.u32(uint32_t(ask.headers.size()));
    for (auto &[name, value] : ask.headers) { headers.str(name); headers.str(value); }
    const AskGiven given{ask.to.given(), ask.verb.data(), ask.verb.size(), reinterpret_cast<const uint8_t *>(headers.b.data()), headers.b.size(),
                         reinterpret_cast<const uint8_t *>(ask.body.data()), ask.body.size(), ask.from.data(), ask.from.size(), ask.into.data(), ask.into.size(),
                         ask.patience, ask.follow, ask.whole, ask.plain};
    auto f = std::make_shared<http::Going>();
    f->heard.Attach(new http::Heard);
    f->heard->ear = std::move(ear);
    f->heard->whole = ask.whole;
    f->heard->all.url = ask.to.whole();
    std::string failed;
    f->code.Attach(VeinHttpFetch(&given, f->heard.Get(), out(failed)));
    if (f->code) return f;
    Reader r{reinterpret_cast<const uint8_t *>(failed.data()), reinterpret_cast<const uint8_t *>(failed.data() + failed.size())};
    why.outcome = int32_t(r.u32());
    why.words = std::string(r.str());
    return nullptr;
}
}
