// Adapted from other work and changed; see THIRD_PARTY.md.
//
// Programs that run beside the app and what they write, for `system.spawn` (system/process.blood), and `Cmds.exec`. Each has a
// job of its own (launch.h) and a thread of its own, which does all that `Run` does. None of these threads runs Blood.
//
// Those without a terminal get a console nobody sees: only through one can Windows ask a program to stop or to end.
#include "launch.h"
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "shell32.lib")

namespace vein::programs {

namespace {

enum : uint32_t { ON_STARTED = 6750, ON_OUTPUT, ON_ERRORS, ON_ENDED, ON_LOST, ON_BEHIND };
enum : uint32_t { SIG_HANGUP = 1, SIG_STOP = 2, SIG_LEAVE = 3, SIG_FORCE = 9, SIG_END = 15, SIG_PAUSE = 17, SIG_RESUME = 19, SIG_USER1 = 30, SIG_USER2 = 31 };
constexpr size_t MOST = 32;
constexpr DWORD PIECE = 256 * 1024, CHUNK = 64 * 1024;
constexpr size_t LONGEST = 8 * 1024 * 1024, WAITING = 1024 * 1024;
constexpr uint64_t GRACE = 250;
constexpr uint64_t NEVER = ~0ull;
/// What a program ends with that did not take care of Ctrl+C, Ctrl+Break or its console's end.
constexpr DWORD INTERRUPTED = 0xC000013A;

// ---- What both threads share

class Run;
/// What the thread of a program is asked to do.
class Orders {
public:
    Orders() : there(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {}
    void put(std::function<void(Run &)> one) {
        { std::lock_guard l(lock); if (closed) return; all.push_back(std::move(one)); }
        SetEvent(there.get());
    }
    std::deque<std::function<void(Run &)>> take() { std::lock_guard l(lock); return std::exchange(all, {}); }
    void close() { std::lock_guard l(lock); closed = true; all.clear(); }
    HANDLE event() const { return there.get(); }
private:
    std::mutex lock;
    std::deque<std::function<void(Run &)>> all;
    bool closed = false;
    sys::Handle there;
};
/// What the main thread knows of a program.
struct Program {
    uint32_t slot = 0;
    bool gone = false;  // nobody listens any more
    std::string same;   // all of its arguments but the size of its terminal
    Orders orders;
};
using One = std::shared_ptr<Program>;

/// How it runs, for its thread.
struct How {
    Command command;
    COORD size{};
    bool lines = false, takes = false, full = false;
    uint32_t timeout = 0;
};

/// By slot those that are stopped, or only of another size; all until they are over; and by name.
std::map<uint32_t, One> &parked() { static auto &all = *new std::map<uint32_t, One>; return all; }
std::set<One> &running() { static auto &all = *new std::set<One>; return all; }
std::map<std::string, std::weak_ptr<Program>, std::less<>> &named() { static auto &all = *new std::map<std::string, std::weak_ptr<Program>, std::less<>>; return all; }

void said(const One &p, uint32_t code, std::string_view body) { if (!p->gone) emit(p->slot, code, 0, body); }
void over(const One &p) {
    running().erase(p);
    std::erase_if(named(), [](auto &one) { return one.second.expired(); });
}

// ---- Reading and writing without waiting

/// One end of a pipe, and the one call that is on its way in it.
struct End {
    sys::Handle pipe, event{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OVERLAPPED io{};
    bool busy = false;
    End() = default;
    End(const End &) = delete;
    End &operator=(const End &) = delete;
    ~End() { close(); }
    void close() {
        // Windows writes into `io` and what it reads into until the call has ended.
        if (busy) { DWORD n; CancelIoEx(pipe.get(), &io); GetOverlappedResult(pipe.get(), &io, &n, TRUE); busy = false; }
        pipe.reset();
    }
    void fresh() { io = {}; io.hEvent = event.get(); ResetEvent(event.get()); }
};

/// What a program writes, a piece at a time.
struct Source : End {
    std::vector<char> room;
    /// Has the next piece come. False when there is no more.
    bool ask() {
        if (!pipe) return false;
        if (busy) return true;
        room.resize(PIECE);
        fresh();
        busy = ReadFile(pipe.get(), room.data(), PIECE, nullptr, &io) || GetLastError() == ERROR_IO_PENDING;
        return busy;
    }
    /// After the event: what came, with all that is there already. `ends` when there is no more.
    std::string_view take(bool &ends) {
        DWORD n = 0;
        ends = !GetOverlappedResult(pipe.get(), &io, &n, TRUE);
        busy = false;
        if (ends) n = 0;
        for (DWORD there = 0; !ends && n < PIECE; there = 0) {
            if (!PeekNamedPipe(pipe.get(), nullptr, 0, nullptr, &there, nullptr) || !there) break;
            DWORD got = 0;
            fresh();
            if (!ReadFile(pipe.get(), room.data() + n, std::min(there, PIECE - n), nullptr, &io) && GetLastError() != ERROR_IO_PENDING) { ends = true; break; }
            if (!GetOverlappedResult(pipe.get(), &io, &got, TRUE)) { ends = true; break; }
            n += got;
        }
        return {room.data(), n};
    }
};

/// What a program reads.
struct Sink : End {
    std::string waiting, going;
    bool ends = false; // after what waits
    size_t left() const { return waiting.size() + going.size(); }
    void put(std::string_view bytes) { waiting += bytes; flush(); }
    void end() { ends = true; flush(); }
    void flush() {
        if (!pipe || busy) return;
        if (going.empty()) {
            going = waiting.substr(0, CHUNK);
            waiting.erase(0, going.size());
        }
        if (going.empty()) { if (ends) close(); return; }
        fresh();
        busy = WriteFile(pipe.get(), going.data(), DWORD(going.size()), nullptr, &io) || GetLastError() == ERROR_IO_PENDING;
        // It does not read any more.
        if (!busy) stop();
    }
    /// After the event.
    void wrote() {
        DWORD n = 0;
        const bool ok = GetOverlappedResult(pipe.get(), &io, &n, TRUE);
        busy = false;
        if (!ok) return stop();
        going.erase(0, n);
        flush();
    }
    void stop() { close(); waiting.clear(); going.clear(); }
};

/// Closes a console on another thread, for that may wait until its last output was read.
void closeLater(HPCON console) { if (console) sys::aside([console] { ClosePseudoConsole(console); }); }

// ---- A program, on its thread

class Run {
public:
    Run(One p, How h) : program(std::move(p)), how(std::move(h)) {}
    Run(const Run &) = delete;
    ~Run() { closeLater(std::exchange(console, nullptr)); }
    void go() {
        if (how.full) return lost({sys::FAILED, "32 programs run already"});
        if (!start()) return;
        while (!done) step();
    }

    // What the app asks for
    void had(int which) {
        Flow &f = flows[which];
        f.held = false;
        if (f.ends) f.over = true;
        settle();
    }
    void write(std::string_view bytes) {
        if (!into.pipe || into.ends || dead) return;
        if (into.left() + bytes.size() > WAITING) return tell(ON_BEHIND, {});
        into.put(bytes);
    }
    void endInput() {
        if (!into.pipe || into.ends) return;
        // What says it at the start of a line of a console.
        if (how.command.terminal) write("\x1a\r"); else into.end();
    }
    void resize(COORD to) { how.size = to; if (how.command.terminal && console) ResizePseudoConsole(console, to); }
    void signal(uint32_t sig) {
        if (dead) return;
        if (sig != SIG_PAUSE && sig != SIG_RESUME) asked = sig;
        switch (sig) {
            case SIG_STOP: type("\x03"); break;
            // Ctrl+Break, as a console is told of keys that have no characters.
            case SIG_LEAVE: type("\x1b[3;70;0;1;8;1_"); break;
            case SIG_FORCE: if (TerminateProcess(process.get(), 1)) forced = true; break;
            case SIG_END: case SIG_HANGUP: closeWindows(job.get()); closeConsole(); break;
            case SIG_PAUSE: case SIG_RESUME: still(sig == SIG_PAUSE); break;
        }
    }
    /// Asks all it started to end, and makes them after a while.
    void end(uint32_t outcome, std::string_view text) {
        if (done || ending) return;
        if (!dead) { why = outcome; words = text; asked = SIG_END; }
        wind();
    }

private:
    struct Flow : Source {
        uint32_t code = 0;        // 0 for what nobody wants to hear
        std::string rest;         // a line that has not ended
        bool held = false, ends = false, over = true; // a piece is on its way to the app; it was the last; and that is there
    };
    enum { OUTPUT, ERRORS, SCREEN }; // the last: what the console nobody sees shows

    One program;
    How how;
    sys::Handle job, process;
    HPCON console = nullptr;
    Flow flows[3];
    Sink into, keys; // what it reads, and the keys of the console nobody sees
    bool paused = false, dead = false, ending = false, forced = false, last = false, done = false;
    uint32_t why = sys::DONE, asked = 0;
    std::string words;
    uint64_t timeAt = NEVER, forceAt = NEVER, quietAt = NEVER;

    void tell(uint32_t code, std::string body) { post([p = program, code, body = std::move(body)] { said(p, code, body); }); }
    void finish() {
        done = true;
        program->orders.close();
        post([p = program] { over(p); });
    }
    void lost(const sys::Failure &f) {
        Bytes b;
        b.u32(uint32_t(f.outcome));
        b.str(f.words);
        tell(ON_LOST, std::move(b.b));
        finish();
    }

    /// A console of ours, with what is written to it and what it shows.
    HRESULT open(COORD size, Sink &typed, Flow &shown) {
        Pipe in, out;
        DWORD e = programs::open(in, false, false);
        if (!e) e = programs::open(out, true, false);
        if (e) return HRESULT_FROM_WIN32(e);
        const HRESULT hr = CreatePseudoConsole(size, in.theirs.get(), out.theirs.get(), 0, &console);
        if (FAILED(hr)) { console = nullptr; return hr; }
        typed.pipe = std::move(in.ours);
        shown.pipe = std::move(out.ours);
        return S_OK;
    }
    bool start() {
        DWORD e = 0;
        job = newJob(e);
        Pipe in, out, err;
        sys::Handle nothing;
        Ends ends;
        HRESULT hr = S_OK;
        if (e) hr = HRESULT_FROM_WIN32(e);
        else if (how.command.terminal) hr = open(how.size, into, flows[OUTPUT]);
        else {
            e = programs::open(out, true, true);
            if (!e) e = programs::open(err, true, true);
            if (!e && how.takes) e = programs::open(in, false, true);
            else if (!e) {
                SECURITY_ATTRIBUTES handed{sizeof handed, nullptr, TRUE};
                HANDLE h = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &handed, OPEN_EXISTING, 0, nullptr);
                if (h == INVALID_HANDLE_VALUE) e = GetLastError(); else nothing.reset(h);
            }
            hr = HRESULT_FROM_WIN32(e);
            ends = {how.takes ? in.theirs.get() : nothing.get(), out.theirs.get(), err.theirs.get()};
            // It runs without one too.
            if (!e) open({120, 30}, keys, flows[SCREEN]);
        }
        if (FAILED(hr)) { lost(sys::failure(DWORD(hr))); return false; }
        sys::Failure f;
        auto got = launch(how.command, job.get(), console, ends, f);
        if (!got) { lost(f); return false; }
        process = std::move(got->process);
        if (!how.command.terminal) {
            flows[OUTPUT].pipe = std::move(out.ours);
            flows[ERRORS].pipe = std::move(err.ours);
            into.pipe = std::move(in.ours);
            flows[ERRORS].code = ON_ERRORS;
            flows[ERRORS].over = false;
        }
        flows[OUTPUT].code = ON_OUTPUT;
        flows[OUTPUT].over = false;
        if (how.timeout) timeAt = GetTickCount64() + how.timeout;
        Bytes b;
        b.u32(got->id);
        tell(ON_STARTED, std::move(b.b));
        return true;
    }

    /// Waits for the next thing that happens, and sees to it.
    void step() {
        HANDLE on[8];
        std::function<void()> then[8];
        DWORD n = 0;
        auto wait = [&](HANDLE h, std::function<void()> fn) { on[n] = h; then[n++] = std::move(fn); };
        wait(program->orders.event(), [this] { for (auto &one : program->orders.take()) if (!done) one(*this); });
        for (int i = 0; i < 3; i++) {
            Flow &f = flows[i];
            if (!f.pipe || f.held || f.ends) continue;
            if (f.ask()) wait(f.event.get(), [this, i] { read(i); }); else { ended(i, {}); if (done) return; }
        }
        for (Sink *s : {&into, &keys}) if (s->busy) wait(s->event.get(), [s] { s->wrote(); });
        // After what it wrote, so that this is not cut off.
        if (!dead) wait(process.get(), [this] { exited(); });
        const uint64_t t = GetTickCount64(), next = std::min({timeAt, forceAt, quietAt});
        const DWORD got = WaitForMultipleObjects(n, on, FALSE, next == NEVER ? INFINITE : next > t ? DWORD(std::min<uint64_t>(next - t, 1 << 30)) : 0);
        if (got < WAIT_OBJECT_0 + n) then[got - WAIT_OBJECT_0]();
        else if (got == WAIT_FAILED) { Sleep(10); }
        if (done) return;
        const uint64_t at = GetTickCount64();
        if (at >= timeAt) { timeAt = NEVER; if (!dead) end(sys::TIMED_OUT, "its time was over"); }
        if (at >= forceAt) { forceAt = NEVER; force(); }
        if (!done && at >= quietAt) { quietAt = NEVER; quiet(); }
    }

    // What it writes

    /// Takes a piece, and waits until the app had it before it takes another: what a program writes too fast waits in the pipe.
    void read(int which) {
        Flow &f = flows[which];
        bool ends = false;
        const std::string_view got = f.take(ends);
        if (which == SCREEN) {
            // A new console asks what it is shown on, and waits a while for the answer.
            if (got.find("\x1b[c") != got.npos) keys.put("\x1b[?61c");
            if (ends) f.close();
            return;
        }
        // Something still writes, after all it started was ended.
        if (last && !got.empty()) quietAt = GetTickCount64() + rest();
        std::string body;
        if (how.lines) body = split(f, got, ends); else body = got;
        if (ends) return ended(which, std::move(body));
        if (!body.empty()) hand(which, std::move(body));
    }
    void ended(int which, std::string body) {
        Flow &f = flows[which];
        f.close();
        f.ends = true;
        if (which == SCREEN) return;
        if (body.empty() && how.lines && !f.rest.empty()) body = split(f, {}, true);
        if (body.empty()) had(which); else hand(which, std::move(body));
    }
    void hand(int which, std::string body) {
        flows[which].held = true;
        post([p = program, which, code = flows[which].code, body = std::move(body)] {
            said(p, code, body);
            p->orders.put([which](Run &r) { r.had(which); });
        });
    }
    /// The lines that are whole now, each with its length.
    std::string split(Flow &f, std::string_view s, bool ends) {
        Bytes body;
        auto line = [&] {
            if (f.rest.ends_with('\r')) f.rest.pop_back();
            body.str(f.rest);
            f.rest.clear();
        };
        while (!s.empty()) {
            const size_t stop = s.find('\n');
            const auto part = s.substr(0, stop);
            if (f.rest.size() + part.size() > LONGEST) { f.rest.clear(); end(sys::FAILED, "a line is longer than 8 MiB"); return std::move(body.b); }
            f.rest += part;
            if (stop == s.npos) break;
            s.remove_prefix(stop + 1);
            line();
        }
        if (ends && !f.rest.empty()) line();
        return std::move(body.b);
    }

    // Ending

    void type(std::string_view what) { (how.command.terminal ? into : keys).put(what); }
    void still(bool on) { if (paused != on) { paused = on; hold(job.get(), on); } }
    void closeConsole() { closeLater(std::exchange(console, nullptr)); }
    void wind() {
        if (ending) return;
        ending = true;
        still(false);
        // The console's end tells all in it, and Windows ends those that do not see to it.
        closeWindows(job.get());
        closeConsole();
        forceAt = GetTickCount64() + (inside(job.get()).empty() ? 0 : GRACE);
    }
    /// How long nothing comes before it counts as all. A console takes its time to show the last of it and to go.
    uint64_t rest() const { return how.command.terminal ? 2000 : GRACE; }
    void force() {
        if (!dead && WaitForSingleObject(process.get(), 0) != WAIT_OBJECT_0) forced = true;
        TerminateJobObject(job.get(), 1);
        last = true;
        quietAt = GetTickCount64() + rest();
    }
    /// Everything it started is over. Whoever else has its output open is no longer waited for.
    void quiet() {
        if (!dead) { quietAt = GetTickCount64() + GRACE; return; }
        for (int i : {OUTPUT, ERRORS}) {
            Flow &f = flows[i];
            DWORD there = 0;
            if (done || !f.pipe || f.ends || f.held || (f.busy && WaitForSingleObject(f.event.get(), 0) == WAIT_OBJECT_0)) continue;
            if (!PeekNamedPipe(f.pipe.get(), nullptr, 0, nullptr, &there, nullptr) || !there) ended(i, {});
        }
        // Something is there still, or the app has not had the last piece yet: once more after that.
        if (!done) quietAt = GetTickCount64() + GRACE;
    }
    void exited() {
        dead = true;
        wind();
        settle();
    }
    void settle() {
        if (!dead || done || !flows[OUTPUT].over || !flows[ERRORS].over) return;
        into.stop();
        keys.stop();
        TerminateJobObject(job.get(), 1);
        DWORD code = 0;
        GetExitCodeProcess(process.get(), &code);
        const char *signal = "";
        if (forced) signal = "SIGKILL";
        else if (code == INTERRUPTED) signal = asked == SIG_LEAVE ? "SIGQUIT" : asked == SIG_HANGUP ? "SIGHUP" : asked == SIG_END ? "SIGTERM" : "SIGINT";
        Bytes b;
        b.u32(!*signal);
        b.u32(*signal ? 0 : code);
        b.str(signal);
        b.u32(why);
        b.str(words);
        tell(ON_ENDED, std::move(b.b));
        finish();
    }
};

struct Begin { One program; How how; };
DWORD WINAPI thread(void *p) {
    std::unique_ptr<Begin> b(static_cast<Begin *>(p));
    std::make_unique<Run>(std::move(b->program), std::move(b->how))->go();
    return 0;
}

// ---- On the main thread

void stop(const One &p) {
    p->gone = true;
    p->orders.put([](Run &r) { r.end(sys::CANCELLED, {}); });
}
/// Stops it, unless the same is started again in this batch: then only the size of its terminal changed.
Stop parking(const One &p) {
    return [p] {
        parked()[p->slot] = p;
        afterCommit([p] {
            auto it = parked().find(p->slot);
            if (it == parked().end() || it->second != p) return;
            parked().erase(it);
            stop(p);
        });
    };
}
std::wstring home() {
    wchar_t *path = nullptr;
    std::wstring s = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &path)) ? path : L"";
    CoTaskMemFree(path);
    return s;
}
Stop source(uint32_t slot, Reader a) {
    auto clamped = [](uint32_t n) { return SHORT(std::clamp<uint32_t>(n, 1, 32767)); };
    const uint32_t cols = a.u32(), rows = a.u32();
    const COORD size{clamped(cols), clamped(rows)};
    const std::string same(reinterpret_cast<const char *>(a.at), a.at < a.end ? size_t(a.end - a.at) : 0);
    if (auto it = parked().find(slot); it != parked().end()) {
        const One before = it->second;
        parked().erase(it);
        if (before->same == same) {
            before->orders.put([size](Run &r) { r.resize(size); });
            return parking(before);
        }
        stop(before);
    }
    auto p = std::make_shared<Program>();
    p->slot = slot;
    p->same = same;
    How h;
    h.size = size;
    h.command.terminal = a.flag();
    const std::string name(a.str());
    h.command.name = a.str();
    h.command.args = sys::takeList(a);
    h.command.folder = wide(a.str());
    std::replace(h.command.folder.begin(), h.command.folder.end(), L'/', L'\\');
    if (h.command.folder.empty()) h.command.folder = home();
    h.command.names = sys::takePairs(a);
    h.lines = a.flag();
    h.takes = a.flag();
    h.timeout = a.u32();
    h.full = running().size() >= MOST;
    named()[name] = p;
    if (!h.full) running().insert(p);
    auto begin = std::make_unique<Begin>(Begin{p, std::move(h)});
    if (sys::Handle t{CreateThread(nullptr, 0, thread, begin.get(), 0, nullptr)}) begin.release();
    else post([p, f = sys::failureNow()] {
        Bytes b;
        b.u32(uint32_t(f.outcome));
        b.str(f.words);
        said(p, ON_LOST, b);
        over(p);
    });
    return parking(p);
}
/// The one a call is for; none when nobody listens to it any more.
One takeNamed(Reader &a) {
    auto it = named().find(a.str());
    One p = it != named().end() ? it->second.lock() : nullptr;
    return p && !p->gone ? p : nullptr;
}

// ---- `Cmds.exec`

/// Runs a program to its end and answers with what it wrote, on a thread of the pool. What it leaves running ends with the app.
void runOnce(uint32_t request, const std::vector<std::string> &args, std::string input) {
    static DWORD jobError = 0;
    static const HANDLE job = newJob(jobError).release();
    if (!job) return sys::answer(request, 127, sys::failure(jobError).words);
    if (args.empty() || args[0].empty()) return sys::answer(request, 127, sys::failure(ERROR_FILE_NOT_FOUND).words);
    Command c;
    c.name = args[0];
    c.args.assign(args.begin() + 1, args.end());
    c.names = {{"GIT_TERMINAL_PROMPT", "0"}, {"GIT_OPTIONAL_LOCKS", "0"}, {"LC_ALL", "en_US.UTF-8"}};
    Source out, err;
    Sink into;
    sys::Handle process;
    {
        Pipe i, o, e;
        DWORD error = open(i, false, true);
        if (!error) error = open(o, true, true);
        if (!error) error = open(e, true, true);
        if (error) return sys::answer(request, 127, sys::failure(error).words);
        sys::Failure why;
        auto got = launch(c, job, nullptr, {i.theirs.get(), o.theirs.get(), e.theirs.get()}, why);
        if (!got) return sys::answer(request, 127, why.words);
        process = std::move(got->process);
        into.pipe = std::move(i.ours);
        out.pipe = std::move(o.ours);
        err.pipe = std::move(e.ours);
    }
    into.waiting = std::move(input);
    into.end();
    std::string said, errors;
    // What it started may have its output open for longer than itself, and stay.
    for (bool dead = false;;) {
        HANDLE on[4];
        End *which[4];
        DWORD n = 0;
        for (auto *s : {&out, &err}) if (s->pipe) { if (s->ask()) { on[n] = s->event.get(); which[n++] = s; } else s->close(); }
        if (dead && !n) break;
        if (into.busy && !dead) { on[n] = into.event.get(); which[n++] = &into; }
        if (!dead) { on[n] = process.get(); which[n++] = nullptr; }
        const DWORD got = WaitForMultipleObjects(n, on, FALSE, dead ? 2000 : INFINITE);
        if (got >= WAIT_OBJECT_0 + n) break;
        End *one = which[got - WAIT_OBJECT_0];
        if (!one) dead = true;
        else if (one == &into) into.wrote();
        else {
            bool ends = false;
            auto &s = *static_cast<Source *>(one);
            (one == &out ? said : errors) += s.take(ends);
            if (ends) s.close();
        }
    }
    DWORD code = 0;
    GetExitCodeProcess(process.get(), &code);
    if (code) said += errors;
    sys::answer(request, int32_t(code), std::move(said));
}

}

VEIN_LOAD {
    onSource("program", source);
    onCall("program.write", [](uint32_t, Reader a) { if (One p = takeNamed(a)) p->orders.put([bytes = std::string(a.data())](Run &r) { r.write(bytes); }); });
    onCall("program.end", [](uint32_t, Reader a) { if (One p = takeNamed(a)) p->orders.put([](Run &r) { r.endInput(); }); });
    onCall("program.stop", [](uint32_t, Reader a) { if (One p = takeNamed(a)) p->orders.put([](Run &r) { r.end(sys::DONE, {}); }); });
    onCall("program.signal", [](uint32_t, Reader a) {
        const One p = takeNamed(a);
        const uint32_t sig = a.u32();
        static bool told = false;
        if ((sig == SIG_USER1 || sig == SIG_USER2) && !std::exchange(told, true)) log("Windows has no signals User1 and User2: a program does not hear of them");
        if (p) p->orders.put([sig](Run &r) { r.signal(sig); });
    });
    hooks().exec = [](uint32_t request, const std::vector<std::string> &args, std::string_view input) {
        sys::aside([request, args, input = std::string(input)] { runOnce(request, args, input); });
    };
}

}
