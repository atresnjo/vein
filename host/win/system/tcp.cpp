// TCP connections. Each lives as long as its source.
//
// Winsock tells a window of each connection when it can read or write, so all of it but looking up the name happens on the
// main thread, and what was still to be told goes with the window.
#define _WINSOCK_DEPRECATED_NO_WARNINGS // WSAAsyncSelect: with its other way each connection would need a thread that waits
#include "network.h"
#pragma comment(lib, "ws2_32.lib")

namespace vein::sys {

namespace {
enum : uint32_t { ON_OPEN = 6900, ON_DATA, ON_END, ON_CLOSED, ON_LOST };
constexpr size_t ONCE = 1 << 20, WAIT = 4 << 20;
constexpr uint32_t MOST = 32, PATIENCE = 30; // connections; seconds
constexpr uint32_t STAGGER = 250;            // milliseconds until the next address is tried beside the one before
constexpr UINT HEARD = WM_APP + 1;

struct Place { int family; int length; sockaddr_storage at; };

/// How it went with an error of Winsock's.
Failure socketFailure(DWORD e) {
    Failure f = failure(e);
    if (e == WSAEACCES) f.outcome = DENIED;
    else if (e == WSAEHOSTUNREACH && offline()) f.outcome = OFFLINE;
    return f;
}

class Tcp : public std::enable_shared_from_this<Tcp> {
public:
    explicit Tcp(uint32_t slot) : slot(slot) {}

    void start(std::string_view address, uint32_t port) {
        opened++;
        offline(); // to know it when this fails
        if (address.size() > 1 && address.front() == '[' && address.back() == ']') address = address.substr(1, address.size() - 2);
        if (address.empty() || !port || port > 65535) { lost({FAILED, "not an address: " + std::string(address) + ":" + std::to_string(port)}); return; }
        if (opened > MOST) { lost({FAILED, std::to_string(MOST) + " connections are open already"}); return; }
        static const int wrong = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d); }();
        if (wrong) { lost(socketFailure(DWORD(wrong))); return; }
        ear = window();
        if (!ear) { lost(failureNow()); return; }
        limit = Later(PATIENCE * 1000, [me = weak_from_this()] { if (auto t = me.lock()) t->lost({TIMED_OUT, "the server did not answer"}); });
        aside([me = weak_from_this(), name = wide(address), service = std::to_wstring(port)] {
            ADDRINFOW want{}, *found = nullptr;
            want.ai_family = AF_UNSPEC;
            want.ai_socktype = SOCK_STREAM;
            want.ai_protocol = IPPROTO_TCP;
            const int e = GetAddrInfoW(name.c_str(), service.c_str(), &want, &found);
            std::vector<Place> all;
            for (auto *one = e ? nullptr : found; one; one = one->ai_next) {
                if (one->ai_addrlen > sizeof(sockaddr_storage)) continue;
                Place p{one->ai_family, int(one->ai_addrlen), {}};
                memcpy(&p.at, one->ai_addr, one->ai_addrlen);
                all.push_back(p);
            }
            if (found) FreeAddrInfoW(found);
            post([me, e, all = std::move(all)]() mutable { if (auto t = me.lock()) t->resolved(e, std::move(all)); });
        });
    }
    void send(uint32_t request, std::string_view bytes) {
        const char *no = over ? "the connection is closed" : saidEnd ? "nothing can be sent after the end" : bytes.size() > ONCE ? "more than 1 MB at once" : waits + bytes.size() > WAIT ? "more than 4 MB wait to be sent" : nullptr;
        if (no) { reply(request, FAILED, no); return; }
        if (bytes.empty()) { reply(request, DONE); return; }
        waits += bytes.size();
        waiting.push_back({request, std::string(bytes)});
        drain();
    }
    /// Says that nothing more comes, after what waits.
    void finish() {
        if (over || saidEnd) return;
        saidEnd = true;
        drain();
    }
    void hold(bool on) {
        held = on;
        read();
    }
    void close() {
        if (over) return;
        stop();
        emit(slot, ON_CLOSED);
    }
    void stop() {
        if (over) return;
        over = true;
        opened--;
        limit.stop(); beside.stop(); pause.stop();
        for (SOCKET one : trying) closesocket(one);
        trying.clear();
        if (socket != INVALID_SOCKET) closesocket(std::exchange(socket, INVALID_SOCKET));
        if (ear) DestroyWindow(std::exchange(ear, nullptr));
        waits = 0;
        for (auto &one : std::exchange(waiting, {})) reply(one.request, CANCELLED, "the connection was closed");
    }

private:
    struct Out { uint32_t request; std::string bytes; size_t at = 0; };

    static inline uint32_t opened = 0;
    const uint32_t slot;
    HWND ear = nullptr;
    SOCKET socket = INVALID_SOCKET;
    bool open = false, over = false;
    bool held = false, reading = false, closing = false; // the last: the other side is gone, and what it left is still here
    bool heardEnd = false, saidEnd = false, finished = false;
    std::deque<Out> waiting;
    size_t waits = 0;                 // bytes
    std::vector<Place> places;        // still to try
    std::vector<SOCKET> trying;
    DWORD error = 0;                  // of the addresses that failed, the one that says most
    Later limit, beside, pause;

    HWND window() {
        static const bool made = [] {
            WNDCLASSEXW c{sizeof c};
            c.lpfnWndProc = hear; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"VeinTcp";
            return RegisterClassExW(&c) != 0;
        }();
        HWND h = made ? CreateWindowExW(0, L"VeinTcp", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr) : nullptr;
        if (h) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        return h;
    }
    static LRESULT CALLBACK hear(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto *t = reinterpret_cast<Tcp *>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (m != HEARD || !t) return DefWindowProcW(h, m, w, l);
        auto me = t->shared_from_this();
        if (!me->over) me->told(SOCKET(w), WSAGETSELECTEVENT(l), WSAGETSELECTERROR(l));
        return 0;
    }
    void told(SOCKET from, int what, int e) {
        if (what == FD_CONNECT) { connected(from, e); return; }
        if (from != socket) return;
        if (what == FD_WRITE) { drain(); return; }
        if (what == FD_CLOSE) closing = true;
        soon();
    }

    // ---- Connecting: address after address, a new one beside those that do not answer soon

    void resolved(int e, std::vector<Place> all) {
        if (over) return;
        if (e || all.empty()) { lost({offline() ? OFFLINE : FAILED, "the name was not found (" + std::to_string(e) + ")"}); return; }
        // In the order of the system, but the two kinds of address in turn: one of them may lead nowhere.
        std::deque<Place> first, other;
        for (auto &p : all) (p.family == all[0].family ? first : other).push_back(p);
        for (; !first.empty() || !other.empty(); first.swap(other)) if (!first.empty()) { places.push_back(first.front()); first.pop_front(); }
        std::reverse(places.begin(), places.end()); // the next one last
        attempt();
    }
    void attempt() {
        beside.stop();
        while (!places.empty()) {
            const Place p = places.back();
            places.pop_back();
            SOCKET one = WSASocketW(p.family, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
            if (one == INVALID_SOCKET) { failed(WSAGetLastError()); continue; }
            // How long the other side may leave what was sent unanswered.
            const DWORD most = PATIENCE;
            setsockopt(one, IPPROTO_TCP, TCP_MAXRT, reinterpret_cast<const char *>(&most), sizeof most);
            if (WSAAsyncSelect(one, ear, HEARD, FD_CONNECT | FD_READ | FD_WRITE | FD_CLOSE)
                || (connect(one, reinterpret_cast<const sockaddr *>(&p.at), p.length) && WSAGetLastError() != WSAEWOULDBLOCK)) {
                failed(WSAGetLastError());
                closesocket(one);
                continue;
            }
            trying.push_back(one);
            if (!places.empty()) beside = Later(STAGGER, [me = weak_from_this()] { if (auto t = me.lock(); t && !t->over && !t->open) t->attempt(); });
            return;
        }
        if (trying.empty()) lost(socketFailure(error));
    }
    void failed(int e) {
        // That one kind of address has no way out says less than that a server refused.
        if (!error || error == WSAENETUNREACH || error == WSAEHOSTUNREACH || error == WSAEAFNOSUPPORT) error = DWORD(e);
    }
    void connected(SOCKET one, int e) {
        auto i = std::find(trying.begin(), trying.end(), one);
        if (open || i == trying.end()) return;
        trying.erase(i);
        if (e) { failed(e); closesocket(one); attempt(); return; }
        for (SOCKET late : trying) closesocket(late);
        trying.clear();
        places.clear();
        limit.stop(); beside.stop();
        socket = one;
        open = true;
        emit(slot, ON_OPEN);
        drain();
        read();
    }

    // ---- Reading: one piece, and the next once the app has handled it

    void soon() {
        // What Winsock posts comes before the user's keys and before drawing: a stream without a pause makes way for them.
        if (HIWORD(GetQueueStatus(QS_INPUT | QS_PAINT | QS_TIMER))) later(); else read();
    }
    void later() { pause = Later(1, [me = weak_from_this()] { if (auto t = me.lock()) t->read(); }); }
    void read() {
        if (!open || over || held || heardEnd || reading) return;
        static std::string &room = *new std::string(ONCE, 0);
        const int n = recv(socket, room.data(), int(room.size()), 0);
        if (n > 0) {
            reading = true;
            emit(slot, ON_DATA, 0, {room.data(), size_t(n)});
            reading = false;
            // Reading has Winsock tell of more, but of the end it told already.
            if (closing && !over) later();
        } else if (n < 0) {
            if (const int e = WSAGetLastError(); e != WSAEWOULDBLOCK) lost(socketFailure(DWORD(e)));
        } else {
            heardEnd = true;
            emit(slot, ON_END);
            done();
        }
    }

    // ---- Writing

    void drain() {
        if (!open) return;
        while (!over && !waiting.empty()) {
            auto &one = waiting.front();
            const int n = ::send(socket, one.bytes.data() + one.at, int(one.bytes.size() - one.at), 0);
            if (n < 0) {
                const int e = WSAGetLastError();
                if (e == WSAEWOULDBLOCK) return; // Winsock tells when there is room
                const Failure why = socketFailure(DWORD(e));
                const uint32_t request = one.request;
                waiting.pop_front();
                reply(request, why.outcome, why.words);
                lost(why);
                return;
            }
            one.at += size_t(n);
            if (one.at < one.bytes.size()) continue;
            const uint32_t request = one.request;
            waits -= one.bytes.size();
            waiting.pop_front();
            reply(request, DONE); // may send more, or close
        }
        if (over || !saidEnd || finished) return;
        if (shutdown(socket, SD_SEND)) { lost(socketFailure(DWORD(WSAGetLastError()))); return; }
        finished = true;
        done();
    }

    // ---- The end

    /// Closes once both sides said all they had.
    void done() { if (heardEnd && finished) close(); }
    void lost(const Failure &why) {
        if (over) return;
        stop();
        Bytes b;
        b.u32(uint32_t(why.outcome)); b.str(why.words);
        emit(slot, ON_LOST, 0, b);
    }
};

auto &named() { static auto &all = *new std::map<std::string, std::weak_ptr<Tcp>, std::less<>>; return all; }
std::shared_ptr<Tcp> tcpOf(Reader &r) { auto i = named().find(r.str()); return i == named().end() ? nullptr : i->second.lock(); }
}

VEIN_LOAD {
    onSource("tcp", [](uint32_t slot, Reader r) -> Stop {
        const std::string key(r.str());
        const auto host = r.str();
        const uint32_t port = r.u32();
        auto me = std::make_shared<Tcp>(slot);
        named()[key] = me; // before it starts: what the app sends when it hears of it finds it
        me->start(host, port);
        return [me, key] {
            me->stop();
            if (auto i = named().find(key); i != named().end() && i->second.lock() == me) named().erase(i);
        };
    });
    onCall("tcp.send", [](uint32_t request, Reader r) {
        auto me = tcpOf(r);
        if (me) me->send(request, r.data()); else reply(request, FAILED, "there is no such connection");
    });
    onCall("tcp.end", [](uint32_t, Reader r) { if (auto me = tcpOf(r)) me->finish(); });
    onCall("tcp.hold", [](uint32_t, Reader r) { auto me = tcpOf(r); const bool on = r.flag(); if (me) me->hold(on); });
    onCall("tcp.close", [](uint32_t, Reader r) { if (auto me = tcpOf(r)) me->close(); });
}
}
