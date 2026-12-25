// What assistive technology and the menus of texts ask of a node, between C++ and Blood: `access::Speaks`, `access::Words` and
// `text::Acts` for nodes made in Blood, and those of any node for Blood that asks. ../blood.h declares it.
#include "../blood.h"

using namespace vein;

static_assert(uint32_t(text::Act::Undo) == 0 && uint32_t(text::Act::SelectAll) == 6);

namespace {
void take(const Says &s, access::About &a) {
    a.role = s.role; a.checked = s.checked; a.expanded = s.expanded; a.level = s.level;
    a.selected = s.selected; a.disabled = s.disabled; a.busy = s.busy; a.invalid = s.invalid; a.popup = s.popup;
    a.presses = s.presses; a.one = s.one; a.sets = s.sets; a.steps = s.steps;
    a.min = s.min; a.max = s.max; a.now = s.now; a.step = s.step;
    a.row = s.row; a.col = s.col; a.rows = s.rows; a.cols = s.cols;
}
Says says(const access::About &a) {
    return {a.role, a.checked, a.expanded, a.level, a.selected, a.disabled, a.busy, a.invalid, a.popup, a.presses, a.one, a.sets, a.steps,
            a.min, a.max, a.now, a.step, a.row, a.col, a.rows, a.cols};
}

// ---- Made in Blood, asked by C++

struct BloodSpeaks : access::Speaks {
    BloodSpeaks(Node *n, SpeaksCalls *c) : node(n), speaks(c) {}
    void axAbout(uint32_t part, access::About &a) override { Says s = says(a); speaks->axAbout(node, part, &s, &a); take(s, a); }
    std::vector<access::Piece> axPieces(uint32_t part) override { std::vector<access::Piece> all; speaks->axPieces(node, part, out(all)); return all; }
    uint32_t axAround(uint32_t part) override { return speaks->axAround(node, part); }
    Rect axPlace(uint32_t part) override { Rect r; speaks->axPlace(node, part, &r); return r; }
    uint32_t axFocus() override { return speaks->axFocus(node); }
    void axGo(uint32_t part) override { speaks->axGo(node, part); }
    bool axPress(uint32_t part) override { return speaks->axPress(node, part); }
    bool axSelect(uint32_t part, bool on, bool alone) override { return speaks->axSelect(node, part, on, alone); }
    bool axExpand(uint32_t part, bool open) override { return speaks->axExpand(node, part, open); }
    bool axSet(uint32_t part, double value) override { return speaks->axSet(node, part, value); }
    bool axStep(uint32_t part, int by) override { return speaks->axStep(node, part, by); }
    access::Words *axWords() override { return speaks->axWords(node); }
    Node *const node;
    const Com<SpeaksCalls> speaks;
};
struct BloodActs : text::Acts {
    BloodActs(Node *n, ActsCalls *c) : node(n), acts(c) {}
    bool can(text::Act a) override { return acts->can(node, uint32_t(a)); }
    void act(text::Act a) override { acts->act(node, uint32_t(a)); }
    bool insert(std::wstring_view s, const Point *at) override { return acts->insert(node, s.data(), s.size(), at, at ? plain::of(*at) : plain::Point{}); }
    Node *const node;
    const Com<ActsCalls> acts;
};
/// A node made in Blood that is more than that, so that a `dynamic_cast` finds it.
template <class... More> struct Also final : BloodNode, More... {
    template <class... C> explicit Also(NodeCalls *calls, C *...c) : BloodNode(calls), More(this, c)... {}
};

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

/// Of a node, or what `Speaks` does by itself.
struct Silent final : access::Speaks {};
template <bool own> struct SpeaksOf final : Standing<SpeaksCalls> {
    static access::Speaks &of(Node *n) { static Silent none; access::Speaks *s = own ? nullptr : access::speaker(n); return s ? *s : none; }
    void STDMETHODCALLTYPE axAbout(Node *n, uint32_t part, Says *to, access::About *texts) override { take(*to, *texts); of(n).axAbout(part, *texts); *to = says(*texts); }
    void STDMETHODCALLTYPE axPieces(Node *n, uint32_t part, OutPieces *o) override { *reinterpret_cast<std::vector<access::Piece> *>(o) = of(n).axPieces(part); }
    uint32_t STDMETHODCALLTYPE axAround(Node *n, uint32_t part) override { return of(n).axAround(part); }
    void STDMETHODCALLTYPE axPlace(Node *n, uint32_t part, Rect *o) override { *o = of(n).axPlace(part); }
    uint32_t STDMETHODCALLTYPE axFocus(Node *n) override { return of(n).axFocus(); }
    void STDMETHODCALLTYPE axGo(Node *n, uint32_t part) override { of(n).axGo(part); }
    bool STDMETHODCALLTYPE axPress(Node *n, uint32_t part) override { return of(n).axPress(part); }
    // These two press by themselves, and that is the node's own method.
    bool STDMETHODCALLTYPE axSelect(Node *n, uint32_t part, bool on, bool alone) override { return own ? on && access::speaker(n)->axPress(part) : of(n).axSelect(part, on, alone); }
    bool STDMETHODCALLTYPE axExpand(Node *n, uint32_t part, bool open) override { return own ? access::speaker(n)->axPress(part) : of(n).axExpand(part, open); }
    bool STDMETHODCALLTYPE axSet(Node *n, uint32_t part, double value) override { return of(n).axSet(part, value); }
    bool STDMETHODCALLTYPE axStep(Node *n, uint32_t part, int by) override { return of(n).axStep(part, by); }
    access::Words *STDMETHODCALLTYPE axWords(Node *n) override { return of(n).axWords(); }
};
struct ActsOf final : Standing<ActsCalls> {
    static text::Acts *of(Node *n) { return dynamic_cast<text::Acts *>(n); }
    bool STDMETHODCALLTYPE can(Node *n, uint32_t a) override { return of(n) && of(n)->can(text::Act(a)); }
    void STDMETHODCALLTYPE act(Node *n, uint32_t a) override { if (of(n)) of(n)->act(text::Act(a)); }
    bool STDMETHODCALLTYPE insert(Node *n, const wchar_t *s, uint64_t units, bool placed, plain::Point at) override { const Point to = at; return of(n) && of(n)->insert({s, size_t(units)}, placed ? &to : nullptr); }
};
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

Node *VeinNodeMake(NodeCalls *calls) {
    Com<SpeaksCalls> speaks;
    Com<ActsCalls> acts;
    calls->QueryInterface(IID_PPV_ARGS(&speaks));
    calls->QueryInterface(IID_PPV_ARGS(&acts));
    if (speaks && acts) return new Also<BloodSpeaks, BloodActs>(calls, speaks.Get(), acts.Get());
    if (speaks) return new Also<BloodSpeaks>(calls, speaks.Get());
    if (acts) return new Also<BloodActs>(calls, acts.Get());
    return new BloodNode(calls);
}

SpeaksCalls *VeinPlainSpeaks() { static SpeaksOf<true> all; return &all; }
SpeaksCalls *VeinAnySpeaks() { static SpeaksOf<false> all; return &all; }
bool VeinSpeaks(Node *n) { return access::speaker(n); }
bool VeinActs(Node *n) { return ActsOf::of(n); }
ActsCalls *VeinAnyActs() { static ActsOf all; return &all; }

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
