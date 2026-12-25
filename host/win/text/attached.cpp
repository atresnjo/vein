#include "attached.h"
#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace vein::text {

static const uint32_t ON_ATTACHED = 6301;
namespace {
struct Loading {
    pics::PicRef pic;             // kept here, so that one the cache has no room for is not loaded again and again
    pics::Load load;
    std::set<uint32_t> waiting;   // the texts that want it
    double failed = -1e9;         // when it could not be read: asked for again after a while
    uint64_t turn = 0;            // when a text asked for it last, counted
};
}
using Name = std::tuple<uint32_t, uint64_t, float, float>;
static std::map<Name, Loading> &all() { static auto &m = *new std::map<Name, Loading>; return m; }
/// The texts with pictures from the web.
static std::set<uint32_t> fromWeb;
static uint64_t turns;

/// Of those that no text and no cache has any more, as many bytes stay as may be scrolled back to; the ones asked for longest
/// ago go first.
static void letGo() {
    static const size_t MOST = 32u << 20;
    std::vector<std::map<Name, Loading>::iterator> idle;
    size_t bytes = 0;
    for (auto i = all().begin(); i != all().end(); ++i) if (i->second.pic && i->second.waiting.empty() && i->second.pic.use_count() == 1) { idle.push_back(i); bytes += i->second.pic->cost(); }
    if (bytes <= MOST) return;
    std::sort(idle.begin(), idle.end(), [](auto &a, auto &b) { return a->second.turn < b->second.turn; });
    for (auto i : idle) {
        if (bytes <= MOST) break;
        bytes -= i->second.pic->cost();
        all().erase(i);
    }
}

pics::PicRef attached(const pics::Source &src, Size size, uint32_t slot) {
    if (!src) return nullptr;
    Window *w = front();
    const float screen = w ? w->scale() : 1;
    pics::Want want;
    want.px = pics::bucket(size, screen);
    want.fit = pics::FIT;
    want.screen = screen;
    if (slot && src.kind == 1) fromWeb.insert(slot);
    if (auto got = pics::cached(src, want)) return got;
    const Name name{src.kind, src.key, want.px.w, want.px.h};
    if (auto had = all().find(name); had != all().end() && had->second.pic) { had->second.turn = ++turns; return had->second.pic; }
    if (!slot) return nullptr;
    Loading &l = all()[name];
    if (now() - l.failed < 30000) return nullptr;
    l.waiting.insert(slot);
    if (l.waiting.size() > 1) return nullptr;
    l.load = pics::load(src, want, true, [name](pics::PicRef pic, const std::string &) {
        Loading &l = all()[name];
        const auto who = std::exchange(l.waiting, {});
        l.pic = pic;
        l.failed = pic ? -1e9 : now();
        l.turn = ++turns;
        if (pic) for (uint32_t slot : who) if (at(slot)) emit(slot, ON_ATTACHED);
        // Not from here: what is let go may be what called.
        post(letGo);
    });
    return nullptr;
}

VEIN_LOAD {
    // Another way to ask a site: what came from the web is asked for again.
    atLaunch([] {
        pics::onAgain([] {
            for (auto i = all().begin(); i != all().end();) if (std::get<0>(i->first) == 1 && i->second.waiting.empty()) i = all().erase(i); else ++i;
            for (uint32_t slot : std::exchange(fromWeb, {})) if (at(slot)) emit(slot, ON_ATTACHED);
        });
        return true;
    });
}
}
