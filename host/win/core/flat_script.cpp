// What script.blood asks of C++, a line each, and the verbs that parts register. Those stay here: `onVerb` is called from
// `VEIN_LOAD`, before the host's Blood is loaded.
#include "core.h"
#include "blood.h"
#include "../drop/clipboard.h"
#include "../system/system.h"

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
void VeinForgetClicks() { forgetClicks(); }
plain::Reader VeinWindowPicture(Window *w) { Win *one = w ? winOf(w->hwnd()) : nullptr; return lend(one ? picture(*one) : std::string()); }

plain::Reader VeinReadFile(const char *path, uint64_t length) {
    auto bytes = sys::readFile(wide(view(path, length)));
    return bytes ? lend(std::move(*bytes)) : plain::Reader{};
}
bool VeinWriteFile(const char *path, uint64_t length, const uint8_t *bytes, uint64_t size) { return sys::writeFile(wide(view(path, length)), view(bytes, size)); }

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

const access::About *VeinAboutOf(Node *n) { static access::About a; a = access::aboutOf(n); return &a; }
plain::Reader VeinPieces(Node *n, uint32_t part) {
    Bytes b;
    access::Speaks *s = access::speaker(n);
    const auto all = s ? s->axPieces(part) : std::vector<access::Piece>();
    b.u32(uint32_t(all.size()));
    for (const access::Piece &p : all) { b.u32(p.part); b.u32(uint32_t(uint64_t(p.node))); b.u32(uint32_t(uint64_t(p.node) >> 32)); }
    return lent(b);
}

plain::Reader VeinWordsSlice(access::Words *w, uint32_t at, uint32_t length) { return lend(narrow(w->slice({at, length}))); }
plain::Reader VeinWordsRects(access::Words *w, uint32_t at, uint32_t length) {
    Bytes b;
    const auto all = w->rects({at, length});
    b.u32(uint32_t(all.size()));
    for (const Rect &r : all) { b.f32(r.x); b.f32(r.y); b.f32(r.w); b.f32(r.h); }
    return lent(b);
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
plain::Reader VeinOutlineOf(Window *w) { return lend(access::outlineOf(*w)); }

plain::Reader VeinClipboard() {
    Bytes b;
    board::Now now;
    const auto kinds = now ? now.kinds() : std::vector<std::string>();
    b.u32(uint32_t(kinds.size()));
    for (const std::string &kind : kinds) {
        const auto bytes = now.data(kind);
        b.str(kind); b.u32(bytes.has_value()); b.str(bytes.value_or(""));
    }
    return lent(b);
}
bool VeinSetClipboard(uint32_t how, const char *kind, uint64_t kindLength, const uint8_t *bytes, uint64_t size) {
    board::Clip c;
    std::string all(view(bytes, size));
    if (how == 0) c.text = std::move(all);
    else if (how == 1) c.html = std::move(all);
    else c.data.push_back({std::string(view(kind, kindLength)), std::move(all)});
    return board::copy(c);
}
}
}
