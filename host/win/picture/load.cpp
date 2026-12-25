// Loading pictures: what is in memory, the workers, loads that several wait for, and the services about images.
#include "inside.h"
#include <shlwapi.h>
#include <list>
#pragma comment(lib, "shlwapi.lib")

namespace vein::pics {

std::function<void(const std::string &)> siteChanged;

// ---- Workers

namespace {
struct Pool {
    std::mutex turn;
    std::condition_variable any;
    std::deque<std::function<void()>> urgent, others;
    int idle = 0, threads = 0, most = 2;
};
}
static Pool &pool() {
    static auto &p = *[] {
        auto *made = new Pool;
        SYSTEM_INFO i;
        GetSystemInfo(&i);
        made->most = std::clamp(int(i.dwNumberOfProcessors) - 1, 2, 6);
        return made;
    }();
    return p;
}
static DWORD WINAPI labor(void *) {
    // For good: what a codec keeps for the thread goes with the process.
    CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Pool &p = pool();
    std::unique_lock l(p.turn);
    for (;;) {
        p.idle++;
        p.any.wait(l, [&] { return !p.urgent.empty() || !p.others.empty(); });
        p.idle--;
        auto &from = p.urgent.empty() ? p.others : p.urgent;
        auto next = std::move(from.front());
        from.pop_front();
        l.unlock();
        next();
        next = nullptr;
        l.lock();
    }
}
void work(bool urgent, std::function<void()> what) {
    Pool &p = pool();
    std::lock_guard l(p.turn);
    (urgent ? p.urgent : p.others).push_back(std::move(what));
    if (p.idle < int(p.urgent.size() + p.others.size()) && p.threads < p.most)
        // Drawing an SVG goes deep.
        if (HANDLE h = CreateThread(nullptr, 8 << 20, labor, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) { p.threads++; CloseHandle(h); }
    p.any.notify_one();
}

// ---- What is kept in memory: the last used stay

template <class T> class Shelf {
public:
    explicit Shelf(size_t most) : most(most) {}
    T get(const std::string &key) {
        auto it = by.find(key);
        if (it == by.end()) return {};
        all.splice(all.begin(), all, it->second);
        return it->second->value;
    }
    void put(const std::string &key, T value, size_t cost) {
        if (auto it = by.find(key); it != by.end()) { total -= it->second->cost; all.erase(it->second); by.erase(it); }
        if (cost > most) return;
        all.push_front({key, std::move(value), cost});
        by[key] = all.begin();
        total += cost;
        while (total > most) { total -= all.back().cost; by.erase(all.back().key); all.pop_back(); }
    }
    void clear() { all.clear(); by.clear(); total = 0; }
private:
    struct One { std::string key; T value; size_t cost; };
    size_t most, total = 0;
    std::list<One> all;
    std::unordered_map<std::string, typename std::list<One>::iterator> by;
};
using BytesRef = std::shared_ptr<const std::string>;
static Shelf<PicRef> &pics() {
    static auto &s = *[] {
        MEMORYSTATUSEX m{sizeof m};
        GlobalMemoryStatusEx(&m);
        return new Shelf<PicRef>(size_t(std::min<uint64_t>(m.ullTotalPhys / 8, 512u << 20)));
    }();
    return s;
}
static Shelf<BytesRef> &downloads() { static auto &s = *new Shelf<BytesRef>(48 << 20); return s; }
static Shelf<PicRef> &hashes() { static auto &s = *new Shelf<PicRef>(200); return s; }
void trim() { pics().clear(); downloads().clear(); hashes().clear(); }

// ---- Sources

Source readSource(Reader &r) {
    Source s;
    s.kind = r.u32();
    if (s.kind == 4) s.bytes = std::make_shared<const std::string>(r.data()); else s.text = r.str();
    if (s.kind == 2 && !s.text.empty()) {
        // Named as in system/files.blood: whole, or within one of the app's folders.
        std::wstring path;
        if (sys::same(std::string_view(s.text).substr(0, 5), "file:")) {
            const std::wstring url = wide(s.text);
            wchar_t room[4096];
            DWORD n = 4096;
            if (SUCCEEDED(PathCreateFromUrlW(url.c_str(), room, &n, 0))) path = sys::fileOf(narrow({room, n}));
        } else path = sys::fileOf(s.text);
        s.text = narrow(path);
    }
    s.key = sys::take64(r);
    return s;
}
/// Its name in the caches. It changes with the headers its site is asked with; one of the app's own depends on the screen,
/// which picks its file.
static std::string ident(const Source &s, float screen) {
    switch (s.kind) {
        case 1: { const uint32_t n = headersOf(s.text); return "w" + (n ? std::to_string(n) + " " : std::string()) + s.text; }
        case 2: return "f" + s.text;
        case 3: return "b" + std::to_string(screen) + ":" + s.text;
    }
    return "d" + std::to_string(s.key);
}
static std::string keyOf(const Source &s, const Want &w) {
    char how[96];
    snprintf(how, sizeof how, "|%gx%g|%u|%g|%u|%d", w.px.w, w.px.h, w.fit, w.blur, w.page, w.frames);
    return ident(s, w.screen) + how;
}
Size bucket(Size p, float scale) {
    const float w = std::ceil(p.w * scale / 32) * 32, h = std::ceil(p.h * scale / 32) * 32;
    return w > 0 && h > 0 ? Size{w, h} : Size{};
}

/// Pixels a point a file's name says: `logo@2x.png` is 2.
static float suffixScale(std::wstring_view path) {
    if (size_t at = path.find_last_of(L"\\/"); at != path.npos) path.remove_prefix(at + 1);
    path = path.substr(0, path.rfind(L'.'));
    const size_t at = path.rfind(L'@');
    if (at == path.npos || path.back() != L'x') return 1;
    const float n = float(_wtof(std::wstring(path.substr(at + 1, path.size() - at - 2)).c_str()));
    return n > 0 ? n : 1;
}
/// The bytes of a picture that needs no download. On a worker.
static BytesRef readLocal(const Source &s, float screen, float &scale, std::string &why) {
    scale = 1;
    if (s.kind == 4) return s.bytes;
    std::wstring path = wide(s.text);
    if (s.kind == 3) {
        // The smallest of its `@Nx` files at least as dense as the screen, else the densest.
        const std::wstring name = path;
        path = file(s.text);
        if ((scale = suffixScale(name)) <= 1) {
            const size_t dot = path.rfind(L'.'), slash = path.find_last_of(L"\\/");
            const bool typed = dot != path.npos && (slash == path.npos || dot > slash);
            const std::wstring base = path.substr(0, typed ? dot : path.size()), type = typed ? path.substr(dot) : L"";
            for (auto [n, word] : {std::pair{1.f, L""}, {1.5f, L"@1.5x"}, {2.f, L"@2x"}, {3.f, L"@3x"}, {4.f, L"@4x"}}) {
                const std::wstring one = base + word + type;
                const DWORD a = GetFileAttributesW(sys::longPath(one).c_str());
                if (a == INVALID_FILE_ATTRIBUTES || a & FILE_ATTRIBUTE_DIRECTORY) continue;
                path = one;
                scale = n;
                if (n >= screen) break;
            }
        }
    } else scale = suffixScale(path);
    auto all = path.empty() ? std::nullopt : sys::readFile(path);
    if (!all) { why = path.empty() ? "The file cannot be read." : sys::failureNow().words; if (why.empty()) why = "The file cannot be read."; return nullptr; }
    return std::make_shared<const std::string>(std::move(*all));
}

// ---- Loads

struct Load::Inside {
    std::string key;
    Source src;
    Want want;
    bool urgent = false, decoding = false;
    std::shared_ptr<std::atomic<bool>> off = std::make_shared<std::atomic<bool>>(false); // nobody waits any more
    uint64_t fetching = 0;
};
/// All who wait for one picture share its job; each has its own number in it.
struct Job { std::shared_ptr<Load::Inside> in; std::map<uint64_t, Got> waiting; };
static std::map<std::string, Job> &jobs() { static auto &all = *new std::map<std::string, Job>; return all; }
/// The numbers of those who still wait: one that is told may have another stop.
static std::set<uint64_t> &waits() { static auto &all = *new std::set<uint64_t>; return all; }

PicRef cached(const Source &src, const Want &want) { return pics().get(keyOf(src, want)); }
PicRef atOnce(const Source &src, const Want &want) {
    if (PicRef have = cached(src, want)) return have;
    BytesRef bytes = src.kind == 1 ? downloads().get(ident(src, 1)) : nullptr;
    if (!src || (src.kind == 1 && !bytes)) return nullptr;
    std::string why;
    float scale = 1;
    if (!bytes) bytes = readLocal(src, want.screen, scale, why);
    PicRef pic = bytes ? decode(*bytes, want, scale, why) : nullptr;
    if (pic) pics().put(keyOf(src, want), pic, pic->cost());
    return pic;
}

static void finish(const std::shared_ptr<Load::Inside> &in, PicRef pic, const std::string &error) {
    if (pic) pics().put(in->key, pic, pic->cost());
    auto it = jobs().find(in->key);
    if (it == jobs().end() || it->second.in != in) return;
    auto waiting = std::move(it->second.waiting);
    jobs().erase(it);
    for (auto &[id, got] : waiting) if (waits().erase(id)) got(pic, error);
}
static void decodeLater(const std::shared_ptr<Load::Inside> &in, BytesRef bytes) {
    in->decoding = true;
    // One that became urgent since is put among the urgent as well; the first to come does the work.
    auto once = std::make_shared<std::atomic<bool>>(false);
    work(in->urgent, [in, src = in->src, want = in->want, off = in->off, bytes = std::move(bytes), once] {
        if (once->exchange(true) || *off) return;
        std::string why;
        float scale = 1;
        BytesRef all = bytes ? bytes : readLocal(src, want.screen, scale, why);
        PicRef pic = all ? decode(*all, want, scale, why) : nullptr;
        post([in, pic = std::move(pic), why] { finish(in, pic, why); });
    });
}

/// What a caller holds: his place in a job.
struct Seat { std::string key; std::shared_ptr<Load::Inside> in; uint64_t id; };
static std::map<const void *, Seat> &seats() { static auto &all = *new std::map<const void *, Seat>; return all; }

static void part(uint64_t me);
void Load::stop() {
    if (!in) return;
    auto held = std::exchange(in, nullptr);
    auto s = seats().find(held.get());
    if (s == seats().end()) return;
    Seat seat = std::move(s->second);
    seats().erase(s);
    waits().erase(seat.id);
    auto it = jobs().find(seat.key);
    if (it == jobs().end() || it->second.in != seat.in) return;
    it->second.waiting.erase(seat.id);
    if (!it->second.waiting.empty()) return;
    *seat.in->off = true;
    if (seat.in->fetching) part(seat.in->fetching);
    jobs().erase(it);
}

// ---- Downloads that several pictures wait for: the same address in several sizes

struct Download { uint64_t fetch = 0; std::map<uint64_t, Fetched> waiting; };
static std::map<std::string, Download> &under() { static auto &all = *new std::map<std::string, Download>; return all; }
static std::map<uint64_t, std::string> &askers() { static auto &all = *new std::map<uint64_t, std::string>; return all; }

static uint64_t join(const Source &src, bool urgent, Fetched got) {
    static uint64_t last;
    const uint64_t me = ++last;
    const std::string name = ident(src, 1);
    askers()[me] = name;
    auto [it, fresh] = under().try_emplace(name);
    it->second.waiting[me] = std::move(got);
    if (!fresh) { if (urgent) urge(it->second.fetch); return me; }
    it->second.fetch = fetch(src.text, urgent, [name](BytesRef bytes, const std::string &error) {
        auto it = under().find(name);
        if (it == under().end()) return;
        auto waiting = std::move(it->second.waiting);
        under().erase(it);
        if (bytes) downloads().put(name, bytes, bytes->size());
        for (auto &[id, one] : waiting) if (askers().erase(id)) one(bytes, error);
    });
    return me;
}
static void part(uint64_t me) {
    auto who = askers().find(me);
    if (who == askers().end()) return;
    auto it = under().find(who->second);
    askers().erase(who);
    if (it == under().end()) return;
    it->second.waiting.erase(me);
    if (!it->second.waiting.empty()) return;
    const uint64_t f = it->second.fetch;
    under().erase(it);
    stopFetch(f);
}
static void hurry(uint64_t me) {
    auto who = askers().find(me);
    if (who == askers().end()) return;
    if (auto it = under().find(who->second); it != under().end()) urge(it->second.fetch);
}

Load load(const Source &src, const Want &want, bool urgent, Got got) {
    static uint64_t last;
    const uint64_t id = ++last;
    waits().insert(id);
    const std::string key = keyOf(src, want);
    auto it = jobs().find(key);
    if (it != jobs().end()) {
        auto &in = it->second.in;
        if (urgent && !in->urgent) { in->urgent = true; if (in->fetching) hurry(in->fetching); }
        it->second.waiting[id] = std::move(got);
    } else {
        auto in = std::make_shared<Load::Inside>();
        in->key = key; in->src = src; in->want = want; in->urgent = urgent;
        it = jobs().emplace(key, Job{in, {}}).first;
        it->second.waiting[id] = std::move(got);
        BytesRef have = src.kind == 1 ? downloads().get(ident(src, 1)) : nullptr;
        if (src.kind != 1 || have) decodeLater(in, have);
        else in->fetching = join(src, urgent, [in](BytesRef bytes, const std::string &error) {
            in->fetching = 0;
            if (bytes) decodeLater(in, bytes); else finish(in, nullptr, error);
        });
    }
    auto held = std::make_shared<Load::Inside>();
    seats()[held.get()] = {key, it->second.in, id};
    return Load(held);
}

// ---- For those who draw

static uint32_t changes = 1;
uint32_t edition() { return changes; }
static std::map<uint64_t, std::function<void()>> &followers() { static auto &all = *new std::map<uint64_t, std::function<void()>>; return all; }
Stop onAgain(std::function<void()> fn) {
    static uint64_t last;
    const uint64_t id = ++last;
    followers()[id] = std::move(fn);
    return [id] { followers().erase(id); };
}

static bool sameWay(const Want &a, const Want &b) { return a.fit == b.fit && a.blur == b.blur && a.page == b.page && a.frames == b.frames && a.screen == b.screen; }
static bool covers(Size have, Size want) { return have.w >= want.w && have.h >= want.h; }
PicRef Held::get(const Source &src, Size box, float scale, uint32_t fit, const std::function<void()> &came, float blur, bool frames) {
    if (!(src == source) || edition != pics::edition()) { drop(); source = src; edition = pics::edition(); }
    if (!src || error) return pic;
    const Want w{bucket(box, scale), fit, blur * scale, 0, frames, scale};
    if (pic && sameWay(has, w) && (pic->whole || covers(has.px, w.px))) return pic;
    if (loading && sameWay(asked, w) && covers(asked.px, w.px)) return pic;
    loading.stop();
    if (auto have = cached(src, w)) { pic = have; has = w; return pic; }
    asked = w;
    loading = load(src, w, true, [this, w, came](PicRef p, const std::string &) {
        loading.stop();
        if (p) { pic = p; has = w; } else error = true;
        if (came) { auto tell = came; tell(); }
    });
    return pic;
}
void Held::drop() { loading.stop(); source = {}; pic = nullptr; error = false; }

Rect placed(Size own, Size box, uint32_t fit, Point focus) {
    Size s = box;
    if (own.w > 0 && own.h > 0 && fit != STRETCH) {
        const float x = box.w / own.w, y = box.h / own.h, k = fit == FILL ? std::max(x, y) : fit == FIT ? std::min(x, y) : fit == CENTER ? 1 : std::min(1.f, std::min(x, y));
        s = {own.w * k, own.h * k};
    }
    return {(box.w - s.w) * focus.x, (box.h - s.h) * focus.y, s.w, s.h};
}

void hashed(const std::string &thumb, const std::string &blur, std::function<void(PicRef)> got) {
    const std::string key = thumb.empty() ? "b" + blur : "t" + thumb;
    if (auto have = hashes().get(key)) return got(have);
    work(true, [=, got = std::move(got)] {
        auto p = thumb.empty() ? blurHash(blur) : thumbHash(thumb);
        if (!p) return;
        auto pic = std::make_shared<Pic>();
        pic->frames.push_back(p);
        pic->pixels = {float(p->w), float(p->h)};
        post([=] { hashes().put(key, pic, 1); got(pic); });
    });
}

// ---- Services

/// The bytes of any source, downloaded or read, and the pixels a point its file's name says; `got` on the main thread.
static void bytesOf(const Source &src, std::function<void(BytesRef, float scale, const std::string &error)> got) {
    if (src.kind == 1) {
        if (auto have = downloads().get(ident(src, 1))) return got(have, 1, {});
        join(src, false, [got](BytesRef b, const std::string &error) { got(b, 1, error); });
        return;
    }
    const float screen = front() ? front()->scale() : 1;
    work(false, [=] {
        std::string why;
        float scale = 1;
        auto b = readLocal(src, screen, scale, why);
        post([=] { got(b, scale, why); });
    });
}

VEIN_LOAD {
    onCall("image.headers", [](uint32_t request, Reader r) {
        const std::string site = siteOf(std::string(r.str()));
        if (!site.empty() && setHeaders(site, sys::takePairs(r))) {
            changes++;
            if (siteChanged) siteChanged(site);
            auto all = followers();
            for (auto &[id, fn] : all) if (followers().count(id)) fn();
        }
        if (request) reply(request, 0);
    });
    onCall("image.prefetch", [](uint32_t request, Reader r) {
        bytesOf(readSource(r), [request](BytesRef b, float, const std::string &error) { reply(request, b ? 0 : 1, b ? std::string() : error); });
    });
    onCall("image.size", [](uint32_t request, Reader r) {
        bytesOf(readSource(r), [request](BytesRef b, float scale, const std::string &error) {
            if (!b) return reply(request, 1, error);
            work(false, [=] {
                const Size s = measure(*b);
                if (s.w <= 0) return sys::answer(request, 1, "This is not a picture this system can read.");
                Bytes all;
                all.f32(s.w); all.f32(s.h); all.f32(scale);
                sys::answer(request, 0, std::move(all.b));
            });
        });
    });
    onCall("image.clear", [](uint32_t request, Reader r) {
        trim();
        if (r.flag()) clearDisk([request] { reply(request, 0); }); else reply(request, 0);
    });
}
}
