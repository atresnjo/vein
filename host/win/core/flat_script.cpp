// What script.blood asks of C++, a line each, and the verbs that parts register. Those stay here: `onVerb` is called from
// `VEIN_LOAD`, before the host's Blood is loaded.
#include "core.h"
#include "blood.h"

namespace vein {

using Verb = std::function<void(const std::vector<std::string> &)>;
static auto &verbs() { static auto &all = *new std::unordered_map<std::string, Verb>; return all; }
void onVerb(std::string_view name, Verb fn) { verbs()[std::string(name)] = std::move(fn); }

static std::string_view view(const void *at, uint64_t length) { return {(const char *)at, size_t(length)}; }
static plain::Reader lent(Bytes &b) { return lend(std::move(b.b)); }

extern "C" {

void VeinSayPlainly(const char *text, uint64_t length) { sayPlainly(std::string(view(text, length))); }
bool VeinQuitting() { return quitting(); }
Window *VeinMainWindow() { return mainWindow(); }
bool VeinWindowShows(const Window *w) { Win *one = w ? winOf(w->hwnd()) : nullptr; return one && one->visible; }

bool VeinScriptVerb(const uint8_t *words, uint64_t length) {
    Reader r{words, words + length};
    std::vector<std::string> all;
    for (uint32_t n = r.u32(); n && r.at < r.end; n--) all.emplace_back(r.str());
    auto v = all.empty() ? verbs().end() : verbs().find(all[0]);
    if (v == verbs().end()) return false;
    const Verb fn = v->second; // a verb may register another
    fn(all);
    return true;
}

plain::Reader VeinWordsType(access::Words *w, uint32_t at) {
    access::Type y;
    const access::Range r = w->type(at, y);
    Bytes b;
    b.u32(r.at); b.u32(r.length);
    b.str(narrow(y.family)); b.f32(y.size); b.u32(y.weight);
    b.u32(y.italic | y.underlined << 1 | y.struck << 2 | y.bullet << 3 | y.misspelled << 4);
    b.u32(y.fg.light); b.u32(y.fg.dark); b.u32(y.bg.light); b.u32(y.bg.dark);
    b.u32(y.heading); b.str(y.link);
    return lent(b);
}

}
}
