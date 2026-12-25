// Text as UI Automation reads it: the Text pattern of an element with `Words`, and the ranges it gives. A range keeps two
// places and finds the words again for each question. In a text that is edited it moves along when what is before it changes.
#include "uia.h"
#include "../text/edit.h"
#include <icu.h>
#include <algorithm>
#include <map>
#include <set>
#pragma comment(lib, "icu.lib")
#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "oleaut32.lib")

namespace vein::access {

static const HRESULT GONE = HRESULT(UIA_E_ELEMENTNOTAVAILABLE), WRONG = HRESULT(UIA_E_INVALIDOPERATION);
/// Known by this alone as a range of ours.
static const IID OURS = {0x2f6a9d0b, 0x81c4, 0x4e7f, {0xb0, 0x5d, 0x1e, 0x94, 0xc8, 0x26, 0x6a, 0x3d}};

std::wstring textOf(Words &w, Range r) {
    r.at = std::min(r.at, w.length());
    r.length = std::min(r.length, w.length() - r.at);
    return w.secret() ? std::wstring(r.length, L'\u25CF') : r.length ? w.slice(r) : std::wstring();
}

// ---- Where units begin

/// The breaks of letters and words as the languages have them.
static UBreakIterator *breaks(bool words, const std::wstring &s) {
    static UBreakIterator *all[2];
    UErrorCode failed = U_ZERO_ERROR;
    UBreakIterator *&b = all[words];
    if (!b) b = ubrk_open(words ? UBRK_WORD : UBRK_CHARACTER, nullptr, nullptr, 0, &failed);
    if (b && U_SUCCESS(failed)) ubrk_setText(b, reinterpret_cast<const UChar *>(s.data()), int32_t(s.size()), &failed);
    return b && U_SUCCESS(failed) ? b : nullptr;
}
static bool isBlank(wchar_t c) { return c != L'\n' && iswspace(c); }

/// The places where a unit of a text begins, and its end.
struct Units {
    Words &w;
    const TextUnit unit;
    const uint32_t end;
    Units(Words &words, TextUnit u) : w(words), unit(u), end(words.length()) {}

    /// The first one after `at`; the end when there is none.
    uint32_t next(uint32_t at) const {
        if (at >= end) return end;
        switch (unit) {
            case TextUnit_Character: case TextUnit_Word: return broken(at, true);
            case TextUnit_Format: { Type t; return std::clamp(w.type(at, t).end(), at + 1, end); }
            case TextUnit_Line: return std::clamp(w.line(at).end(), at + 1, end);
            case TextUnit_Paragraph:
                for (uint32_t from = at; from < end; from += STEP) {
                    const std::wstring s = textOf(w, {from, std::min(STEP, end - from)});
                    if (const size_t i = s.find(L'\n'); i != s.npos) return from + uint32_t(i) + 1;
                }
                return end;
            default: return end;
        }
    }
    /// The last one before `at`.
    uint32_t previous(uint32_t at) const {
        at = std::min(at, end);
        if (!at) return 0;
        switch (unit) {
            case TextUnit_Character: case TextUnit_Word: return broken(at, false);
            case TextUnit_Format: { Type t; return std::min(w.type(at - 1, t).at, at - 1); }
            case TextUnit_Line: { const uint32_t start = w.line(at).at; return start < at ? start : std::min(w.line(at - 1).at, at - 1); }
            case TextUnit_Paragraph:
                for (uint32_t to = at - 1; to;) {
                    const uint32_t from = to - std::min(to, STEP);
                    const std::wstring s = textOf(w, {from, to - from});
                    if (const size_t i = s.rfind(L'\n'); i != s.npos) return from + uint32_t(i) + 1;
                    to = from;
                }
                return 0;
            default: return 0;
        }
    }
    /// The beginning of the one `at` is in. After the last line break there is an empty line; anywhere else the end is
    /// in the last unit, but no letter is there.
    uint32_t start(uint32_t at) const {
        if (at >= end) return unit == TextUnit_Character || emptyLast() ? end : previous(end);
        return previous(next(at));
    }
    /// Whether there is an empty unit at the very end.
    bool emptyLast() const { return end && unit != TextUnit_Document && unit != TextUnit_Page && unit != TextUnit_Format && textOf(w, {end - 1, 1}) == L"\n"; }

private:
    static constexpr uint32_t STEP = 1024;
    uint32_t broken(uint32_t at, bool forward) const {
        const bool words = unit == TextUnit_Word;
        if (w.secret()) return words ? (forward ? end : 0) : forward ? at + 1 : at - 1;
        for (uint32_t around = 256;; around *= 4) {
            const uint32_t from = at - std::min(at, around), to = std::min(end - at, around) + at;
            const std::wstring s = w.slice({from, to - from});
            UBreakIterator *b = breaks(words, s);
            if (!b) return forward ? at + 1 : at - 1;
            int32_t i = int32_t(at - from);
            do i = forward ? ubrk_following(b, i) : ubrk_preceding(b, i);
            // The spaces after a word are a part of it.
            while (words && i != UBRK_DONE && i > 0 && i < int32_t(s.size()) && isBlank(s[size_t(i)]));
            const bool within = i != UBRK_DONE && (forward ? i < int32_t(s.size()) : i > 0);
            if (within) return from + uint32_t(i);
            if (forward ? to == end : from == 0) return forward ? end : 0;
        }
    }
};

// ---- Looks

static bool isMixedValue(const VARIANT &a, const VARIANT &b) {
    if (a.vt != b.vt) return true;
    switch (a.vt) {
        case VT_EMPTY: return false;
        case VT_BOOL: return a.boolVal != b.boolVal;
        case VT_I4: return a.lVal != b.lVal;
        case VT_R8: return std::abs(a.dblVal - b.dblVal) > 0.01;
        case VT_BSTR: return std::wstring_view(a.bstrVal, SysStringLen(a.bstrVal)) != std::wstring_view(b.bstrVal, SysStringLen(b.bstrVal));
    }
    if (a.vt == (VT_ARRAY | VT_I4)) { // kinds of notes: none, or that it is misspelled
        LONG x = -1, y = -1;
        SafeArrayGetUBound(a.parray, 1, &x);
        SafeArrayGetUBound(b.parray, 1, &y);
        return x != y;
    }
    return true;
}
/// One look of a stretch; empty when nobody knows.
static void look(TEXTATTRIBUTEID id, const Type &t, Words &w, bool off, VARIANT *out) {
    auto colored = [&](VeinColor c) { if (!clear(c)) { const uint32_t v = argb(c); give(out, int(RGB(v >> 16 & 255, v >> 8 & 255, v & 255))); } };
    switch (id) {
        case UIA_FontNameAttributeId: if (!t.family.empty()) give(out, std::wstring_view(t.family)); break;
        case UIA_FontSizeAttributeId: if (t.size > 0) give(out, t.size * 0.75); break; // in points of a printer
        case UIA_FontWeightAttributeId: if (t.weight) give(out, int(t.weight)); break;
        case UIA_IsItalicAttributeId: give(out, t.italic); break;
        case UIA_UnderlineStyleAttributeId: give(out, int(t.underlined ? TextDecorationLineStyle_Single : TextDecorationLineStyle_None)); break;
        case UIA_StrikethroughStyleAttributeId: give(out, int(t.struck ? TextDecorationLineStyle_Single : TextDecorationLineStyle_None)); break;
        case UIA_ForegroundColorAttributeId: colored(t.fg); break;
        case UIA_BackgroundColorAttributeId: colored(t.bg); break;
        case UIA_StyleIdAttributeId: give(out, int(t.heading ? StyleId_Heading1 + std::min(t.heading, 9u) - 1 : t.bullet ? StyleId_BulletedList : StyleId_Normal)); break;
        case UIA_BulletStyleAttributeId: give(out, int(t.bullet ? BulletStyle_FilledRoundBullet : BulletStyle_None)); break;
        case UIA_IsReadOnlyAttributeId: give(out, off || !w.edits()); break;
        case UIA_IsHiddenAttributeId: give(out, false); break;
        case UIA_AnnotationTypesAttributeId: {
            SAFEARRAY *all = SafeArrayCreateVector(VT_I4, 0, t.misspelled ? 1 : 0);
            if (!all) break;
            int kind = AnnotationType_SpellingError;
            LONG i = 0;
            if (t.misspelled) SafeArrayPutElement(all, &i, &kind);
            out->vt = VT_ARRAY | VT_I4;
            out->parray = all;
            break;
        }
    }
}
static bool isKnownLook(TEXTATTRIBUTEID id) {
    switch (id) {
        case UIA_FontNameAttributeId: case UIA_FontSizeAttributeId: case UIA_FontWeightAttributeId: case UIA_IsItalicAttributeId: case UIA_UnderlineStyleAttributeId:
        case UIA_StrikethroughStyleAttributeId: case UIA_ForegroundColorAttributeId: case UIA_BackgroundColorAttributeId: case UIA_StyleIdAttributeId: case UIA_BulletStyleAttributeId:
        case UIA_IsReadOnlyAttributeId: case UIA_IsHiddenAttributeId: case UIA_AnnotationTypesAttributeId: return true;
    }
    return false;
}

// ---- A range

class TextRange;
/// The ranges somebody holds of a text that is edited, and the text as it was when their places were right.
struct Follow { std::set<TextRange *> ranges; std::wstring text; };
static auto &followed() { static auto &all = *new std::map<Key, Follow>; return all; }
/// A longer text is not compared at each key: there the ranges stay where they are.
static const uint32_t FOLLOWED = 1 << 18;

class TextRange final : public Counted<ITextRangeProvider2> {
public:
    const Handle me;
    uint32_t from, to;
    TextRange(const Handle &h, uint32_t a, uint32_t b) : me(h), from(a), to(std::max(a, b)) {
        const auto i = followed().find(me.key);
        if (i != followed().end()) { i->second.ranges.insert(this); return; }
        if (Words *w = open(); w && w->edits() && !w->secret() && w->length() <= FOLLOWED) followed()[me.key] = {{this}, textOf(*w, {0, w->length()})};
    }
    ~TextRange() override {
        const auto i = followed().find(me.key);
        if (i != followed().end() && i->second.ranges.erase(this) && i->second.ranges.empty()) followed().erase(i);
    }
    void moves(const text::Change &c) {
        // What is put at its end is not in it.
        const uint32_t end = !c.length && to == c.at ? to : text::shifted(to, c);
        from = text::shifted(from, c);
        to = std::max(from, end);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) noexcept override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(ITextRangeProvider) || id == __uuidof(ITextRangeProvider2)) *out = static_cast<ITextRangeProvider2 *>(this);
        else if (id == OURS) *out = this;
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider **out) noexcept override { *out = new TextRange(me, from, to); return S_OK; }
    HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider *other, BOOL *out) noexcept override {
        *out = FALSE;
        if (auto o = ours(other)) *out = o->me == me && o->from == from && o->to == to;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint mine, ITextRangeProvider *other, TextPatternRangeEndpoint its, int *out) noexcept override {
        *out = 0;
        auto o = ours(other);
        if (!o || !(o->me == me)) return E_INVALIDARG;
        *out = int(int64_t(mine == TextPatternRangeEndpoint_Start ? from : to) - int64_t(its == TextPatternRangeEndpoint_Start ? o->from : o->to));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) noexcept override {
        Words *w = open();
        if (!w) return GONE;
        const Units u(*w, unit);
        from = u.start(from);
        to = u.next(from);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID id, VARIANT value, BOOL backward, ITextRangeProvider **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        if (!isKnownLook(id)) return S_OK;
        bool found = false;
        uint32_t a = 0, b = 0;
        stretches(*w, [&](Range r, const Type &t) {
            Variant is;
            look(id, t, *w, off(), &is);
            if (isMixedValue(is, value)) return backward || !found; // the last one, or the first whole one
            if (found && b == r.at) b = r.end(); else { a = r.at; b = r.end(); }
            found = true;
            return true;
        });
        if (found) *out = new TextRange(me, a, b);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE FindText(BSTR what, BOOL backward, BOOL anyCase, ITextRangeProvider **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        const UINT n = SysStringLen(what);
        if (!n) return E_INVALIDARG;
        if (w->secret()) return S_OK;
        const std::wstring s = textOf(*w, {from, to - from});
        const int i = s.empty() ? -1 : FindStringOrdinal(backward ? FIND_FROMEND : FIND_FROMSTART, s.data(), int(s.size()), what, int(n), anyCase);
        if (i >= 0) *out = new TextRange(me, from + uint32_t(i), from + uint32_t(i) + n);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID id, VARIANT *out) noexcept override {
        VariantInit(out);
        Words *w = open();
        if (!w) return GONE;
        auto reserved = [&](HRESULT (WINAPI *of)(IUnknown **)) { IUnknown *v = nullptr; const HRESULT hr = of(&v); return SUCCEEDED(hr) ? give(out, v) : hr; };
        switch (id) {
            case UIA_CaretPositionAttributeId: {
                if (!w->edits() && !w->selects()) return reserved(UiaGetReservedNotSupportedValue);
                const Range line = w->line(w->caret());
                const bool last = w->caret() == line.end() || (w->caret() + 1 == line.end() && textOf(*w, {w->caret(), 1}) == L"\n");
                return give(out, int(w->caret() == line.at ? CaretPosition_BeginningOfLine : last ? CaretPosition_EndOfLine : CaretPosition_Unknown));
            }
            case UIA_SelectionActiveEndAttributeId: {
                if (!w->selects()) return reserved(UiaGetReservedNotSupportedValue);
                const Range s = w->selection();
                return give(out, int(!s.length ? ActiveEnd_None : w->caret() == s.at ? ActiveEnd_Start : ActiveEnd_End));
            }
            case UIA_IsActiveAttributeId: { const At a = me.key.get(); Window *v = a ? a.node->window() : nullptr; return give(out, v && v->focused() == a.node && v->active()); }
        }
        if (!isKnownLook(id)) return reserved(UiaGetReservedNotSupportedValue);
        Variant first;
        bool any = false, mixed = false;
        stretches(*w, [&](Range, const Type &t) {
            Variant is;
            look(id, t, *w, off(), &is);
            if (!any) VariantCopy(&first, &is); else mixed = isMixedValue(first, is);
            any = true;
            return !mixed;
        });
        if (mixed) return reserved(UiaGetReservedMixedAttributeValue);
        if (first.vt == VT_EMPTY) return reserved(UiaGetReservedNotSupportedValue);
        return VariantCopy(out, &first);
    }
    HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        Node *n = me.key.get().node;
        Window *v = n->window();
        std::vector<double> all;
        if (to > from && v->open()) for (Rect r : w->rects({from, to - from})) {
            const Rect shown = shownOf(n, placeIn(n, r));
            if (shown.w <= 0 || shown.h <= 0) continue;
            const Rect s = screenOf(*v, shown);
            all.insert(all.end(), {s.x, s.y, s.w, s.h});
        }
        *out = SafeArrayCreateVector(VT_R8, 0, ULONG(all.size()));
        if (!*out) return E_OUTOFMEMORY;
        for (LONG i = 0; i < LONG(all.size()); i++) SafeArrayPutElement(*out, &i, &all[size_t(i)]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        const At a = me.key.get();
        At found = a;
        if (to > from) for (At c : childrenOf(a)) { const Range r = rangeOf(*w, a, c); if (r.length && r.at <= from && to <= r.end()) { found = c; break; } }
        *out = provide(*a.node->window(), found);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetText(int most, BSTR *out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        if (most < -1) return E_INVALIDARG;
        const std::wstring s = textOf(*w, {from, most < 0 ? to - from : std::min(to - from, uint32_t(most))});
        *out = SysAllocStringLen(s.data(), UINT(s.size()));
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int *out) noexcept override {
        *out = 0;
        Words *w = open();
        if (!w) return GONE;
        const Units u(*w, unit);
        const bool empty = from == to;
        if (!empty) from = u.start(from);
        const bool last = u.emptyLast();
        for (; *out < count; ++*out) {
            const uint32_t next = u.next(from);
            // What is read never ends behind the last unit; a mere place can.
            if (next == from || (next == u.end && !empty && !last)) break;
            from = next;
        }
        for (; *out > count && from > 0; --*out) from = u.previous(from);
        to = empty ? from : u.next(from);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint which, TextUnit unit, int count, int *out) noexcept override {
        *out = 0;
        Words *w = open();
        if (!w) return GONE;
        const Units u(*w, unit);
        uint32_t at = which == TextPatternRangeEndpoint_Start ? from : to;
        for (; *out < count && at < u.end; ++*out) at = u.next(at);
        for (; *out > count && at > 0; --*out) at = u.previous(at);
        put(which, at);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE MoveEndpointByRange(TextPatternRangeEndpoint which, ITextRangeProvider *other, TextPatternRangeEndpoint its) noexcept override {
        auto o = ours(other);
        if (!o || !(o->me == me)) return E_INVALIDARG;
        put(which, its == TextPatternRangeEndpoint_Start ? o->from : o->to);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Select() noexcept override {
        Words *w = open();
        if (!w) return GONE;
        Asking on;
        return w->selects() && w->select({from, to - from}) ? S_OK : WRONG;
    }
    HRESULT STDMETHODCALLTYPE AddToSelection() noexcept override { return WRONG; } // there is only one
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() noexcept override { return WRONG; }
    HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL) noexcept override {
        Words *w = open();
        if (!w) return GONE;
        w->show({from, to - from});
        Node *n = me.key.get().node, *view = n ? scrollAround(n->parent) : nullptr;
        if (!view) return S_OK;
        const auto all = w->rects({from, to > from ? to - from : std::min(1u, w->length() - from)});
        if (all.empty()) { scrollIntoView(n); return S_OK; }
        // The first line of it, a little away from the edges.
        const Rect r = placeIn(n, all.front()), v = placeIn(view, {0, 0, view->frame.w, view->frame.h});
        const Scrolled s = scrolled(view);
        const float gap = std::min(20.f, v.h / 4);
        Point at = s.at;
        if (r.y < v.y + gap) at.y += r.y - v.y - gap; else if (r.y + r.h > v.y + v.h - gap) at.y += r.y + r.h - v.y - v.h + gap;
        if (r.x < v.x) at.x += r.x - v.x; else if (r.x + r.w > v.x + v.w) at.x += std::min(r.x + r.w - v.x - v.w, r.x - v.x);
        if (at.x != s.at.x || at.y != s.at.y) scrollTo(view, at, false);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        const At a = me.key.get();
        std::vector<At> found;
        for (At c : childrenOf(a)) { const Range r = rangeOf(*w, a, c); if (r.length && r.at < to && r.end() > from) found.push_back(c); }
        *out = several(*a.node->window(), found);
        if (!*out) *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 0);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ShowContextMenu() noexcept override {
        Words *w = open();
        if (!w) return GONE;
        if (w->selects()) { Asking on; w->select({from, to - from}); }
        const At a = me.key.get();
        return a && menu(a) ? S_OK : WRONG;
    }

    /// Where an element in the words stands among them.
    static Range rangeOf(Words &w, At holder, At c) {
        if (c.node == holder.node) return c.part && c.part < ACTION ? w.pieceAt({c.part, nullptr}) : Range{};
        // The view that was put there may only hold the element.
        for (Node *n = c.node; n && n != holder.node; n = n->parent) if (const Range r = w.pieceAt({0, n}); r.length) return r;
        return {};
    }

private:
    static Com<TextRange> ours(ITextRangeProvider *other) {
        Com<TextRange> o;
        if (other) other->QueryInterface(OURS, reinterpret_cast<void **>(o.GetAddressOf()));
        return o;
    }
    /// Finds the words, and keeps both ends within them.
    Words *open() {
        Window *v; At a;
        Words *w = me.open(v, a) ? wordsOf(a) : nullptr;
        if (!w) return nullptr;
        to = std::min(to, w->length());
        from = std::min(from, to);
        return w;
    }
    bool off() const { return about(me.key.get()).disabled; }
    void put(TextPatternRangeEndpoint which, uint32_t at) {
        if (which == TextPatternRangeEndpoint_Start) { from = at; to = std::max(to, at); } else { to = at; from = std::min(from, at); }
    }
    /// Each stretch of one look in the range, until `f` answers false. A mere place has the look of what is there.
    template <class F> void stretches(Words &w, F f) const {
        uint32_t at = from == to && from && from == w.length() ? from - 1 : from;
        const uint32_t end = std::max(to, at + 1);
        for (int most = 4000; most && at < end; most--) {
            Type t;
            const uint32_t next = at < w.length() ? std::max(w.type(at, t).end(), at + 1) : end;
            if (!f(Range{at, std::min(next, end) - at}, t)) return;
            at = next;
        }
    }
};

void followWords(Node *n) {
    const auto i = followed().find(Key(At{n, 0}));
    if (i == followed().end()) return;
    Words *w = wordsOf({n, 0});
    if (!w || w->secret() || w->length() > FOLLOWED) { followed().erase(i); return; }
    std::wstring now = textOf(*w, {0, w->length()});
    if (now == i->second.text) return;
    const text::Change c = text::difference(i->second.text, now, text::shifted(w->caret(), {0, uint32_t(now.size()), i->second.text}));
    for (TextRange *r : i->second.ranges) r->moves(c);
    i->second.text = std::move(now);
}

// ---- The pattern

class TextPattern final : public Counted<ITextProvider2, ITextEditProvider> {
public:
    const Handle me;
    explicit TextPattern(const Handle &h) : me(h) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) noexcept override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(ITextProvider) || id == __uuidof(ITextProvider2)) *out = static_cast<ITextProvider2 *>(this);
        else if (id == __uuidof(ITextEditProvider)) *out = static_cast<ITextEditProvider *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        if (!w->selects()) return WRONG;
        return one(w->selection(), out);
    }
    HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        return w ? one(w->seen(), out) : GONE;
    }
    HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple *child, ITextRangeProvider **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        Handle h;
        if (!handleOf(child, h) || h.root) return E_INVALIDARG;
        const At a = me.key.get(), c = h.key.get();
        if (!c) return GONE;
        const Range r = TextRange::rangeOf(*w, a, c);
        if (!r.length) return E_INVALIDARG;
        *out = new TextRange(me, r.at, r.end());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint point, ITextRangeProvider **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        Node *n = me.key.get().node;
        const uint32_t at = w->at(n->local(windowPoint(*n->window(), point.x, point.y)));
        *out = new TextRange(me, at, at);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider **out) noexcept override {
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        *out = new TextRange(me, 0, w->length());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection *out) noexcept override {
        Words *w = open();
        *out = w && w->selects() ? SupportedTextSelection_Single : SupportedTextSelection_None;
        return w ? S_OK : GONE;
    }
    HRESULT STDMETHODCALLTYPE RangeFromAnnotation(IRawElementProviderSimple *, ITextRangeProvider **out) noexcept override { *out = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetCaretRange(BOOL *active, ITextRangeProvider **out) noexcept override {
        *active = FALSE;
        *out = nullptr;
        Words *w = open();
        if (!w) return GONE;
        if (!w->edits() && !w->selects()) return S_OK;
        Node *n = me.key.get().node;
        *active = n->window()->focused() == n && n->window()->active();
        *out = new TextRange(me, w->caret(), w->caret());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetActiveComposition(ITextRangeProvider **out) noexcept override { return composed(false, out); }
    HRESULT STDMETHODCALLTYPE GetConversionTarget(ITextRangeProvider **out) noexcept override { return composed(true, out); }

private:
    Words *open() const { Window *v; At a; return me.open(v, a) ? wordsOf(a) : nullptr; }
    /// Nothing, when nothing is composed.
    HRESULT composed(bool target, ITextRangeProvider **out) const {
        *out = nullptr;
        if (!open()) return GONE;
        const Range r = composition(me.key.get().node, target);
        if (r.length) *out = new TextRange(me, r.at, r.end());
        return S_OK;
    }
    HRESULT one(Range r, SAFEARRAY **out) const {
        *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 1);
        if (!*out) return E_OUTOFMEMORY;
        Com<ITextRangeProvider> range;
        range.Attach(new TextRange(me, r.at, r.end()));
        LONG i = 0;
        return SafeArrayPutElement(*out, &i, range.Get());
    }
};
IUnknown *textPattern(const Handle &h) { return static_cast<ITextProvider2 *>(new TextPattern(h)); }
}
