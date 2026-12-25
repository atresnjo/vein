// What assistive technology asks of words, between C++ and Blood: `access::Words` of nodes made in Blood, and an `About` to
// fill. A node's `SpeaksCalls` and `ActsCalls` are access/speakers.blood's. ../blood.h declares it.
#include "../blood.h"

using namespace vein;

static_assert(uint32_t(text::Act::Undo) == 0 && uint32_t(text::Act::SelectAll) == 6);

namespace {
// ---- Made in Blood, asked by C++

struct BloodWords final : access::Words {
    explicit BloodWords(WordsCalls *c) : calls(c) {}
    const Com<WordsCalls> calls;
    uint32_t length() override { return calls->length(); }
    std::wstring slice(access::Range r) override { std::wstring s; calls->slice(r.at, r.length, out(s)); return s; }
    std::vector<Rect> rects(access::Range r) override { std::vector<Rect> all; calls->rects(r.at, r.length, out(all)); return all; }
    uint32_t at(Point p) override { return calls->at(plain::of(p)); }
    access::Range line(uint32_t at) override { access::Range r; calls->line(at, &r); return r; }
    access::Range type(uint32_t at, access::Type &t) override { access::Range r; calls->type(at, &t, &r); return r; }
    access::Range seen() override { access::Range r; calls->seen(&r); return r; }
    void show(access::Range r) override { calls->show(r.at, r.length); }
    bool edits() override { return calls->edits(); }
    bool secret() override { return calls->secret(); }
    bool selects() override { return calls->selects(); }
    access::Range selection() override { access::Range r; calls->selection(&r); return r; }
    uint32_t caret() override { return calls->caret(); }
    bool select(access::Range r) override { return calls->select(r.at, r.length); }
    access::Range pieceAt(const access::Piece &p) override { access::Range r; calls->pieceAt(p.part, p.node, &r); return r; }
    bool write(access::Range r, std::wstring_view s) override { return calls->write(r.at, r.length, s.data(), s.size()); }
};

// ---- Anybody's, asked by Blood

/// Words of C++'s, for Blood.
struct WordsOf final : WordsCalls {
    explicit WordsOf(access::Words *w) : words(w) {}
    access::Words *const words;
    ULONG count = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) || iid == __uuidof(WordsCalls) ? this : nullptr;
        if (*o) count++;
        return *o ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
    uint32_t STDMETHODCALLTYPE length() override { return words->length(); }
    void STDMETHODCALLTYPE slice(uint32_t at, uint32_t length, OutWide *o) override { *reinterpret_cast<std::wstring *>(o) = words->slice({at, length}); }
    void STDMETHODCALLTYPE rects(uint32_t at, uint32_t length, OutRects *o) override { *reinterpret_cast<std::vector<Rect> *>(o) = words->rects({at, length}); }
    uint32_t STDMETHODCALLTYPE at(plain::Point p) override { return words->at(p); }
    void STDMETHODCALLTYPE line(uint32_t at, access::Range *o) override { *o = words->line(at); }
    void STDMETHODCALLTYPE type(uint32_t at, access::Type *t, access::Range *o) override { *o = words->type(at, *t); }
    void STDMETHODCALLTYPE seen(access::Range *o) override { *o = words->seen(); }
    void STDMETHODCALLTYPE show(uint32_t at, uint32_t length) override { words->show({at, length}); }
    bool STDMETHODCALLTYPE edits() override { return words->edits(); }
    bool STDMETHODCALLTYPE secret() override { return words->secret(); }
    bool STDMETHODCALLTYPE selects() override { return words->selects(); }
    void STDMETHODCALLTYPE selection(access::Range *o) override { *o = words->selection(); }
    uint32_t STDMETHODCALLTYPE caret() override { return words->caret(); }
    bool STDMETHODCALLTYPE select(uint32_t at, uint32_t length) override { return words->select({at, length}); }
    void STDMETHODCALLTYPE pieceAt(uint32_t part, Node *node, access::Range *o) override { *o = words->pieceAt({part, node}); }
    bool STDMETHODCALLTYPE write(uint32_t at, uint32_t length, const wchar_t *s, uint64_t units) override { return words->write({at, length}, {s, size_t(units)}); }
};
/// What `Words` does by itself. `this` is the object made in Blood that took a method over: only its own methods are there.
struct PlainWords final : Standing<WordsCalls> {
    uint32_t STDMETHODCALLTYPE length() override { return 0; }
    void STDMETHODCALLTYPE slice(uint32_t, uint32_t, OutWide *) override {}
    void STDMETHODCALLTYPE rects(uint32_t, uint32_t, OutRects *) override {}
    uint32_t STDMETHODCALLTYPE at(plain::Point) override { return 0; }
    void STDMETHODCALLTYPE line(uint32_t, access::Range *o) override { whole(this, o); }
    void STDMETHODCALLTYPE type(uint32_t, access::Type *, access::Range *o) override { whole(this, o); }
    void STDMETHODCALLTYPE seen(access::Range *o) override { whole(this, o); }
    void STDMETHODCALLTYPE show(uint32_t, uint32_t) override {}
    bool STDMETHODCALLTYPE edits() override { return false; }
    bool STDMETHODCALLTYPE secret() override { return false; }
    bool STDMETHODCALLTYPE selects() override { return false; }
    void STDMETHODCALLTYPE selection(access::Range *o) override { *o = {}; }
    uint32_t STDMETHODCALLTYPE caret() override { return end(this); }
    bool STDMETHODCALLTYPE select(uint32_t, uint32_t) override { return false; }
    void STDMETHODCALLTYPE pieceAt(uint32_t, Node *, access::Range *o) override { *o = {}; }
    bool STDMETHODCALLTYPE write(uint32_t, uint32_t, const wchar_t *, uint64_t) override { return false; }
private:
    // Not inlined, and by the interface: the compiler knows what the methods of a final class do, and here they are others.
    [[clang::noinline]] static void whole(WordsCalls *me, access::Range *o) { *o = {0, me->length()}; }
    [[clang::noinline]] static uint32_t end(WordsCalls *me) { access::Range r; me->selection(&r); return r.end(); }
};
}

namespace vein {
extern "C" {

// A node's `SpeaksCalls` and `ActsCalls` are asked of its object: access/speakers.blood has `VeinPlainSpeaks`, `VeinAnySpeaks`,
// `VeinSpeaks`, `VeinActs` and `VeinAnyActs`.
Node *VeinNodeMake(NodeCalls *calls) { return new BloodNode(calls); }

static std::string access::About::*const TEXTS[] = {&access::About::name, &access::About::value, &access::About::hint, &access::About::more, &access::About::test, &access::About::keys};
void VeinAboutSay(access::About *a, uint32_t what, const char *text, uint64_t length) { if (what < std::size(TEXTS)) (a->*TEXTS[what]).assign(text, length); }
plain::Reader VeinAboutText(const access::About *a, uint32_t what) { return what < std::size(TEXTS) ? lend(a->*TEXTS[what]) : plain::Reader{}; }
access::About *VeinAboutNew() { static access::About a; a = {}; return &a; }

access::Words *VeinWordsMake(WordsCalls *calls) { return new BloodWords(calls); }
// Whoever has them now may still ask: to show a place may be what took the node away.
void VeinWordsFree(access::Words *w) { post([w] { delete w; }); }
WordsCalls *VeinWordsCalls(access::Words *w) {
    auto *b = dynamic_cast<BloodWords *>(w);
    if (b) b->calls->AddRef();
    return b ? b->calls.Get() : w ? new WordsOf(w) : nullptr;
}
WordsCalls *VeinPlainWords() { static PlainWords all; return &all; }
}
}
