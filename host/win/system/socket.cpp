// WebSockets, through WinHTTP, and server-sent events, which are requests that do not end. Both live as long as their
// source.
#include "http.h"
#include "network.h"
#include <mstcpip.h>

namespace vein::sys {

namespace {
enum : uint32_t { ON_OPEN = 3210, ON_WORDS, ON_BYTES, ON_CLOSED, ON_BROKEN, ON_STREAM = 3220, ON_EVENT, ON_STREAM_LOST };
constexpr size_t LARGEST = 8 << 20;     // of a message that comes
constexpr uint32_t OPENING = 30000, LEAVING = 10000;
constexpr uint16_t NORMAL = 1000, NO_CODE = 1005;

// ---- WebSocket

/// All of it happens on the main thread, which WinHTTP's threads tell what is done. What WinHTTP reads and writes lies
/// here, and each handle holds this until it is gone.
///
/// WinHTTP answers pings by itself, but neither lets us send one nor tells of a pong. So a socket that is to notice when the
/// network went away has the connection below it ask: TCP's keep-alive waits as long and gives up as fast as the app
/// says, and any computer answers it.
class Socket : public std::enable_shared_from_this<Socket> {
public:
    explicit Socket(uint32_t slot) : slot(slot) {}
    ~Socket() { letGo(own); }

    void start(Reader &r) {
        const auto url = r.str();
        const Pairs headers = takePairs(r);
        r.u32(); // `again`
        every = r.u32();
        patience = r.u32();
        if (!patience) patience = 10000;
        offline(); // to know it when this fails
        const auto to = address(url, "ws", "wss");
        if (!to) { lost({FAILED, "not a socket's address: " + std::string(url)}); return; }
        limit = Later(OPENING, [me = weak_from_this()] { if (auto s = me.lock()) s->lost({TIMED_OUT, "the server did not answer"}); });
        if (DWORD e = begin(*to, headers)) lost(webFailure(e));
    }
    /// `bytes` waits while it is not open yet.
    void send(bool binary, std::string_view bytes) {
        if (over || asked) return;
        waiting.push_back({binary, std::string(bytes)});
        drain();
    }
    void close(uint32_t code, std::string_view reason) {
        if (over || asked) return;
        asked = true;
        askedCode = uint16_t(code ? code : NORMAL);
        // As much as fits into the frame, and no half letter.
        if (reason.size() > WINHTTP_WEB_SOCKET_MAX_CLOSE_REASON_LENGTH) {
            size_t n = WINHTTP_WEB_SOCKET_MAX_CLOSE_REASON_LENGTH;
            while (n && (uint8_t(reason[n]) & 0xc0) == 0x80) n--;
            reason = reason.substr(0, n);
        }
        askedReason = reason;
        if (open) drain(); else closed(askedCode, askedReason);
    }
    /// Nobody listens any more. What is on its way still goes, then the other side hears that this was all.
    void leave() {
        if (over) return;
        over = true;
        waiting.clear();
        goodbye(NORMAL);
    }

private:
    struct Holder { std::shared_ptr<Socket> me; bool upgraded; };
    struct Message { bool binary; std::string bytes; };

    const uint32_t slot;
    Address server;
    uint32_t every = 0, patience = 0;
    HINTERNET own = nullptr;             // a session, for one that asks for signs of life
    HINTERNET connection = nullptr, request = nullptr, socket = nullptr;
    bool open = false;
    bool over = false;                   // nothing more is told
    bool sending = false, saying = false; // `onWay` is; so is the end
    bool asked = false, said = false;    // the app closes it; the other side was told
    uint16_t askedCode = 0;
    std::string askedReason;
    std::deque<Message> waiting;
    std::string onWay, room, message;    // what is written; what is read, and the message it belongs to
    DWORD_PTR context = 0;               // the request's
    DWORD secure = 0;
    int resends = 0;
    double heard = 0;
    Later limit;                         // for opening, and for the answer to the end

    // ---- Opening

    DWORD begin(const Address &to, const Pairs &headers) {
        server = to;
        if (every) {
            // Only a session has it, and only until something is opened with it. Windows asks ten times before it gives up.
            tcp_keepalive ask{1, every, std::max(patience / 10, 1u)};
            own = newSession();
            if (own && !WinHttpSetOption(own, WINHTTP_OPTION_TCP_KEEPALIVE, &ask, sizeof ask)) log("a socket cannot ask for a sign of life: %lu", GetLastError());
        }
        if (DWORD e = openRequest(to, "GET", connection, request, own ? own : webSession())) return e;
        auto holder = std::make_unique<Holder>(Holder{shared_from_this(), false});
        context = reinterpret_cast<DWORD_PTR>(holder.get());
        if (WinHttpSetStatusCallback(request, tell, TOLD, 0) == WINHTTP_INVALID_STATUS_CALLBACK || !WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context)) {
            const DWORD e = GetLastError();
            WinHttpSetStatusCallback(request, nullptr, 0, 0);
            return e;
        }
        holder.release(); // until the handle is gone
        DWORD old = 0; // only the first version of HTTP can become a socket
        WinHttpSetOption(request, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &old, sizeof old);
        if (!WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) return GetLastError();
        if (DWORD e = addHeaders(request, withCookies(tidyHeaders(headers, to), to))) return e;
        return WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, context) ? 0 : GetLastError();
    }
    void answered() {
        takeCookies(server, request);
        if (const uint32_t status = statusOf(request); status != HTTP_STATUS_SWITCH_PROTOCOLS) { lost({FAILED, "no socket, but status " + std::to_string(status)}); return; }
        auto *holder = new Holder{shared_from_this(), true};
        socket = WinHttpWebSocketCompleteUpgrade(request, reinterpret_cast<DWORD_PTR>(holder));
        if (!socket) { const DWORD e = GetLastError(); delete holder; lost(webFailure(e)); return; }
        WinHttpSetStatusCallback(socket, tell, TOLD, 0);
        letGo(request);
        letGo(connection);
        if (every) {
            DWORD ms = std::max<DWORD>(every, WINHTTP_WEB_SOCKET_MIN_KEEPALIVE_VALUE);
            WinHttpSetOption(socket, WINHTTP_OPTION_WEB_SOCKET_KEEPALIVE_INTERVAL, &ms, sizeof ms);
        }
        limit.stop();
        open = true;
        heard = now();
        room.resize(64 << 10);
        emit(slot, ON_OPEN);
        if (over) return;
        receive();
        drain();
    }

    // ---- What WinHTTP tells, from its threads to the main one

    static constexpr DWORD TOLD = WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE
                                | WINHTTP_CALLBACK_STATUS_CLOSE_COMPLETE | WINHTTP_CALLBACK_STATUS_SHUTDOWN_COMPLETE;
    static void CALLBACK tell(HINTERNET, DWORD_PTR context, DWORD what, void *info, DWORD length) {
        if (!context) return;
        auto *holder = reinterpret_cast<Holder *>(context);
        if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
            // Its end is the main thread's too, where the timer lives.
            post([me = std::move(holder->me)] {});
            delete holder;
            return;
        }
        // What `info` points to is WinHTTP's, and only for now.
        auto to = [&](auto then) { post([me = holder->me, then] { then(*me); }); };
        if (what == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE) {
            if (DWORD flags = 0; info && length >= sizeof flags) { memcpy(&flags, info, sizeof flags); to([flags](Socket &s) { s.secure |= flags; }); }
        } else if (!holder->upgraded) switch (what) {
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
                to([](Socket &s) { if (!s.over && s.request && !WinHttpReceiveResponse(s.request, nullptr)) s.lost(webFailure(GetLastError(), s.secure)); });
                break;
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: to([](Socket &s) { if (!s.over && s.request) s.answered(); }); break;
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: {
                const DWORD e = info ? static_cast<WINHTTP_ASYNC_RESULT *>(info)->dwError : ERROR_WINHTTP_INTERNAL_ERROR;
                to([e](Socket &s) {
                    if (s.over || !s.request) return;
                    // It has to prove who it is to a proxy or the server, and asks once more.
                    if (e == ERROR_WINHTTP_RESEND_REQUEST && s.resends++ < 5 && WinHttpSendRequest(s.request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, s.context)) return;
                    s.lost(webFailure(e, s.secure));
                });
                break;
            }
        } else switch (what) {
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
                if (info) { const auto status = *static_cast<WINHTTP_WEB_SOCKET_STATUS *>(info); to([status](Socket &s) { s.came(status.eBufferType, status.dwBytesTransferred); }); }
                break;
            case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE: to([](Socket &s) { s.wrote(); }); break;
            case WINHTTP_CALLBACK_STATUS_SHUTDOWN_COMPLETE: break; // the other side answers with its own end
            case WINHTTP_CALLBACK_STATUS_CLOSE_COMPLETE: to([](Socket &s) { s.letGo(s.socket); }); break;
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
                if (info) { const auto result = *static_cast<WINHTTP_WEB_SOCKET_ASYNC_RESULT *>(info); to([result](Socket &s) { s.broke(result.Operation, result.AsyncResult.dwError); }); }
                break;
        }
    }
    // ---- Open

    static DWORD wrong(DWORD e) { return e == ERROR_IO_PENDING ? 0 : e; }
    void receive() {
        // Where it would write what is told in the callback instead.
        static DWORD n;
        static WINHTTP_WEB_SOCKET_BUFFER_TYPE kind;
        if (DWORD e = wrong(WinHttpWebSocketReceive(socket, room.data(), DWORD(room.size()), &n, &kind))) broke(WINHTTP_WEB_SOCKET_RECEIVE_OPERATION, e);
    }
    void came(WINHTTP_WEB_SOCKET_BUFFER_TYPE kind, DWORD n) {
        if (over || !socket) return;
        heard = now();
        if (kind == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
            USHORT code = 0;
            char reason[WINHTTP_WEB_SOCKET_MAX_CLOSE_REASON_LENGTH];
            DWORD length = 0;
            if (WinHttpWebSocketQueryCloseStatus(socket, &code, reason, sizeof reason, &length)) { code = 0; length = 0; }
            closed(code ? code : NO_CODE, {reason, length});
            return;
        }
        if (message.size() + n > LARGEST) { lost({FAILED, "a message of more than 8 MB"}); return; }
        message.append(room.data(), n);
        const bool words = kind == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
        if (words || kind == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
            emit(slot, words ? ON_WORDS : ON_BYTES, 0, std::exchange(message, {}));
            if (over) return;
        }
        receive(); // only now, so that a busy app slows the other side down
    }
    void drain() {
        if (!open || sending || !socket) return;
        if (!waiting.empty()) {
            const auto kind = waiting.front().binary ? WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE : WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
            onWay = std::move(waiting.front().bytes);
            waiting.pop_front();
            sending = true;
            if (DWORD e = wrong(WinHttpWebSocketSend(socket, kind, onWay.empty() ? nullptr : onWay.data(), DWORD(onWay.size())))) broke(WINHTTP_WEB_SOCKET_SEND_OPERATION, e);
        } else if (asked && !said) {
            said = true;
            // What it still sends arrives, its own end at last. One that does not answer is not waited for.
            limit = Later(LEAVING, [me = weak_from_this()] { if (auto s = me.lock()) s->closed(s->askedCode, s->askedReason); });
            if (DWORD e = wrong(WinHttpWebSocketShutdown(socket, askedCode, askedReason.empty() ? nullptr : askedReason.data(), DWORD(askedReason.size()))))
                broke(WINHTTP_WEB_SOCKET_SHUTDOWN_OPERATION, e);
        }
    }
    void wrote() {
        sending = false;
        if (over) goodbye(NORMAL); else drain();
    }
    void broke(WINHTTP_WEB_SOCKET_OPERATION what, DWORD error) {
        if (over) {
            // Saying goodbye ends what is read, which is no news.
            if (what != WINHTTP_WEB_SOCKET_RECEIVE_OPERATION) letGo(socket);
            return;
        }
        if (said) { closed(askedCode, askedReason); return; }
        if (every && now() - heard >= every) { lost({TIMED_OUT, "the other side does not answer"}); return; }
        lost(webFailure(error, secure));
    }

    // ---- The end

    void lost(const Failure &why) {
        if (over) return;
        end();
        // Without this what never opened would stay, and with it all of this.
        letGo(request);
        letGo(connection);
        letGo(socket);
        Bytes b;
        b.u32(uint32_t(why.outcome)); b.str(why.words.empty() ? "the connection ended" : why.words);
        emit(slot, ON_BROKEN, 0, b);
    }
    void closed(uint16_t code, std::string_view reason) {
        if (over) return;
        end();
        Bytes b;
        b.u32(code); b.str(reason);
        goodbye(code == NO_CODE ? NORMAL : code);
        emit(slot, ON_CLOSED, 0, b);
    }
    void end() {
        over = true;
        limit.stop();
        message.clear();
    }
    /// Ends the connection in good order when it can, and then lets go of it.
    void goodbye(uint16_t code) {
        letGo(request);
        letGo(connection);
        if (!socket || saying) return;
        limit = Later(LEAVING, [me = weak_from_this()] { if (auto s = me.lock()) s->letGo(s->socket); });
        if (sending) return; // `wrote` comes here again
        saying = true;
        if (wrong(WinHttpWebSocketClose(socket, code, nullptr, 0))) letGo(socket);
    }
    static void letGo(HINTERNET &h) { if (h) WinHttpCloseHandle(std::exchange(h, nullptr)); }
};

auto &named() { static auto &all = *new std::map<std::string, std::weak_ptr<Socket>, std::less<>>; return all; }
std::shared_ptr<Socket> socketOf(Reader &r) { auto i = named().find(r.str()); return i == named().end() ? nullptr : i->second.lock(); }

// ---- Server-sent events

/// Reads a stream of events, and asks again when it broke, for what comes after the last one it had.
class Events : public std::enable_shared_from_this<Events> {
public:
    explicit Events(uint32_t slot) : slot(slot) {}

    void start(Reader &r) {
        const auto url = r.str();
        ask.headers = takePairs(r);
        const auto to = address(url);
        if (!to) { lost({FAILED, "not a web address: " + std::string(url)}, false); return; }
        ask.to = *to;
        ask.patience = 86400000; // a quiet stream is not a dead one
        ask.plain = true;
        auto &all = ask.headers;
        all.erase(std::remove_if(all.begin(), all.end(), [](auto &h) { return same(h.first, "Accept") || same(h.first, "Cache-Control"); }), all.end());
        all.emplace_back("Accept", "text/event-stream");
        all.emplace_back("Cache-Control", "no-cache");
        stream();
    }
    void leave() {
        over = true;
        again.stop();
        if (auto f = std::exchange(request, nullptr)) f->drop();
    }

private:
    const uint32_t slot;
    Ask ask;
    std::shared_ptr<Fetch> request;
    Later again;
    uint32_t retry = 3000;
    bool over = false;
    bool afterReturn = false, begun = false; // the last byte was a "\r"; the first line was read
    std::string line, data, name, last;      // the line that is read; the event it belongs to; the last event's id

    void stream() {
        line.clear(); data.clear(); name.clear();
        afterReturn = begun = false;
        Ask now = ask;
        if (!last.empty()) {
            now.headers.erase(std::remove_if(now.headers.begin(), now.headers.end(), [](auto &h) { return same(h.first, "Last-Event-ID"); }), now.headers.end());
            now.headers.emplace_back("Last-Event-ID", last);
        }
        Fetch::Ear ear;
        ear.head = [me = weak_from_this()] { if (auto s = me.lock()) s->head(); };
        ear.part = [me = weak_from_this()](const std::string &bytes, uint64_t, uint64_t) { if (auto s = me.lock()) s->read(bytes); };
        ear.end = [me = weak_from_this()](const Failure *why) { if (auto s = me.lock()) s->lost(why ? *why : Failure{FAILED, "the server ended the stream"}, true); };
        Failure why;
        request = fetch(std::move(now), std::move(ear), why);
        if (!request) lost(why, false);
    }
    void head() {
        if (over || !request) return;
        const auto &a = request->answer();
        auto kind = lower(a.header("Content-Type"));
        kind = kind.substr(0, kind.find_first_of("; ,"));
        // Any other answer ends the stream for good.
        if (a.status != 200 || kind != "text/event-stream") lost({FAILED, "no event stream, but status " + std::to_string(a.status)}, false);
        else emit(slot, ON_STREAM);
    }
    void lost(const Failure &why, bool comesBack) {
        if (over) return;
        if (auto f = std::exchange(request, nullptr)) f->drop();
        over = !comesBack;
        if (comesBack) again = Later(retry, [me = weak_from_this()] { if (auto s = me.lock(); s && !s->over) s->stream(); });
        Bytes b;
        b.u32(uint32_t(why.outcome)); b.u32(comesBack ? retry : 0); b.str(why.words);
        emit(slot, ON_STREAM_LOST, 0, b);
    }

    void read(std::string_view bytes) {
        while (!over) {
            const size_t end = bytes.find_first_of("\r\n");
            const bool half = afterReturn && line.empty() && end == 0 && bytes[0] == '\n'; // the second half of "\r\n"
            if (!bytes.empty()) afterReturn = false;
            line += bytes.substr(0, end);
            if (end == bytes.npos) return;
            afterReturn = bytes[end] == '\r';
            bytes.remove_prefix(end + 1);
            if (!half) readLine(std::exchange(line, {}));
        }
    }
    void readLine(std::string_view s) {
        if (!std::exchange(begun, true) && s.substr(0, 3) == "\xef\xbb\xbf") s.remove_prefix(3);
        if (s.empty()) { event(); return; }
        const size_t colon = s.find(':');
        const auto field = s.substr(0, colon);
        auto value = colon == s.npos ? std::string_view() : s.substr(colon + 1);
        if (!value.empty() && value[0] == ' ') value.remove_prefix(1);
        if (field == "data") { data += value; data += '\n'; }
        else if (field == "event") name = value;
        else if (field == "id") { if (value.find('\0') == value.npos) last = value; }
        else if (field == "retry") {
            uint32_t ms = 0;
            for (char c : value) { if (c < '0' || c > '9') return; ms = std::min(ms * 10 + uint32_t(c - '0'), 86400000u); }
            if (ms) retry = ms;
        }
    }
    /// An empty line ends an event.
    void event() {
        const std::string all = std::exchange(data, {}), kind = std::exchange(name, {});
        if (all.empty()) return;
        Bytes b;
        b.str(kind.empty() ? "message" : kind); b.str(last);
        b.str(std::string_view(all).substr(0, all.size() - 1)); // without the last line's end
        emit(slot, ON_EVENT, 0, b);
    }
};
}

VEIN_LOAD {
    onSource("socket", [](uint32_t slot, Reader r) -> Stop {
        const std::string key(r.str());
        auto me = std::make_shared<Socket>(slot);
        named()[key] = me; // before it starts: what the app sends when it hears of it finds it
        me->start(r);
        return [me, key] {
            me->leave();
            if (auto i = named().find(key); i != named().end() && i->second.lock() == me) named().erase(i);
        };
    });
    onCall("socket.send", [](uint32_t, Reader r) {
        auto me = socketOf(r);
        const bool binary = r.flag();
        if (me) me->send(binary, r.data());
    });
    onCall("socket.close", [](uint32_t, Reader r) {
        auto me = socketOf(r);
        const uint32_t code = r.u32();
        if (me) me->close(code, r.str());
    });
    onSource("events", [](uint32_t slot, Reader r) -> Stop {
        auto me = std::make_shared<Events>(slot);
        me->start(r);
        return [me] { me->leave(); };
    });
}
}
