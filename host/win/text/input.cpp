// A text store for the Text Services Framework: input methods read and change a copy of the text while they hold a lock,
// and when they let go of it, what they did goes to the text as one step.
#include "input.h"
#include "edit.h"
#include "../overlay/menu.h"
#include "../access/access.h"
#include <textstor.h>
#include <msctf.h>
#include <InputScope.h>
#include <initguid.h>
#include <tsattrs.h>
#include <imm.h>
#include <olectl.h>
#include <algorithm>
#include <cmath>
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "imm32.lib")

namespace vein::text {

/// GUID_PROP_INPUTSCOPE, which no library holds.
static const GUID SCOPE = {0x1713dd5a, 0x68e7, 0x4a5b, {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};
static const TsViewCookie VIEW = 1;

/// One for the process, made when a window first gets the keyboard.
struct Framework {
    Com<ITfThreadMgr> threads;
    TfClientId id = TF_CLIENTID_NULL;
    Com<ITfDocumentMgr> none; // has the focus while no text does, so that input methods leave the keys alone
    Com<ITfCategoryMgr> names;
    Com<ITfDisplayAttributeMgr> looks;
    bool tried = false;
    bool start() {
        if (std::exchange(tried, true)) return id != TF_CLIENTID_NULL;
        if (FAILED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&threads))) || FAILED(threads->Activate(&id))) {
            log("no text services, input methods show a window of their own");
            threads.Reset();
            id = TF_CLIENTID_NULL;
            return false;
        }
        threads->CreateDocumentMgr(&none);
        CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&names));
        CoCreateInstance(CLSID_TF_DisplayAttributeMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&looks));
        return true;
    }
    void give(HWND window, ITfDocumentMgr *doc) {
        Com<ITfDocumentMgr> was;
        if (window) threads->AssociateFocus(window, doc, &was);
        // A window in the back does not take the keyboard's services from the one in front.
        if (!window || GetFocus() == window) threads->SetFocus(doc);
    }
    void stop() {
        if (!threads) return;
        threads->SetFocus(nullptr);
        none.Reset(); names.Reset(); looks.Reset();
        threads->Deactivate();
        threads.Reset();
        id = TF_CLIENTID_NULL;
    }
};
static Framework tsf;

class ScopeOf final : public ITfInputScope {
public:
    explicit ScopeOf(InputScope s) : scope(s) {}
    STDMETHODIMP QueryInterface(REFIID id, void **out) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(ITfInputScope)) { *out = nullptr; return E_NOINTERFACE; }
        *out = static_cast<ITfInputScope *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&count); }
    STDMETHODIMP_(ULONG) Release() override { const ULONG n = InterlockedDecrement(&count); if (!n) delete this; return n; }
    STDMETHODIMP GetInputScopes(InputScope **all, UINT *n) override {
        *n = 0;
        *all = static_cast<InputScope *>(CoTaskMemAlloc(sizeof(InputScope)));
        if (!*all) return E_OUTOFMEMORY;
        **all = scope;
        *n = 1;
        return S_OK;
    }
    STDMETHODIMP GetPhrase(BSTR **, UINT *) override { return E_NOTIMPL; }
    STDMETHODIMP GetRegularExpression(BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP GetSRGS(BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP GetXML(BSTR *) override { return E_NOTIMPL; }
private:
    InputScope scope;
    ULONG count = 1;
};

static std::optional<D2D1_COLOR_F> colorOf(const TF_DA_COLOR &c) {
    if (c.type == TF_CT_NONE) return {};
    const COLORREF rgb = c.type == TF_CT_SYSCOLOR ? GetSysColor(c.nIndex) : c.cr;
    return D2D1::ColorF(GetRValue(rgb) / 255.f, GetGValue(rgb) / 255.f, GetBValue(rgb) / 255.f);
}

class Typing::Store final : public ITextStoreACP, public ITfContextOwnerCompositionSink, public ITfTextEditSink {
public:
    static inline Store *typed = nullptr; // of the text with the focus
    Typed *client;            // null once the text is gone, which the framework may learn later
    explicit Store(Typed &c) : client(&c) {}

    // ---- For the text

    bool open() {
        if (doc) return true;
        if (!tsf.start() || FAILED(tsf.threads->CreateDocumentMgr(&doc))) return false;
        take(client->shown());
        TfEditCookie cookie;
        if (FAILED(doc->CreateContext(tsf.id, 0, static_cast<ITextStoreACP *>(this), &context, &cookie)) || FAILED(doc->Push(context.Get()))) { doc.Reset(); context.Reset(); return false; }
        Com<ITfSource> source;
        if (SUCCEEDED(context.As(&source))) source->AdviseSink(__uuidof(ITfTextEditSink), static_cast<ITfTextEditSink *>(this), &edits);
        allow();
        return true;
    }
    void focus(bool on) {
        if (on) typed = this; else if (typed == this) typed = nullptr;
        if (!client || (!on && !doc)) return;
        Window *w = client->shownIn();
        if (on) {
            if (!open()) return;
            sync();
            window = w ? w->hwnd() : nullptr;
            tsf.give(window, doc.Get());
        } else {
            finish();
            Com<ITfDocumentMgr> now;
            if (doc && tsf.threads && SUCCEEDED(tsf.threads->GetFocus(&now)) && now == doc) tsf.give(window, tsf.none.Get());
        }
    }
    void close() {
        finish();
        if (typed == this) typed = nullptr;
        client = nullptr;
        if (!doc) return;
        if (tsf.threads) {
            Com<ITfDocumentMgr> now;
            if (SUCCEEDED(tsf.threads->GetFocus(&now)) && now == doc) tsf.give(window && IsWindow(window) ? window : nullptr, tsf.none.Get());
            Com<ITfSource> source;
            if (edits != TF_INVALID_COOKIE && SUCCEEDED(context.As(&source))) source->UnadviseSink(edits);
            doc->Pop(TF_POPF_ALL);
        }
        context.Reset(); doc.Reset(); view.Reset();
    }
    bool composing() const { return view != nullptr; }
    void finish() {
        Com<ITfContextOwnerCompositionServices> services;
        if (view && context && !lock && SUCCEEDED(context.As(&services))) services->TerminateComposition(nullptr);
    }
    /// Whether input methods may work here.
    void allow() {
        Com<ITfCompartmentMgr> all;
        Com<ITfCompartment> off;
        if (!context || FAILED(context.As(&all)) || FAILED(all->GetCompartment(GUID_COMPARTMENT_KEYBOARD_DISABLED, &off))) return;
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_I4;
        v.lVal = client && client->takes() != Typed::Takes::All;
        off->SetValue(tsf.id, &v);
        if (sink && wants & TS_AS_STATUS_CHANGE) sink->OnStatusChange(status());
    }
    /// Takes over the text as it is, and tells the framework how it differs from what that knows.
    void sync() {
        if (!client || !doc) return;
        if (lock) { late = true; return; }
        const Typed::Shown s = client->shown();
        const bool same = s.base == base;
        const Change c = same ? difference(text, s.text, uint32_t(std::min<size_t>(s.to - s.base, text.size()))) : Change{0, uint32_t(text.size()), s.text};
        const bool words = c.length || !c.with.empty(), chosen = !same || s.from != base + from || s.to != base + to;
        take(s);
        if (!words && !chosen) return;
        Com<ITextStoreACPSink> to = sink;
        if (!to) return;
        if (words && wants & TS_AS_TEXT_CHANGE) {
            const TS_TEXTCHANGE t{LONG(c.at), LONG(c.at + c.length), LONG(c.at + c.with.size())};
            to->OnTextChange(0, &t);
        }
        if (chosen && wants & TS_AS_SEL_CHANGE) to->OnSelectionChange();
        placed();
    }
    /// Something around it scrolled or was laid out: says so when the text is somewhere else for it.
    void follow() {
        if (!client || lock) return;
        const Rect now = client->box();
        if (now.x == last.x && now.y == last.y && now.w == last.w && now.h == last.h) return;
        last = now;
        placed();
    }
    void placed() {
        if (lock || !client) return;
        if (Com<ITextStoreACPSink> to = sink; to && wants & TS_AS_LAYOUT_CHANGE) to->OnLayoutChange(TS_LC_CHANGE, VIEW);
    }

    // ---- IUnknown

    STDMETHODIMP QueryInterface(REFIID id, void **out) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(ITextStoreACP)) *out = static_cast<ITextStoreACP *>(this);
        else if (id == __uuidof(ITfContextOwnerCompositionSink)) *out = static_cast<ITfContextOwnerCompositionSink *>(this);
        else if (id == __uuidof(ITfTextEditSink)) *out = static_cast<ITfTextEditSink *>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&count); }
    STDMETHODIMP_(ULONG) Release() override { const ULONG n = InterlockedDecrement(&count); if (!n) delete this; return n; }

    // ---- ITextStoreACP

    STDMETHODIMP AdviseSink(REFIID id, IUnknown *one, DWORD mask) override {
        if (id != __uuidof(ITextStoreACPSink) || !one) return E_INVALIDARG;
        Com<IUnknown> now, was;
        one->QueryInterface(IID_PPV_ARGS(&now));
        if (sink) sink.As(&was);
        if (sink && now != was) return CONNECT_E_ADVISELIMIT;
        wants = mask;
        return sink ? S_OK : one->QueryInterface(IID_PPV_ARGS(&sink));
    }
    STDMETHODIMP UnadviseSink(IUnknown *one) override {
        Com<IUnknown> now, was;
        if (!sink || !one) return CONNECT_E_NOCONNECTION;
        one->QueryInterface(IID_PPV_ARGS(&now));
        sink.As(&was);
        if (now != was) return CONNECT_E_NOCONNECTION;
        sink.Reset();
        wants = 0;
        return S_OK;
    }
    STDMETHODIMP RequestLock(DWORD flags, HRESULT *session) override {
        if (!session) return E_INVALIDARG;
        if (!sink || !client) return E_UNEXPECTED;
        if (lock) {
            if (flags & TS_LF_SYNC) *session = TS_E_SYNCHRONOUS;
            else { pending |= flags & TS_LF_READWRITE; *session = TS_S_ASYNC; }
            return S_OK;
        }
        const Com<Store> stays(this);
        *session = grant(flags & TS_LF_READWRITE);
        while (pending) grant(std::exchange(pending, 0));
        flush();
        if (std::exchange(late, false)) sync();
        return S_OK;
    }
    STDMETHODIMP GetStatus(TS_STATUS *s) override {
        if (!s) return E_INVALIDARG;
        s->dwDynamicFlags = status();
        s->dwStaticFlags = TS_SS_NOHIDDENTEXT;
        return S_OK;
    }
    STDMETHODIMP QueryInsert(LONG a, LONG b, ULONG, LONG *from, LONG *to) override {
        if (!from || !to || a < 0 || b < a || b > size()) return E_INVALIDARG;
        *from = a; *to = b;
        return S_OK;
    }
    STDMETHODIMP GetSelection(ULONG index, ULONG n, TS_SELECTION_ACP *s, ULONG *got) override {
        if (!s || !got) return E_INVALIDARG;
        *got = 0;
        if (!reads()) return TS_E_NOLOCK;
        if (index != 0 && index != ULONG(TS_DEFAULT_SELECTION)) return TS_E_NOSELECTION;
        if (!n) return S_OK;
        s->acpStart = LONG(from); s->acpEnd = LONG(to);
        s->style.ase = backwards ? TS_AE_START : TS_AE_END;
        s->style.fInterimChar = FALSE;
        *got = 1;
        return S_OK;
    }
    STDMETHODIMP SetSelection(ULONG n, const TS_SELECTION_ACP *s) override {
        if (!n || !s) return E_INVALIDARG;
        if (!writes()) return TS_E_NOLOCK;
        if (s->acpStart < 0 || s->acpEnd < s->acpStart || s->acpEnd > size()) return TS_E_INVALIDPOS;
        from = uint32_t(s->acpStart); to = uint32_t(s->acpEnd);
        backwards = s->style.ase == TS_AE_START && from != to;
        return S_OK;
    }
    STDMETHODIMP GetText(LONG a, LONG b, WCHAR *out, ULONG room, ULONG *got, TS_RUNINFO *runs, ULONG runRoom, ULONG *runCount, LONG *next) override {
        if (got) *got = 0;
        if (runCount) *runCount = 0;
        if (!reads()) return TS_E_NOLOCK;
        if (b == -1) b = size();
        if (a < 0 || b < a || b > size()) return TS_E_INVALIDPOS;
        ULONG n = ULONG(b - a);
        if (room) n = std::min(n, room);
        if (room && out) { text.copy(out, n, size_t(a)); if (got) *got = n; }
        if (runRoom && runs && n) { runs[0] = {n, TS_RT_PLAIN}; if (runCount) *runCount = 1; }
        if (next) *next = a + LONG(n);
        return S_OK;
    }
    STDMETHODIMP SetText(DWORD, LONG a, LONG b, const WCHAR *s, ULONG n, TS_TEXTCHANGE *change) override {
        if (!writes()) return TS_E_NOLOCK;
        if (b == -1) b = size();
        if (a < 0 || b < a || b > size()) return TS_E_INVALIDPOS;
        if (status() & TS_SD_READONLY) return TS_E_READONLY;
        put(uint32_t(a), uint32_t(b), s, n);
        if (change) *change = {a, b, a + LONG(n)};
        return S_OK;
    }
    STDMETHODIMP GetFormattedText(LONG, LONG, IDataObject **out) override { if (out) *out = nullptr; return E_NOTIMPL; }
    STDMETHODIMP GetEmbedded(LONG, REFGUID, REFIID, IUnknown **out) override { if (out) *out = nullptr; return TS_E_NOOBJECT; }
    STDMETHODIMP QueryInsertEmbedded(const GUID *, const FORMATETC *, BOOL *can) override { if (!can) return E_INVALIDARG; *can = FALSE; return S_OK; }
    STDMETHODIMP InsertEmbedded(DWORD, LONG, LONG, IDataObject *, TS_TEXTCHANGE *) override { return TS_E_FORMAT; }
    STDMETHODIMP InsertTextAtSelection(DWORD flags, const WCHAR *s, ULONG n, LONG *a, LONG *b, TS_TEXTCHANGE *change) override {
        const LONG was = LONG(from), end = LONG(to);
        if (flags & TS_IAS_QUERYONLY) {
            if (!reads()) return TS_E_NOLOCK;
            if (a) *a = was;
            if (b) *b = end;
            return S_OK;
        }
        if (!writes()) return TS_E_NOLOCK;
        if (status() & TS_SD_READONLY) return TS_E_READONLY;
        put(from, to, s, n);
        if (!(flags & TS_IAS_NOQUERY)) { if (a) *a = was; if (b) *b = was + LONG(n); }
        if (change) *change = {was, end, was + LONG(n)};
        return S_OK;
    }
    STDMETHODIMP InsertEmbeddedAtSelection(DWORD, IDataObject *, LONG *, LONG *, TS_TEXTCHANGE *) override { return TS_E_FORMAT; }
    STDMETHODIMP RequestSupportedAttrs(DWORD, ULONG n, const TS_ATTRID *all) override { return ask(n, all); }
    STDMETHODIMP RequestAttrsAtPosition(LONG, ULONG n, const TS_ATTRID *all, DWORD) override { return ask(n, all); }
    STDMETHODIMP RequestAttrsTransitioningAtPosition(LONG, ULONG, const TS_ATTRID *, DWORD) override { asked.clear(); return S_OK; }
    STDMETHODIMP FindNextAttrTransition(LONG, LONG, ULONG, const TS_ATTRID *, DWORD, LONG *next, BOOL *found, LONG *offset) override {
        if (!next || !found || !offset) return E_INVALIDARG;
        *next = 0; *found = FALSE; *offset = 0;
        return S_OK;
    }
    STDMETHODIMP RetrieveRequestedAttrs(ULONG n, TS_ATTRVAL *out, ULONG *got) override {
        if (!out || !got) return E_INVALIDARG;
        ULONG i = 0;
        for (; i < n && i < asked.size(); i++) {
            out[i].idAttr = asked[i];
            out[i].dwOverlapId = 0;
            VariantInit(&out[i].varValue);
            if (asked[i] == SCOPE) { out[i].varValue.vt = VT_UNKNOWN; out[i].varValue.punkVal = new ScopeOf(InputScope(client ? client->scope() : 0)); }
            else if (asked[i] == TSATTRID_Text_VerticalWriting) { out[i].varValue.vt = VT_BOOL; out[i].varValue.boolVal = VARIANT_FALSE; }
            else { out[i].varValue.vt = VT_I4; out[i].varValue.lVal = 0; }
        }
        asked.clear();
        *got = i;
        return S_OK;
    }
    STDMETHODIMP GetEndACP(LONG *end) override {
        if (!end) return E_INVALIDARG;
        if (!reads()) return TS_E_NOLOCK;
        *end = size();
        return S_OK;
    }
    STDMETHODIMP GetActiveView(TsViewCookie *v) override { if (!v) return E_INVALIDARG; *v = VIEW; return S_OK; }
    STDMETHODIMP GetACPFromPoint(TsViewCookie, const POINT *at, DWORD flags, LONG *out) override {
        if (!at || !out) return E_INVALIDARG;
        Window *w = client ? client->shownIn() : nullptr;
        if (!w || dirty()) return TS_E_NOLAYOUT;
        POINT p = *at;
        ScreenToClient(w->hwnd(), &p);
        const Point q{p.x / w->scale(), p.y / w->scale()};
        if (!client->box().contains(q) && !(flags & GXFPF_NEAREST)) return TS_E_INVALIDPOINT;
        const uint32_t place = client->placeOf(q);
        if (place < base || place > base + text.size()) return TS_E_INVALIDPOINT;
        *out = LONG(place - base);
        return S_OK;
    }
    STDMETHODIMP GetTextExt(TsViewCookie, LONG a, LONG b, RECT *r, BOOL *clipped) override {
        if (!r || !clipped) return E_INVALIDARG;
        if (!reads()) return TS_E_NOLOCK;
        if (b == -1) b = size();
        if (a < 0 || b < a || b > size()) return TS_E_INVALIDPOS;
        // Set again only once the lock is gone; the framework asks again then.
        if (!client || dirty()) return TS_E_NOLAYOUT;
        const Rect one = client->boxOf(base + uint32_t(a), base + uint32_t(b)), all = client->box();
        *r = pixels(one);
        *clipped = one.x < all.x || one.y < all.y || one.x + one.w > all.x + all.w || one.y + one.h > all.y + all.h;
        return S_OK;
    }
    STDMETHODIMP GetScreenExt(TsViewCookie, RECT *r) override {
        if (!r) return E_INVALIDARG;
        *r = client ? pixels(client->box()) : RECT{};
        return S_OK;
    }
    STDMETHODIMP GetWnd(TsViewCookie, HWND *h) override {
        if (!h) return E_INVALIDARG;
        Window *w = client ? client->shownIn() : nullptr;
        *h = w ? w->hwnd() : window;
        return S_OK;
    }

    // ---- What is composed

    STDMETHODIMP OnStartComposition(ITfCompositionView *v, BOOL *ok) override {
        *ok = client && client->takes() == Typed::Takes::All && !view;
        if (*ok) { view = v; clauses.clear(); }
        return S_OK;
    }
    STDMETHODIMP OnUpdateComposition(ITfCompositionView *, ITfRange *) override { return S_OK; }
    STDMETHODIMP OnEndComposition(ITfCompositionView *) override {
        view.Reset();
        clauses.clear();
        if (!lock) { const Com<Store> stays(this); flush(); }
        return S_OK;
    }
    STDMETHODIMP OnEndEdit(ITfContext *c, TfEditCookie cookie, ITfEditRecord *) override {
        auto now = view ? looksOf(c, cookie) : std::vector<Clause>();
        auto same = [](const Clause &a, const Clause &b) { return a.at == b.at && a.length == b.length && a.line == b.line && a.bold == b.bold; };
        if (now.size() == clauses.size() && std::equal(now.begin(), now.end(), clauses.begin(), same)) return S_OK;
        clauses = std::move(now);
        restyled = true;
        if (!lock) { const Com<Store> stays(this); flush(); }
        return S_OK;
    }

private:
    ~Store() = default;
    Rect last; // where the text was when it was looked at last
    LONG size() const { return LONG(text.size()); }
    bool reads() const { return lock & TS_LF_READ; }
    bool writes() const { return (lock & TS_LF_READWRITE) == TS_LF_READWRITE; }
    bool dirty() const { return text != was; }
    DWORD status() const { return client && client->takes() == Typed::Takes::Nothing ? TS_SD_READONLY : 0; }
    HRESULT grant(DWORD how) {
        if (!sink) return E_UNEXPECTED;
        lock = how;
        const Com<ITextStoreACPSink> to = sink;
        const HRESULT hr = to->OnLockGranted(how);
        lock = 0;
        return hr;
    }
    HRESULT ask(ULONG n, const TS_ATTRID *all) {
        asked.clear();
        for (ULONG i = 0; all && i < n; i++) if (all[i] == SCOPE || all[i] == TSATTRID_Text_VerticalWriting || all[i] == TSATTRID_Text_Orientation) asked.push_back(all[i]);
        return S_OK;
    }
    void put(uint32_t a, uint32_t b, const WCHAR *s, ULONG n) {
        text.replace(a, b - a, s ? s : L"", s ? n : 0);
        from = to = a + uint32_t(n);
        backwards = false;
    }
    void take(const Typed::Shown &s) {
        text = s.text;
        was = text;
        base = s.base;
        const uint32_t n = uint32_t(text.size());
        from = std::min(s.from - std::min(s.from, base), n);
        to = std::min(s.to - std::min(s.to, base), n);
        backwards = s.backwards;
        wasFrom = from; wasTo = to;
    }
    std::pair<uint32_t, uint32_t> extent(ITfRange *r) const {
        Com<ITfRangeACP> places;
        LONG at = 0, n = 0;
        if (!r || FAILED(r->QueryInterface(IID_PPV_ARGS(&places))) || FAILED(places->GetExtent(&at, &n))) return {0, 0};
        at = std::clamp(at, 0l, size());
        return {uint32_t(at), uint32_t(std::clamp(n, 0l, size() - at))};
    }
    std::vector<Clause> looksOf(ITfContext *c, TfEditCookie cookie) {
        std::vector<Clause> all;
        Com<ITfRange> whole;
        Com<ITfProperty> looks;
        Com<IEnumTfRanges> parts;
        if (!tsf.names || !tsf.looks || FAILED(view->GetRange(&whole)) || FAILED(c->GetProperty(GUID_PROP_ATTRIBUTE, &looks)) || FAILED(looks->EnumRanges(cookie, &parts, whole.Get())) || !parts) return all;
        for (;;) {
            Com<ITfRange> part;
            ULONG n = 0;
            if (parts->Next(1, &part, &n) != S_OK || !n) break;
            VARIANT v;
            VariantInit(&v);
            GUID name;
            Com<ITfDisplayAttributeInfo> info;
            TF_DISPLAYATTRIBUTE look;
            const auto [at, length] = extent(part.Get());
            if (length && SUCCEEDED(looks->GetValue(cookie, part.Get(), &v)) && v.vt == VT_I4 && SUCCEEDED(tsf.names->GetGUID(TfGuidAtom(v.lVal), &name))
                && SUCCEEDED(tsf.looks->GetDisplayAttributeInfo(name, &info, nullptr)) && info && SUCCEEDED(info->GetAttributeInfo(&look))) {
                Clause one;
                one.at = base + at; one.length = length;
                one.line = look.lsStyle == TF_LS_SOLID ? Clause::SOLID : look.lsStyle == TF_LS_DOT ? Clause::DOTTED : look.lsStyle == TF_LS_DASH ? Clause::DASHED : look.lsStyle == TF_LS_SQUIGGLE ? Clause::WAVY : Clause::NONE;
                one.bold = look.fBoldLine || look.bAttr == TF_ATTR_TARGET_CONVERTED || look.bAttr == TF_ATTR_TARGET_NOTCONVERTED;
                one.ink = colorOf(look.crText); one.back = colorOf(look.crBk); one.rule = colorOf(look.crLine);
                all.push_back(one);
            }
            VariantClear(&v);
        }
        return all;
    }
    /// Hands on what changed while the lock was held.
    void flush() {
        if (!client) return;
        Composed c;
        if (view) {
            Com<ITfRange> r;
            view->GetRange(&r);
            const auto [at, n] = extent(r.Get());
            c.composing = true;
            c.start = base + at; c.count = n;
            c.clauses = clauses;
        }
        Change d = difference(was, text, wasTo);
        if (!d.length && d.with.empty() && from == wasFrom && to == wasTo && !restyled && c.composing == told && c.start == toldAt && c.count == toldCount) return;
        restyled = false;
        if (c.composing || told) {
            // What is final is what stands where it was composed.
            const uint32_t at = c.composing ? c.start : toldAt, n = c.composing ? c.count : uint32_t(std::max<int64_t>(int64_t(toldCount) - d.length + int64_t(d.with.size()), 0));
            access::Range target;
            for (const Clause &one : c.clauses) if (one.bold) { target = {one.at, one.length}; break; }
            const size_t from = std::min<size_t>(at - std::min(at, base), text.size());
            access::composes(client->shownIn(), std::wstring_view(text).substr(from, n), {at, n}, target, !c.composing);
        }
        told = c.composing; toldAt = c.start; toldCount = c.count;
        was = text; wasFrom = from; wasTo = to;
        c.at = base + d.at; c.length = d.length; c.text = std::move(d.with);
        c.from = base + (backwards ? to : from); c.to = base + (backwards ? from : to);
        client->type(c);
        // It may have taken less, and the app may have answered with another text.
        sync();
        placed();
    }
    RECT pixels(Rect r) const {
        Window *w = client ? client->shownIn() : nullptr;
        if (!w) return {};
        const POINT a = w->screen({r.x, r.y}), b = w->screen({r.x + r.w, r.y + r.h});
        // Some take a box without a width for none at all.
        return {a.x, a.y, std::max(b.x, a.x + 1), std::max(b.y, a.y + 1)};
    }

    ULONG count = 1;
    Com<ITfDocumentMgr> doc;
    Com<ITfContext> context;
    Com<ITextStoreACPSink> sink;
    Com<ITfCompositionView> view;
    HWND window = nullptr;
    DWORD wants = 0, edits = TF_INVALID_COOKIE, lock = 0, pending = 0;
    bool late = false, restyled = false, told = false;
    uint32_t toldAt = 0, toldCount = 0;
    std::vector<TS_ATTRID> asked;
    std::vector<Clause> clauses;
    // The copy the framework works on, places from `base` on, and what the text last said or was told
    std::wstring text, was;
    uint32_t base = 0, from = 0, to = 0, wasFrom = 0, wasTo = 0;
    bool backwards = false;
};

Typing::Typing(Typed &client) : store(new Store(client)) {}
Typing::~Typing() { store->close(); store->Release(); }
void Typing::focus(bool on) { store->focus(on); }
void Typing::changed() { store->sync(); }
void Typing::placed() { store->placed(); }
bool Typing::composing() const { return store->composing(); }
void Typing::finish() { store->finish(); }
void Typing::renewed() { store->allow(); }
void Typing::message(UINT msg) {
    if (tsf.threads || (msg != WM_IME_STARTCOMPOSITION && msg != WM_IME_COMPOSITION) || !store->client) return;
    Window *w = store->client->shownIn();
    HIMC c = w ? ImmGetContext(w->hwnd()) : nullptr;
    if (!c) return;
    const Typed::Shown s = store->client->shown();
    const Rect r = store->client->boxOf(s.to, s.to);
    COMPOSITIONFORM form{CFS_POINT, {LONG(std::lround(r.x * w->scale())), LONG(std::lround(r.y * w->scale()))}, {}};
    ImmSetCompositionWindow(c, &form);
    ImmReleaseContext(w->hwnd(), c);
}

bool eats(const MSG &m) {
    const bool down = m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN;
    if ((!down && m.message != WM_KEYUP && m.message != WM_SYSKEYUP) || m.wParam == VK_PROCESSKEY || !tsf.threads || !Typing::current()) return false;
    // A menu hears the keys while the text keeps the focus.
    if (menu::isOpen() || menu::barShows()) return false;
    Com<ITfKeystrokeMgr> keys;
    if (FAILED(tsf.threads.As(&keys))) return false;
    BOOL takes = FALSE;
    if (FAILED(down ? keys->TestKeyDown(m.wParam, m.lParam, &takes) : keys->TestKeyUp(m.wParam, m.lParam, &takes)) || !takes) return false;
    takes = FALSE;
    if (FAILED(down ? keys->KeyDown(m.wParam, m.lParam, &takes) : keys->KeyUp(m.wParam, m.lParam, &takes)) || !takes) return false;
    if (m.message == WM_SYSKEYDOWN && m.wParam != VK_MENU) menu::altUsed();
    return true;
}

// ---- For scripts: what an input method would do

static struct { bool on = false; uint32_t at = 0, count = 0; } played;
void Typing::follow(bool moved) { if (!Store::typed) return; if (moved) Store::typed->placed(); else Store::typed->follow(); }
Typed *Typing::current() { return Store::typed ? Store::typed->client : nullptr; }
/// Puts `s` in place of what was composed, else of the selection and `back` places in front of it.
void Typing::play(const std::wstring &s, uint32_t caret, uint32_t back, bool composing) {
    Typed *t = current();
    if (!t) { played.on = false; return; }
    const Typed::Shown now = t->shown();
    const uint32_t low = std::min(now.from, now.to), high = std::max(now.from, now.to), n = uint32_t(s.size());
    Composed c;
    if (played.on && played.at + played.count <= now.base + now.text.size()) { c.at = played.at; c.length = played.count; }
    else { c.at = low - std::min(back, low); c.length = high - c.at; }
    c.text = s;
    c.from = c.to = c.at + std::min(caret, n);
    c.composing = composing;
    if (composing) { c.start = c.at; c.count = n; c.clauses.push_back({c.at, n, Clause::DOTTED, false, {}, {}, {}}); }
    played.on = composing; played.at = c.at; played.count = n;
    t->type(c);
}

VEIN_LOAD {
    using Words = std::vector<std::string>;
    auto word = [](const Words &w, size_t i) { return i < w.size() ? wide(w[i]) : std::wstring(); };
    auto number = [](const Words &w, size_t i, uint32_t other) { return i < w.size() ? uint32_t(std::max(atoi(w[i].c_str()), 0)) : other; };
    const uint32_t END = UINT32_MAX;
    // `mark eral 0`: composed text with the caret before it.
    onVerb("mark", [=](const Words &w) { Typing::play(word(w, 1), number(w, 2, END), 0, true); });
    onVerb("unmark", [=](const Words &) {
        if (!played.on || !Typing::current()) return;
        const Typed::Shown s = Typing::current()->shown();
        Typing::play(s.text.substr(std::min<size_t>(played.at - std::min(played.at, s.base), s.text.size()), played.count), END, 0, false);
    });
    // `markover several 3 3`: over the last letters typed.
    onVerb("markover", [=](const Words &w) { Typing::play(word(w, 1), number(w, 2, END), number(w, 3, 0), true); });
    onVerb("commit", [=](const Words &w) { Typing::play(word(w, 1), END, 0, false); });
    // `predict e ral`: a key in place of the guess, and the rest of the guess behind the caret.
    onVerb("predict", [=](const Words &w) { Typing::play(word(w, 1), END, 0, false); if (w.size() > 2) Typing::play(word(w, 2), 0, 0, true); });
    // Where no text has the focus, input methods have nothing to type in.
    hooks().focused = [](Window &w) { if (Node *n = w.focused(); !(n && n->types()) && tsf.start()) tsf.give(w.hwnd(), tsf.none.Get()); };
    hooks().scrolled = [](Node &) { Typing::follow(); };
    hooks().settled = [] { Typing::follow(); };
    hooks().message = [](Window &, UINT msg, WPARAM, LPARAM, LRESULT &) { if (msg == WM_MOVE || msg == WM_SIZE) Typing::follow(true); return false; };
    atEnd([] { tsf.stop(); });
}
}
