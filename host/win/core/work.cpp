// `Cmds.work`: jobs of Blood's off the main thread, one after the other. A newer one with the same key takes the place
// of one before it.
#include "core.h"
#include <condition_variable>
#include <deque>

namespace vein {

enum { DO, DROP_JOB, DROP_MADE };
static uint64_t labor(uint64_t with, uint32_t what, uint64_t box) {
    uint8_t said[12];
    memcpy(said, &what, 4);
    memcpy(said + 4, &box, 8);
    return code.work(with, said, sizeof said);
}
struct Job { std::string key; uint64_t box, code; };
static std::mutex turn;
static std::condition_variable more;
static std::deque<std::shared_ptr<Job>> waiting;
static bool there;
static auto &newest() { static auto &all = *new std::unordered_map<std::string, std::shared_ptr<Job>>; return all; }

static void made(const std::shared_ptr<Job> &j, uint64_t box) {
    auto last = newest().find(j->key);
    const bool wanted = j->key.empty() || (last != newest().end() && last->second == j);
    if (wanted && !j->key.empty()) newest().erase(last);
    if (box == ~0ull) return;
    if (!wanted) { labor(j->code, DROP_MADE, box); return; }
    event(EV_WORK, 0, code.kept ? 1 : 0, 0, {reinterpret_cast<const char *>(&box), 8});
}
static DWORD WINAPI work(void *) {
    SetThreadDescription(GetCurrentThread(), L"vein.work");
    for (;;) {
        std::shared_ptr<Job> j;
        {
            std::unique_lock l(turn);
            if (!more.wait_for(l, std::chrono::seconds(10), [] { return !waiting.empty(); })) { there = false; break; }
            j = waiting.front();
            waiting.pop_front();
        }
        uint64_t box = labor(j->code, DO, j->box);
        post([=] { made(j, box); });
    }
    blood_thread_leave();
    return 0;
}

VEIN_LOAD {
    onCall("work", [](uint32_t, Reader r) {
        std::string key(r.str());
        uint64_t box = r.u32();
        box |= uint64_t(r.u32()) << 32;
        if (!key.empty()) if (auto was = newest().find(key); was != newest().end()) {
            auto old = was->second;
            newest().erase(was);
            bool found = false;
            {
                std::lock_guard l(turn);
                if (auto i = std::find(waiting.begin(), waiting.end(), old); i != waiting.end()) { waiting.erase(i); found = true; }
            }
            if (found) labor(old->code, DROP_JOB, old->box);
        }
        if (!box) return;
        auto j = std::make_shared<Job>(Job{key, box, code.now()});
        if (!key.empty()) newest()[key] = j;
        bool start;
        { std::lock_guard l(turn); waiting.push_back(j); start = !std::exchange(there, true); }
        more.notify_one();
        // The main thread's stack, as the same code may run on both.
        if (!start) return;
        HANDLE t = CreateThread(nullptr, 8 << 20, work, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (!t) die("no thread to work on: %lu", GetLastError());
        CloseHandle(t);
    });
}
}
