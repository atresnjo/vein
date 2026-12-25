// What provider.cpp and range.cpp share: the values COM passes, and an element that is found again for each call.
#pragma once
#include "tree.h"
#include <ole2.h>
#include <oleauto.h>
#include <UIAutomation.h>
#include <cmath>

namespace vein::access {

/// An element as a provider keeps it: a node may be gone when it is asked again, and a window too.
struct Handle {
    uint64_t root = 0;        // the root node's id of its window, when it is the window itself
    Key key;                  // else what it is
    static Handle of(Window &w, At a) { remember(w); Handle h; if (a) h.key = Key(a); else h.root = w.root()->id; return h; }
    /// Finds it. False when it is gone, or no longer in a window.
    bool open(Window *&w, At &a) const {
        a = {};
        if (root) { w = windowOf(root); return w; }
        a = key.get();
        w = a ? a.node->window() : nullptr;
        if (!w || hiddenIn(a.node)) return false;
        if (isCaption(a.part)) return listsCaption(*w);
        if (a.part >= ACTION) { const Said *s = saidOf(a.node); return s && a.part - ACTION < s->actions.size(); }
        return true;
    }
    bool operator==(const Handle &o) const { return root == o.root && key == o.key; }
};

inline HRESULT give(VARIANT *v, bool b) { v->vt = VT_BOOL; v->boolVal = b ? VARIANT_TRUE : VARIANT_FALSE; return S_OK; }
inline HRESULT give(VARIANT *v, int n) { v->vt = VT_I4; v->lVal = n; return S_OK; }
inline HRESULT give(VARIANT *v, double n) { v->vt = VT_R8; v->dblVal = n; return S_OK; }
inline HRESULT give(VARIANT *v, std::wstring_view s) { v->bstrVal = SysAllocStringLen(s.data(), UINT(s.size())); v->vt = v->bstrVal ? VT_BSTR : VT_EMPTY; return v->bstrVal ? S_OK : E_OUTOFMEMORY; }
inline HRESULT give(VARIANT *v, IUnknown *owned) { v->vt = VT_UNKNOWN; v->punkVal = owned; return S_OK; }
struct Variant : VARIANT {
    Variant() { VariantInit(this); }
    template <class T> explicit Variant(T value) { VariantInit(this); give(this, value); }
    ~Variant() { VariantClear(this); }
    Variant(const Variant &) = delete;
    Variant &operator=(const Variant &) = delete;
};
/// Several elements of a window; null for none, as UI Automation wants it.
SAFEARRAY *several(Window &w, const std::vector<At> &all);
inline Rect screenOf(Window &w, Rect r) {
    const float k = w.scale();
    const POINT o = w.screen({0, 0});
    return {o.x + r.x * k, o.y + r.y * k, r.w * k, r.h * k};
}
inline Point windowPoint(Window &w, double x, double y) {
    POINT o = w.screen({0, 0});
    const float k = w.scale();
    return {float((x - o.x) / k), float((y - o.y) / k)};
}

/// Counts who holds a COM object of ours.
template <class... I> class Counted : public I... {
public:
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return ULONG(InterlockedIncrement(&count)); }
    ULONG STDMETHODCALLTYPE Release() noexcept override { const LONG n = InterlockedDecrement(&count); if (!n) delete this; return ULONG(n); }
protected:
    virtual ~Counted() = default;
private:
    LONG count = 1;
};

/// The element a provider of ours is for; false for one of somebody else.
bool handleOf(IUnknown *provider, Handle &h);
/// What a node reads and edits, or null.
Words *wordsOf(const At &a);

/// The Text pattern of an element that has `Words`. range.cpp
IUnknown *textPattern(const Handle &h);
/// Its text changed: the ranges somebody holds of it move along.
void followWords(Node *n);
/// What an input method composes in it, or the part of that which is being converted; empty when nothing is. notice.cpp
Range composition(Node *n, bool target);
}
