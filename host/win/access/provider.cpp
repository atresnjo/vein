// The UI Automation provider: an object for each element somebody asks about, which finds its node again for every
// question, and answers with what tree.cpp says of it. UI Automation calls it on the main thread.
#include "uia.h"
#include <algorithm>
#include <cfloat>
#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

namespace vein::access {

static const HRESULT GONE = HRESULT(UIA_E_ELEMENTNOTAVAILABLE), OFF = HRESULT(UIA_E_ELEMENTNOTENABLED), CANNOT = HRESULT(UIA_E_NOTSUPPORTED), WRONG = HRESULT(UIA_E_INVALIDOPERATION);

static int controlOf(const At &a, const About &b) {
    switch (b.role) {
        case R_BUTTON: case R_SWITCH: return UIA_ButtonControlTypeId;
        case R_SPLIT_BUTTON: return UIA_SplitButtonControlTypeId;
        case R_LINK: return UIA_HyperlinkControlTypeId;
        case R_CHECKBOX: return UIA_CheckBoxControlTypeId;
        case R_RADIO: return UIA_RadioButtonControlTypeId;
        case R_SLIDER: return UIA_SliderControlTypeId;
        case R_TAB: return UIA_TabItemControlTypeId;
        case R_TAB_LIST: return UIA_TabControlTypeId;
        case R_MENU: return UIA_MenuControlTypeId;
        case R_MENU_ITEM: case R_MENU_CHECK: case R_MENU_RADIO: return UIA_MenuItemControlTypeId;
        case R_LIST_BOX: case R_LIST: return UIA_ListControlTypeId;
        case R_OPTION: case R_LIST_ITEM: return UIA_ListItemControlTypeId;
        case R_COMBO: return UIA_ComboBoxControlTypeId;
        case R_TOOLTIP: return UIA_ToolTipControlTypeId;
        case R_TREE: return UIA_TreeControlTypeId;
        case R_TREE_ITEM: return UIA_TreeItemControlTypeId;
        case R_TABLE: return UIA_TableControlTypeId;
        // A grid of rows, or a list whose items stand side by side
        case R_GRID: return rowsOf(a).empty() ? UIA_ListControlTypeId : UIA_DataGridControlTypeId;
        case R_CALENDAR: return UIA_CalendarControlTypeId;
        case R_ROW: case R_CELL: return UIA_DataItemControlTypeId;
        case R_COLUMN_HEADER: return UIA_HeaderItemControlTypeId;
        case R_IMAGE: return UIA_ImageControlTypeId;
        case R_HEADING: case R_TEXT: return UIA_TextControlTypeId;
        case R_FIELD: case R_SEARCH: return UIA_EditControlTypeId;
        case R_DOCUMENT: return UIA_DocumentControlTypeId;
        case R_PROGRESS: return UIA_ProgressBarControlTypeId;
        case R_SPIN: return UIA_SpinnerControlTypeId;
        case R_SCROLL_BAR: return UIA_ScrollBarControlTypeId;
        // One that is dragged is what divides two panes.
        case R_SEPARATOR: return b.steps || b.sets ? UIA_ThumbControlTypeId : UIA_SeparatorControlTypeId;
        case R_STATUS: return UIA_StatusBarControlTypeId;
        case R_TOOLBAR: return UIA_ToolBarControlTypeId;
        case R_DIALOG: case R_ALERT_DIALOG: case R_TAB_PANEL: case R_PANE: return UIA_PaneControlTypeId;
    }
    return UIA_GroupControlTypeId;
}
/// The name of the role in ARIA, which some screen readers go by.
static const wchar_t *ariaOf(uint32_t role) {
    static const wchar_t *const ALL[] = {L"", L"button", L"link", L"checkbox", L"radio", L"radiogroup", L"switch", L"slider", L"tab", L"tablist", L"tabpanel", L"menu", L"menuitem",
        L"menuitemcheckbox", L"menuitemradio", L"listbox", L"option", L"combobox", L"dialog", L"alertdialog", L"alert", L"status", L"tooltip", L"tree", L"treeitem", L"table", L"row", L"cell",
        L"columnheader", L"img", L"heading", L"textbox", L"searchbox", L"progressbar", L"spinbutton", L"scrollbar", L"separator", L"toolbar", L"group", L"list", L"listitem", L"", L"grid"};
    return role < std::size(ALL) ? ALL[role] : L"";
}
static std::wstring ariaStates(const At &a, const About &b) {
    std::wstring s;
    auto add = [&](const wchar_t *one) { if (!s.empty()) s += L';'; s += one; };
    if (b.invalid) add(L"invalid=true");
    if (b.busy) add(L"busy=true");
    if (b.popup) add(L"haspopup=true");
    if (const Said *k = a.part ? nullptr : saidOf(a.node); k && k->current) {
        static const wchar_t *const NOW[] = {L"current=true", L"current=page", L"current=step", L"current=location", L"current=date", L"current=time"};
        add(NOW[std::min(k->current, 6u) - 1]);
    }
    return s;
}

static bool hasRange(const About &b) { return b.max > b.min || b.steps || b.sets; }
static bool isTyped(const At &a, const About &b) {
    if (in(b.role, TYPED)) return true;
    Speaks *k = a.part ? nullptr : speaker(a.node);
    Words *w = k ? k->axWords() : nullptr;
    return w && w->edits();
}
Words *wordsOf(const At &a) { Speaks *k = a.node && !a.part ? speaker(a.node) : nullptr; return k ? k->axWords() : nullptr; }
/// One of several that are chosen from, or a row that is chosen by a press.
static bool canBeChosen(const At &a, const About &b) {
    if (in(b.role, bit(R_OPTION) | bit(R_TREE_ITEM) | bit(R_TAB) | bit(R_RADIO) | bit(R_MENU_RADIO))) return true;
    return in(b.role, CHOSEN) && (b.selected || (b.presses && in(b.role, bit(R_ROW) | bit(R_LIST_ITEM))));
}
static bool canExpand(const About &b) { return b.expanded || (b.popup && b.presses) || b.role == R_COMBO; }
static bool isToggled(const About &b) { return b.checked && !in(b.role, bit(R_RADIO) | bit(R_TAB) | bit(R_MENU_RADIO)); }

static bool has(const At &a, const About &b, PATTERNID pattern) {
    switch (pattern) {
        case UIA_InvokePatternId: return b.presses && !isToggled(b) && !in(b.role, bit(R_RADIO) | bit(R_TAB) | bit(R_CHECKBOX) | bit(R_SWITCH));
        case UIA_TogglePatternId: return isToggled(b);
        case UIA_ExpandCollapsePatternId: return canExpand(b);
        case UIA_SelectionItemPatternId: return canBeChosen(a, b);
        case UIA_SelectionPatternId: case UIA_SelectionPattern2Id: return in(b.role, bit(R_RADIO_GROUP) | bit(R_TAB_LIST) | bit(R_LIST_BOX) | bit(R_TREE) | bit(R_CALENDAR)) || (in(b.role, CHOOSING) && !chosenIn(a).empty());
        case UIA_RangeValuePatternId: return hasRange(b);
        case UIA_ValuePatternId: return isTyped(a, b) || !b.value.empty();
        case UIA_ScrollPatternId: return !a.part && isScroll(a.node);
        case UIA_ScrollItemPatternId: return scrollAround(a.node->parent);
        case UIA_GridPatternId: case UIA_TablePatternId: return in(b.role, TABLES) && !rowsOf(a).empty();
        case UIA_GridItemPatternId: case UIA_TableItemPatternId: return in(b.role, CELLS) && around(a, TABLES);
        case UIA_TextPatternId: case UIA_TextPattern2Id: return wordsOf(a);
        case UIA_TextEditPatternId: { Words *w = wordsOf(a); return w && w->edits(); }
    }
    return false;
}

/// Known by this alone as ours.
static const IID MINE = {0x7d1c5e52, 0x3b0e, 0x4d0a, {0x9c, 0x41, 0x52, 0xe6, 0x0f, 0xa3, 0x7b, 0x18}};

/// Everything at once: which of its patterns an element has is said by `GetPatternProvider`.
class Element final : public Counted<IRawElementProviderSimple2, IRawElementProviderFragment, IRawElementProviderFragmentRoot, IInvokeProvider, IToggleProvider, IExpandCollapseProvider,
                                     ISelectionItemProvider, ISelectionProvider2, IRangeValueProvider, IValueProvider, IScrollProvider, IScrollItemProvider, IGridProvider, IGridItemProvider,
                                     ITableProvider, ITableItemProvider> {
public:
    const Handle me;
    explicit Element(const Handle &h) : me(h) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) noexcept override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(IRawElementProviderSimple)) *out = static_cast<IRawElementProviderSimple *>(this);
        else if (id == __uuidof(IRawElementProviderSimple2)) *out = static_cast<IRawElementProviderSimple2 *>(this);
        else if (id == __uuidof(IRawElementProviderFragment)) *out = static_cast<IRawElementProviderFragment *>(this);
        else if (id == MINE) *out = this;
        else if (me.root) { if (id == __uuidof(IRawElementProviderFragmentRoot)) *out = static_cast<IRawElementProviderFragmentRoot *>(this); }
        else if (id == __uuidof(IInvokeProvider)) *out = static_cast<IInvokeProvider *>(this);
        else if (id == __uuidof(IToggleProvider)) *out = static_cast<IToggleProvider *>(this);
        else if (id == __uuidof(IExpandCollapseProvider)) *out = static_cast<IExpandCollapseProvider *>(this);
        else if (id == __uuidof(ISelectionItemProvider)) *out = static_cast<ISelectionItemProvider *>(this);
        else if (id == __uuidof(ISelectionProvider)) *out = static_cast<ISelectionProvider *>(this);
        else if (id == __uuidof(ISelectionProvider2)) *out = static_cast<ISelectionProvider2 *>(this);
        else if (id == __uuidof(IRangeValueProvider)) *out = static_cast<IRangeValueProvider *>(this);
        else if (id == __uuidof(IValueProvider)) *out = static_cast<IValueProvider *>(this);
        else if (id == __uuidof(IScrollProvider)) *out = static_cast<IScrollProvider *>(this);
        else if (id == __uuidof(IScrollItemProvider)) *out = static_cast<IScrollItemProvider *>(this);
        else if (id == __uuidof(IGridProvider)) *out = static_cast<IGridProvider *>(this);
        else if (id == __uuidof(IGridItemProvider)) *out = static_cast<IGridItemProvider *>(this);
        else if (id == __uuidof(ITableProvider)) *out = static_cast<ITableProvider *>(this);
        else if (id == __uuidof(ITableItemProvider)) *out = static_cast<ITableItemProvider *>(this);
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    // ---- What it is

    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions *out) noexcept override {
        *out = ProviderOptions(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (!a || !has(a, about(a), pattern)) return S_OK;
        if (pattern == UIA_TextPatternId || pattern == UIA_TextPattern2Id || pattern == UIA_TextEditPatternId) *out = textPattern(me);
        else {
            // Whatever pattern it is, UI Automation asks the object for the interface it needs.
            *out = static_cast<IRawElementProviderSimple *>(this);
            AddRef();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT *out) noexcept override {
        VariantInit(out);
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (property == UIA_FrameworkIdPropertyId || property == UIA_ProviderDescriptionPropertyId) return give(out, std::wstring_view(L"Vein"));
        if (!a) return S_OK; // the rest of a window, Windows says itself
        const About b = about(a);
        const Said *s = a.part ? nullptr : saidOf(a.node);
        auto words = [&](const std::string &t) { return t.empty() ? S_OK : give(out, std::wstring_view(wide(t))); };
        switch (property) {
            case UIA_ControlTypePropertyId: return give(out, controlOf(a, b));
            case UIA_LocalizedControlTypePropertyId: { const std::wstring t = calledFor(b.role); return t.empty() ? S_OK : give(out, std::wstring_view(t)); }
            case UIA_NamePropertyId: return words(nameOf(a));
            case UIA_HelpTextPropertyId: return words(b.hint);
            case UIA_FullDescriptionPropertyId: return words(moreOf(a));
            case UIA_AutomationIdPropertyId: return words(b.test);
            case UIA_AcceleratorKeyPropertyId: return words(b.keys);
            case UIA_IsEnabledPropertyId: return give(out, !b.disabled);
            case UIA_IsControlElementPropertyId: case UIA_IsContentElementPropertyId: return give(out, true);
            case UIA_IsKeyboardFocusablePropertyId: return give(out, !b.disabled && (a.part < ACTION && canFocus(*a.node)));
            case UIA_HasKeyboardFocusPropertyId: { Window *now; return give(out, focusNow(now) == a); }
            case UIA_IsOffscreenPropertyId: {
                if (!w->open()) return give(out, true);
                const Rect r = shownOf(a.node, placeOf(a));
                return give(out, r.w <= 0 || r.h <= 0);
            }
            case UIA_IsPasswordPropertyId: { Words *t = wordsOf(a); return give(out, t && t->secret()); }
            case UIA_IsDialogPropertyId: return give(out, b.role == R_DIALOG || b.role == R_ALERT_DIALOG);
            case UIA_ItemStatusPropertyId: return b.busy ? give(out, std::wstring_view(L"busy")) : S_OK;
            case UIA_IsDataValidForFormPropertyId: return give(out, !b.invalid);
            case UIA_LiveSettingPropertyId: {
                const uint32_t live = s ? s->live : LIVE_AUTO;
                if (live == LIVE_NOW || (live == LIVE_AUTO && b.role == R_ALERT)) return give(out, int(Assertive));
                return live == LIVE_POLITE || (live == LIVE_AUTO && b.role == R_STATUS) ? give(out, int(Polite)) : S_OK;
            }
            case UIA_HeadingLevelPropertyId: return b.role == R_HEADING ? give(out, int(HeadingLevel1 + std::clamp(b.level, 1u, 9u) - 1)) : S_OK;
            case UIA_LevelPropertyId: return b.level && b.role != R_HEADING ? give(out, int(b.level)) : S_OK;
            case UIA_PositionInSetPropertyId: case UIA_SizeOfSetPropertyId: {
                if (b.row < 0 || in(b.role, CELLS | bit(R_ROW))) return S_OK;
                const At list = around(a, HOLDING & ~bit(R_GROUP));
                const int64_t n = list ? about(list).rows : 0;
                if (n <= 0) return S_OK;
                return give(out, int(property == UIA_PositionInSetPropertyId ? b.row + 1 : n));
            }
            case UIA_OrientationPropertyId: {
                if (!in(b.role, bit(R_SLIDER) | bit(R_SCROLL_BAR) | bit(R_SEPARATOR) | bit(R_PROGRESS))) return S_OK;
                const Rect r = placeOf(a);
                // A thumb says nothing of the way it goes: what is around it does.
                const Rect around = b.role == R_SLIDER && a.node->parent && !a.part ? placeIn(a.node->parent, {0, 0, a.node->parent->frame.w, a.node->parent->frame.h}) : r;
                return give(out, int(around.h > around.w ? OrientationType_Vertical : OrientationType_Horizontal));
            }
            case UIA_ControllerForPropertyId: return s ? toOne(out, *w, tagged(s->controls)) : S_OK;
            case UIA_DescribedByPropertyId: return s ? toOne(out, *w, tagged(s->about)) : S_OK;
            case UIA_AriaRolePropertyId: { const std::wstring_view t = ariaOf(b.role); return t.empty() ? S_OK : give(out, t); }
            case UIA_AriaPropertiesPropertyId: { const std::wstring t = ariaStates(a, b); return t.empty() ? S_OK : give(out, std::wstring_view(t)); }
            case UIA_CulturePropertyId: {
                if (language().empty()) return S_OK;
                const LCID l = LocaleNameToLCID(wide(language()).c_str(), LOCALE_ALLOW_NEUTRAL_NAMES);
                return l ? give(out, int(LANGIDFROMLCID(l))) : S_OK;
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple **out) noexcept override {
        *out = nullptr;
        if (!me.root) return S_OK;
        Window *w = windowOf(me.root);
        return w ? UiaHostProviderFromHwnd(w->hwnd(), out) : GONE;
    }
    HRESULT STDMETHODCALLTYPE ShowContextMenu() noexcept override {
        Window *w; At a;
        if (HRESULT hr = usable(w, a); FAILED(hr)) return hr;
        return menu(a) ? S_OK : CANNOT;
    }

    // ---- Where it is in the tree

    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection way, IRawElementProviderFragment **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (way == NavigateDirection_FirstChild || way == NavigateDirection_LastChild) {
            const auto all = a ? childrenOf(a) : childrenOf(*w);
            if (!all.empty()) *out = fragment(*w, way == NavigateDirection_FirstChild ? all.front() : all.back());
            return S_OK;
        }
        if (!a) return S_OK; // what is around a window is Windows' own
        const At up = parentOf(a);
        if (way == NavigateDirection_Parent) { *out = fragment(*w, up); return S_OK; }
        const auto all = up ? childrenOf(up) : childrenOf(*w);
        const auto i = std::find(all.begin(), all.end(), a);
        if (i == all.end()) return S_OK;
        if (way == NavigateDirection_NextSibling) { if (i + 1 != all.end()) *out = fragment(*w, i[1]); }
        else if (i != all.begin()) *out = fragment(*w, i[-1]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        if (me.root) return S_OK; // the window's
        const int id[] = {UiaAppendRuntimeId, int(uint32_t(me.key.id)), int(uint32_t(me.key.id >> 32)), int(me.key.part)};
        SAFEARRAY *a = SafeArrayCreateVector(VT_I4, 0, ULONG(std::size(id)));
        if (!a) return E_OUTOFMEMORY;
        for (LONG i = 0; i < LONG(std::size(id)); i++) SafeArrayPutElement(a, &i, const_cast<int *>(&id[i]));
        *out = a;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect *out) noexcept override {
        *out = {};
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (!a) return S_OK; // the window's
        const Rect r = screenOf(*w, placeOf(a));
        *out = {r.x, r.y, r.w, r.h};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY **out) noexcept override { *out = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFocus() noexcept override {
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (a) { focus(a); return S_OK; }
        SetForegroundWindow(w->hwnd());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = new Element(Handle::of(*w, {}));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = fragment(*w, elementUnder(*w, windowPoint(*w, x, y)));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (At f = focusIn(*w)) *out = fragment(*w, f);
        return S_OK;
    }

    // ---- Pressing, switching, opening

    HRESULT STDMETHODCALLTYPE Invoke() noexcept override {
        Window *w; At a;
        if (HRESULT hr = usable(w, a); FAILED(hr)) return hr;
        // It returns before the press does anything: that may open a dialog, which would keep the caller waiting.
        post([h = me] {
            Window *w; At a;
            if (!h.open(w, a) || !press(a)) return;
            if (!UiaClientsAreListening() || !h.open(w, a)) return;
            Com<IRawElementProviderSimple> p;
            p.Attach(provide(*w, a));
            UiaRaiseAutomationEvent(p.Get(), UIA_Invoke_InvokedEventId);
        });
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Toggle() noexcept override {
        Window *w; At a;
        if (HRESULT hr = usable(w, a); FAILED(hr)) return hr;
        return press(a) ? S_OK : WRONG;
    }
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState *out) noexcept override {
        return with(out, [](const About &b) { return b.checked == 2 ? ToggleState_On : b.checked == 3 ? ToggleState_Indeterminate : ToggleState_Off; });
    }
    HRESULT STDMETHODCALLTYPE Expand() noexcept override { return expand(true); }
    HRESULT STDMETHODCALLTYPE Collapse() noexcept override { return expand(false); }
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState *out) noexcept override {
        return with(out, [](const About &b) { return b.expanded == 2 ? ExpandCollapseState_Expanded : b.expanded == 1 || canExpand(b) ? ExpandCollapseState_Collapsed : ExpandCollapseState_LeafNode; });
    }

    // ---- Choosing

    HRESULT STDMETHODCALLTYPE Select() noexcept override { return choose(true, true); }
    HRESULT STDMETHODCALLTYPE AddToSelection() noexcept override { return choose(true, false); }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() noexcept override { return choose(false, false); }
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL *out) noexcept override {
        *out = FALSE;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = isChosen(a);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (At holder = around(a, CHOOSING)) *out = provide(*w, holder);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = several(*w, chosenIn(a));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL *out) noexcept override {
        // Blood does not say; more than one that is chosen does.
        *out = FALSE;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = chosenIn(a).size() > 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL *out) noexcept override { return with(out, [](const About &b) { return BOOL(b.role == R_TAB_LIST); }); }
    HRESULT STDMETHODCALLTYPE get_FirstSelectedItem(IRawElementProviderSimple **out) noexcept override { return chosenAt(out, false); }
    HRESULT STDMETHODCALLTYPE get_LastSelectedItem(IRawElementProviderSimple **out) noexcept override { return chosenAt(out, true); }
    HRESULT STDMETHODCALLTYPE get_CurrentSelectedItem(IRawElementProviderSimple **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (At f = focusIn(*w)) for (At one : chosenIn(a)) if (one == f) { *out = provide(*w, one); return S_OK; }
        return chosenAt(out, false);
    }
    HRESULT STDMETHODCALLTYPE get_ItemCount(int *out) noexcept override {
        *out = 0;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = int(chosenIn(a).size());
        return S_OK;
    }

    // ---- Values

    HRESULT STDMETHODCALLTYPE SetValue(double to) noexcept override {
        Window *w; At a;
        if (HRESULT hr = usable(w, a); FAILED(hr)) return hr;
        const About b = about(a);
        if (std::isnan(to) || (b.max > b.min && (to < b.min || to > b.max))) return E_INVALIDARG;
        return set(a, to) ? S_OK : WRONG;
    }
    HRESULT STDMETHODCALLTYPE get_Value(double *out) noexcept override { return with(out, [](const About &b) { return double(b.now); }); }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL *out) noexcept override {
        *out = TRUE;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        const About b = about(a);
        Words *t = wordsOf(a);
        *out = b.disabled || !(b.steps || b.sets || (t && t->edits()));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Maximum(double *out) noexcept override { return with(out, [](const About &b) { return b.max > b.min && std::isfinite(b.max) ? double(b.max) : DBL_MAX; }); }
    HRESULT STDMETHODCALLTYPE get_Minimum(double *out) noexcept override { return with(out, [](const About &b) { return b.max > b.min && std::isfinite(b.min) ? double(b.min) : -DBL_MAX; }); }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double *out) noexcept override { return with(out, [](const About &b) { return 5 * stepOf(b); }); }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double *out) noexcept override { return with(out, stepOf); }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR to) noexcept override {
        Window *w; At a;
        if (HRESULT hr = usable(w, a); FAILED(hr)) return hr;
        if (!to) return E_INVALIDARG;
        if (Words *t = wordsOf(a); t && t->edits()) { Asking on; return t->write({0, t->length()}, to) ? S_OK : WRONG; }
        wchar_t *end = nullptr;
        const double n = wcstod(to, &end);
        return end != to && !*end && hasRange(about(a)) ? SetValue(n) : WRONG;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR *out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        std::wstring s;
        if (Words *t = wordsOf(a); t && t->edits()) { if (!t->secret()) s = t->slice({0, t->length()}); }
        else s = wide(about(a).value);
        *out = SysAllocStringLen(s.data(), UINT(s.size()));
        return *out ? S_OK : E_OUTOFMEMORY;
    }

    // ---- Scrolling

    HRESULT STDMETHODCALLTYPE Scroll(ScrollAmount across, ScrollAmount down) noexcept override {
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (!a || !isScroll(a.node)) return CANNOT;
        const Scrolled s = scrolled(a.node);
        const auto ways = scrollWays(a.node);
        if ((across != ScrollAmount_NoAmount && !ways.first) || (down != ScrollAmount_NoAmount && !ways.second)) return WRONG;
        auto by = [](ScrollAmount how, float view) {
            switch (how) {
                case ScrollAmount_LargeDecrement: return -0.875f * view;
                case ScrollAmount_SmallDecrement: return -40.f;
                case ScrollAmount_LargeIncrement: return 0.875f * view;
                case ScrollAmount_SmallIncrement: return 40.f;
                default: return 0.f;
            }
        };
        scrollTo(a.node, {s.at.x + by(across, s.view.w), s.at.y + by(down, s.view.h)}, false);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetScrollPercent(double across, double down) noexcept override {
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (!a || !isScroll(a.node)) return CANNOT;
        const Scrolled s = scrolled(a.node);
        const auto ways = scrollWays(a.node);
        for (auto [to, way] : {std::pair{across, ways.first}, {down, ways.second}}) {
            if (to == UIA_ScrollPatternNoScroll) continue;
            if (!way) return WRONG;
            if (!(to >= 0 && to <= 100)) return E_INVALIDARG;
        }
        auto place = [](double to, float now, float least, float most) { return to == UIA_ScrollPatternNoScroll ? now : least + float(to / 100) * std::max(most - least, 0.f); };
        scrollTo(a.node, {place(across, s.at.x, -s.inset[0], s.content.w - s.view.w + s.inset[2]), place(down, s.at.y, -s.inset[1], s.content.h - s.view.h + s.inset[3])}, false);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HorizontalScrollPercent(double *out) noexcept override { return scrollValue(out, true, false); }
    HRESULT STDMETHODCALLTYPE get_VerticalScrollPercent(double *out) noexcept override { return scrollValue(out, false, false); }
    HRESULT STDMETHODCALLTYPE get_HorizontalViewSize(double *out) noexcept override { return scrollValue(out, true, true); }
    HRESULT STDMETHODCALLTYPE get_VerticalViewSize(double *out) noexcept override { return scrollValue(out, false, true); }
    HRESULT STDMETHODCALLTYPE get_HorizontallyScrollable(BOOL *out) noexcept override { return scrolls(out, true); }
    HRESULT STDMETHODCALLTYPE get_VerticallyScrollable(BOOL *out) noexcept override { return scrolls(out, false); }
    HRESULT STDMETHODCALLTYPE ScrollIntoView() noexcept override {
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (!a) return CANNOT;
        scrollIntoView(a.node);
        return S_OK;
    }

    // ---- Tables

    HRESULT STDMETHODCALLTYPE GetItem(int row, int col, IRawElementProviderSimple **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (row < 0 || col < 0 || row >= rowCount(a) || col >= colCount(a)) return E_INVALIDARG;
        // One that is scrolled away is not described, and so is not there.
        if (At c = cellAt(a, row, col)) *out = provide(*w, c);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_RowCount(int *out) noexcept override { return count(out, rowCount); }
    HRESULT STDMETHODCALLTYPE get_ColumnCount(int *out) noexcept override { return count(out, colCount); }
    HRESULT STDMETHODCALLTYPE get_Row(int *out) noexcept override { return cell(out, true); }
    HRESULT STDMETHODCALLTYPE get_Column(int *out) noexcept override { return cell(out, false); }
    HRESULT STDMETHODCALLTYPE get_RowSpan(int *out) noexcept override { *out = 1; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ColumnSpan(int *out) noexcept override { *out = 1; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ContainingGrid(IRawElementProviderSimple **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (At table = around(a, TABLES)) *out = provide(*w, table);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRowHeaders(SAFEARRAY **out) noexcept override { *out = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetColumnHeaders(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = several(*w, inside(a, bit(R_COLUMN_HEADER), TABLES));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_RowOrColumnMajor(RowOrColumnMajor *out) noexcept override { *out = RowOrColumnMajor_RowMajor; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetRowHeaderItems(SAFEARRAY **out) noexcept override { *out = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetColumnHeaderItems(SAFEARRAY **out) noexcept override {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        const At row = around(a, bit(R_ROW)), table = around(a, TABLES);
        if (!row || !table || about(a).role == R_COLUMN_HEADER) return S_OK;
        const int64_t col = colAt(a, row);
        std::vector<At> found;
        for (At h : inside(table, bit(R_COLUMN_HEADER), TABLES)) if (colAt(h, around(h, bit(R_ROW))) == col) found.push_back(h);
        *out = several(*w, found);
        return S_OK;
    }

private:
    static IRawElementProviderFragment *fragment(Window &w, At a) { return new Element(Handle::of(w, a)); }
    HRESULT toOne(VARIANT *out, Window &w, Node *n) {
        n = n && n->window() == &w ? elementOf(n) : nullptr;
        if (!n) return S_OK;
        out->parray = several(w, {{n, 0}});
        out->vt = out->parray ? VT_ARRAY | VT_UNKNOWN : VT_EMPTY;
        return S_OK;
    }
    /// Finds it for something the user does.
    HRESULT usable(Window *&w, At &a) const {
        if (!me.open(w, a)) return GONE;
        if (!a) return CANNOT;
        return about(a).disabled ? OFF : S_OK;
    }
    template <class T, class F> HRESULT with(T *out, F f) const {
        *out = {};
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = f(about(a));
        return S_OK;
    }
    static double stepOf(const About &b) {
        if (b.step > 0) return b.step;
        const double all = double(b.max) - b.min;
        return all > 0 && std::isfinite(all) ? all / 20 : 1;
    }
    HRESULT expand(bool open) {
        Window *w; At a;
        if (HRESULT hr = usable(w, a); FAILED(hr)) return hr;
        const About b = about(a);
        if (!canExpand(b)) return WRONG;
        if ((b.expanded == 2) == open) return S_OK;
        if (!a.part && taps(a.node)) return press(a) ? S_OK : WRONG;
        Asking on;
        Speaks *k = speaker(a.node);
        return k && k->axExpand(a.part, open) ? S_OK : WRONG;
    }
    HRESULT choose(bool on, bool alone) {
        Window *w; At a;
        if (HRESULT hr = usable(w, a); FAILED(hr)) return hr;
        const bool is = isChosen(a);
        const uint32_t role = about(a).role;
        if (!on && !is) return S_OK;
        if (!on && in(role, bit(R_RADIO) | bit(R_TAB) | bit(R_MENU_RADIO))) return WRONG;
        if (on && is && (!alone || chosenIn(around(a, CHOOSING)).size() < 2)) return S_OK;
        if (!a.part && taps(a.node)) {
            // With Ctrl a press adds to what is chosen, or takes one out of it.
            const bool others = !alone && !chosenIn(around(a, CHOOSING)).empty();
            return press(a, !on || others ? M_CTRL : 0) ? S_OK : WRONG;
        }
        Asking asking;
        Speaks *k = speaker(a.node);
        return k && k->axSelect(a.part, on, alone) ? S_OK : WRONG;
    }
    HRESULT chosenAt(IRawElementProviderSimple **out, bool last) {
        *out = nullptr;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        const auto all = chosenIn(a);
        if (!all.empty()) *out = provide(*w, last ? all.back() : all.front());
        return S_OK;
    }
    HRESULT scrollValue(double *out, bool across, bool size) {
        *out = size ? 100 : UIA_ScrollPatternNoScroll;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (!a || !isScroll(a.node)) return CANNOT;
        const auto ways = scrollWays(a.node);
        if (!(across ? ways.first : ways.second)) return S_OK;
        const Scrolled s = scrolled(a.node);
        const float before = s.inset[across ? 0 : 1], after = s.inset[across ? 2 : 3], at = (across ? s.at.x : s.at.y) + before, view = across ? s.view.w : s.view.h;
        const float whole = (across ? s.content.w : s.content.h) + before + after;
        *out = size ? std::clamp(whole > 0 ? view / whole * 100. : 100., 0., 100.) : whole > view ? std::clamp(at / (whole - view) * 100., 0., 100.) : 0;
        return S_OK;
    }
    HRESULT scrolls(BOOL *out, bool across) {
        *out = FALSE;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        if (!a || !isScroll(a.node)) return CANNOT;
        const auto ways = scrollWays(a.node);
        *out = across ? ways.first : ways.second;
        return S_OK;
    }
    HRESULT count(int *out, int64_t (*of)(At)) {
        *out = 0;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        *out = int(of(a));
        return S_OK;
    }
    HRESULT cell(int *out, bool row) {
        *out = 0;
        Window *w; At a;
        if (!me.open(w, a)) return GONE;
        const About b = about(a);
        if (row && b.row >= 0) { *out = int(b.row); return S_OK; }
        if (!row && b.col >= 0) { *out = int(b.col); return S_OK; }
        const At r = around(a, bit(R_ROW)), table = around(a, TABLES);
        if (r) *out = int(row ? (table ? rowAt(r, table) : 0) : colAt(a, r));
        return S_OK;
    }
};

bool handleOf(IUnknown *provider, Handle &h) {
    Com<IUnknown> held;
    if (!provider || FAILED(provider->QueryInterface(MINE, reinterpret_cast<void **>(held.GetAddressOf())))) return false;
    // It answered with the element itself.
    h = reinterpret_cast<Element *>(held.Get())->me;
    return true;
}
IRawElementProviderSimple *provide(Window &w, At a) { return static_cast<IRawElementProviderSimple2 *>(new Element(Handle::of(w, a))); }
SAFEARRAY *several(Window &w, const std::vector<At> &all) {
    if (all.empty()) return nullptr;
    SAFEARRAY *found = SafeArrayCreateVector(VT_UNKNOWN, 0, ULONG(all.size()));
    if (!found) return nullptr;
    LONG i = 0;
    for (At a : all) {
        Com<IRawElementProviderSimple> p;
        p.Attach(provide(w, a));
        SafeArrayPutElement(found, &i, p.Get()); // it holds it from here on
        i++;
    }
    return found;
}

// ---- Windows

LRESULT answer(Window &w, WPARAM wp, LPARAM lp) {
    if (static_cast<LONG>(lp) != UiaRootObjectId || !w.root()) return DefWindowProcW(w.hwnd(), WM_GETOBJECT, wp, lp);
    Com<IRawElementProviderSimple> root;
    root.Attach(provide(w, {}));
    noticeSoon();
    return UiaReturnRawElementProvider(w.hwnd(), wp, lp, root.Get());
}

VEIN_LOAD {
    hooks().object = answer;
    hooks().message = [](Window &w, UINT message, WPARAM, LPARAM, LRESULT &) {
        // UI Automation lets go of all it knows of a window while that is still there.
        if (message == WM_DESTROY) UiaReturnRawElementProvider(w.hwnd(), 0, 0, nullptr);
        return false;
    };
}
}
