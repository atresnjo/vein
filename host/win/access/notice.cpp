// What assistive technology hears without asking: what changed with a batch, the focus, live regions and announcements;
// and the user's settings for it, as Blood hears them.
#include "uia.h"
#include "../system/system.h"
#include <algorithm>
#include <map>
#include <set>
#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")

namespace vein::access {

bool listening() { return UiaClientsAreListening(); }

static Com<IRawElementProviderSimple> made(Window &w, At a) { Com<IRawElementProviderSimple> p; p.Attach(provide(w, a)); return p; }

// ---- What an element was last

struct Was {
    uint32_t role = 0, checked = 0, expanded = 0;
    bool disabled = false, busy = false, invalid = false, chosen = false, writes = false;
    float now = 0;
    int64_t row = -1;
    std::string name, value, hint, more;
    std::vector<Key> in;
    /// A long list gave this node to another row: nothing of it changed for the user.
    bool other = false;
};
using Picture = std::map<Key, Was>;
/// By the ids of the windows' roots.
static auto &pictures() { static auto &all = *new std::map<uint64_t, Picture>; return all; }

static const size_t MOST = 20000; // elements of one window that are followed
static std::vector<Key> keysOf(const std::vector<At> &all) { return {all.begin(), all.end()}; }
static void take(At a, bool other, const Picture &before, Picture &now, int deep) {
    if (now.size() >= MOST || deep > 100) return;
    const Key key(a);
    const About b = about(a);
    Was w;
    w.role = b.role; w.checked = b.checked; w.expanded = b.expanded;
    w.disabled = b.disabled; w.busy = b.busy; w.invalid = b.invalid;
    w.writes = b.steps || b.sets;
    w.chosen = in(b.role, CHOSEN) && isChosen(a);
    w.now = b.now;
    w.row = b.row;
    w.name = nameOf(a);
    Words *t = wordsOf(a);
    if (!t || !t->edits()) w.value = b.value; // `wordsChanged` tells what is typed
    w.hint = b.hint;
    w.more = moreOf(a);
    if (auto i = before.find(key); i != before.end()) other = other || i->second.row != w.row;
    w.other = other;
    const auto inIt = childrenOf(a);
    w.in = keysOf(inIt);
    now[key] = std::move(w);
    for (At c : inIt) take(c, other, before, now, deep + 1);
}

static void property(IRawElementProviderSimple *p, PROPERTYID id, const VARIANT &was, const VARIANT &is) { UiaRaiseAutomationPropertyChangedEvent(p, id, was, is); }
template <class T> static void turned(IRawElementProviderSimple *p, PROPERTYID id, const T &was, const T &is) { const Variant a(was), b(is); property(p, id, a, b); }
static void words(IRawElementProviderSimple *p, PROPERTYID id, const std::string &was, const std::string &is) {
    const std::wstring a = wide(was), b = wide(is);
    turned(p, id, std::wstring_view(a), std::wstring_view(b));
}
static int toggled(uint32_t checked) { return checked == 2 ? ToggleState_On : checked == 3 ? ToggleState_Indeterminate : ToggleState_Off; }
static int opened(uint32_t expanded) { return expanded == 2 ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed; }

/// What opened or closed, for those who follow menus, tooltips and dialogs.
static EVENTID opens(uint32_t role) { return role == R_MENU ? UIA_MenuOpenedEventId : role == R_TOOLTIP ? UIA_ToolTipOpenedEventId : role == R_DIALOG || role == R_ALERT_DIALOG ? UIA_Window_WindowOpenedEventId : 0; }
static EVENTID closes(uint32_t role) { return role == R_MENU ? UIA_MenuClosedEventId : role == R_TOOLTIP ? UIA_ToolTipClosedEventId : role == R_DIALOG || role == R_ALERT_DIALOG ? UIA_Window_WindowClosedEventId : 0; }

static void tellFocus();
static void compare(uint64_t root) {
    Window *w = windowOf(root);
    if (!w || !w->root()) { pictures().erase(root); return; }
    const bool first = !pictures().count(root);
    Picture now;
    const Picture before = std::exchange(pictures()[root], {});
    // A panel off the screen holds nothing: its menu closed.
    const auto top = w->open() || !w->panel() ? childrenOf(*w) : std::vector<At>();
    {
        Was window;
        window.in = keysOf(top);
        now[Key()] = std::move(window);
    }
    for (At a : top) take(a, false, before, now, 0);
    // Kept before anything is told: who is told may ask, and what it does may change things again.
    pictures()[root] = now;
    // A window is there before anybody looks; a panel opens with what is in it.
    if (first && !w->panel()) return;

    struct Choice { std::vector<Key> on, off; };
    std::map<Key, Choice> choices;
    std::vector<Key> restructured;
    std::vector<std::pair<Key, EVENTID>> events;
    std::vector<std::pair<Key, const Was *>> changed;
    std::vector<EVENTID> closed;
    for (auto &[key, is] : now) {
        const auto i = before.find(key);
        if (i == before.end()) {
            if (const EVENTID e = opens(is.role)) events.push_back({key, e});
            // What came chosen is news in a list that was there: a tab that opened.
            if (is.chosen && !first) if (At a = key.get()) if (At holder = around(a, CHOOSING); holder && before.count(Key(holder))) choices[Key(holder)].on.push_back(key);
            continue;
        }
        const Was &was = i->second;
        if (was.in != is.in) restructured.push_back(key);
        if (is.other || !key.id) continue;
        if (was.chosen != is.chosen) if (At a = key.get()) if (At holder = around(a, CHOOSING)) (is.chosen ? choices[Key(holder)].on : choices[Key(holder)].off).push_back(key);
        changed.push_back({key, &was});
    }
    for (auto &[key, was] : before) if (!now.count(key)) if (const EVENTID e = closes(was.role)) closed.push_back(e);

    // From here on anything may be gone after each call.
    auto live = [&](const Key &key) -> Com<IRawElementProviderSimple> {
        Window *v = windowOf(root);
        const At a = key.get();
        if (!v || (key.id && (!a || a.node->window() != v))) return nullptr;
        return made(*v, a);
    };
    // Each has all that is around it read again, so many are told as one.
    if (restructured.size() > 12 || first) restructured.assign(1, Key());
    for (const Key &key : restructured) if (auto p = live(key)) UiaRaiseStructureChangedEvent(p.Get(), StructureChangeType_ChildrenInvalidated, nullptr, 0);
    for (EVENTID e : closed) if (auto p = live(Key())) UiaRaiseAutomationEvent(p.Get(), e);
    for (auto &[key, e] : events) if (auto p = live(key)) UiaRaiseAutomationEvent(p.Get(), e);
    int left = 300;
    for (auto &[key, before] : changed) {
        const Was &was = *before, &is = now[key];
        const bool same = was.name == is.name && was.value == is.value && was.hint == is.hint && was.more == is.more && was.checked == is.checked && was.expanded == is.expanded && was.now == is.now
            && was.disabled == is.disabled && was.busy == is.busy && was.invalid == is.invalid && was.role == is.role && was.writes == is.writes;
        if (same) continue;
        if (!left--) break;
        const auto p = live(key);
        if (!p) continue;
        if (was.role != is.role) {
            const Variant none;
            Variant type;
            p->GetPropertyValue(UIA_ControlTypePropertyId, &type);
            property(p.Get(), UIA_ControlTypePropertyId, none, type);
        }
        if (was.name != is.name) words(p.Get(), UIA_NamePropertyId, was.name, is.name);
        if (was.now != is.now) turned(p.Get(), UIA_RangeValueValuePropertyId, double(was.now), double(is.now));
        if (was.value != is.value) words(p.Get(), UIA_ValueValuePropertyId, was.value, is.value);
        if (was.checked != is.checked) {
            if (in(is.role, bit(R_RADIO) | bit(R_TAB) | bit(R_MENU_RADIO))) turned(p.Get(), UIA_SelectionItemIsSelectedPropertyId, was.checked == 2, is.checked == 2);
            else turned(p.Get(), UIA_ToggleToggleStatePropertyId, toggled(was.checked), toggled(is.checked));
        }
        if (was.expanded != is.expanded) turned(p.Get(), UIA_ExpandCollapseExpandCollapseStatePropertyId, opened(was.expanded), opened(is.expanded));
        if (was.disabled != is.disabled) turned(p.Get(), UIA_IsEnabledPropertyId, !was.disabled, !is.disabled);
        if (was.hint != is.hint) words(p.Get(), UIA_HelpTextPropertyId, was.hint, is.hint);
        if (was.more != is.more) words(p.Get(), UIA_FullDescriptionPropertyId, was.more, is.more);
        if (was.busy != is.busy) words(p.Get(), UIA_ItemStatusPropertyId, was.busy ? "busy" : "", is.busy ? "busy" : "");
        if (was.invalid != is.invalid) turned(p.Get(), UIA_IsDataValidForFormPropertyId, !was.invalid, !is.invalid);
        if (was.writes != is.writes && is.role == R_SLIDER) turned(p.Get(), UIA_RangeValueIsReadOnlyPropertyId, !was.writes, !is.writes);
    }
    // In a table the focus goes with what is chosen.
    if (!choices.empty()) tellFocus();
    for (auto &[key, choice] : choices) {
        const At holder = key.get();
        if (!holder) continue;
        if (choice.on.size() + choice.off.size() > 20) { if (auto p = live(key)) UiaRaiseAutomationEvent(p.Get(), UIA_Selection_InvalidatedEventId); continue; }
        const size_t all = chosenIn(holder).size();
        if (all == 1 && choice.on.size() == 1) { if (auto p = live(choice.on[0])) UiaRaiseAutomationEvent(p.Get(), UIA_SelectionItem_ElementSelectedEventId); continue; }
        for (const Key &one : choice.off) if (auto p = live(one)) UiaRaiseAutomationEvent(p.Get(), UIA_SelectionItem_ElementRemovedFromSelectionEventId);
        for (const Key &one : choice.on) if (auto p = live(one)) UiaRaiseAutomationEvent(p.Get(), UIA_SelectionItem_ElementAddedToSelectionEventId);
    }
}

/// Looks a little later, so that what moves with each frame is not compared with each.
static bool coming;
void noticeSoon() {
    if (coming || !listening()) return;
    coming = true;
    static uint32_t pause = 60;
    after(pause, [] {
        coming = false;
        if (!listening()) { pictures().clear(); return; }
        const double from = now();
        std::set<uint64_t> roots;
        for (auto &[root, picture] : pictures()) roots.insert(root);
        for (Window *w : known()) if (w->open()) {
            // Its panels come and go without anybody asking for them first.
            for (Window *one : windows()) if (one->root() && one->open() && hostOf(one) == hostOf(w)) { remember(*one); roots.insert(one->root()->id); }
            roots.insert(w->root()->id);
        }
        for (uint64_t root : roots) compare(root);
        // A large tree takes longer to walk, and is walked less often: never more than a fifth of the time.
        pause = uint32_t(std::clamp((now() - from) * 4, 60., 1000.));
    });
}

// ---- The focus and the caret, at once

enum { TYPED_THERE = 1, MOVED_THERE = 2 };
static std::vector<std::pair<Ref, int>> texts;
static bool promptly;

/// What an input method composes, and what of it was not told yet.
static struct { Ref in; Range at, target; std::vector<std::pair<std::wstring, bool>> news; } composing;
Range composition(Node *n, bool target) { return n && composing.in.get() == n ? target ? composing.target : composing.at : Range{}; }
static void tellComposition() {
    for (auto &[words, done] : std::exchange(composing.news, {})) {
        Node *n = composing.in.get();
        Window *w = n ? n->window() : nullptr;
        if (!w || hiddenIn(n)) return;
        SAFEARRAY *all = SafeArrayCreateVector(VT_BSTR, 0, 1);
        BSTR s = SysAllocStringLen(words.data(), UINT(words.size()));
        LONG i = 0;
        if (all && s && SUCCEEDED(SafeArrayPutElement(all, &i, s))) UiaRaiseTextEditTextChangedEvent(made(*w, {n, 0}).Get(), done ? TextEditChangeType_CompositionFinalized : TextEditChangeType_Composition, all);
        SysFreeString(s);
        if (all) SafeArrayDestroy(all);
    }
}

static void tellFocus() {
    static Key last;
    static uint64_t lastWindow;
    Window *w;
    const At a = focusNow(w);
    // Coming back to the window tells it again.
    if (!w) { last = Key(); lastWindow = 0; return; }
    const Key key(a);
    if (key == last && w->root()->id == lastWindow) return;
    last = key;
    lastWindow = w->root()->id;
    UiaRaiseAutomationEvent(made(*w, a).Get(), UIA_AutomationFocusChangedEventId);
}
static void tellTexts() {
    for (auto &[ref, what] : std::exchange(texts, {})) {
        Node *n = ref.get();
        Window *w = n ? n->window() : nullptr;
        Words *t = w && !hiddenIn(n) ? wordsOf({n, 0}) : nullptr;
        if (!t) continue;
        const auto p = made(*w, {n, 0});
        std::wstring now;
        const bool value = what & TYPED_THERE && t->edits() && !t->secret() && t->length() <= 4096;
        if (value) now = textOf(*t, {0, t->length()});
        if (what & TYPED_THERE) UiaRaiseAutomationEvent(p.Get(), UIA_Text_TextChangedEventId);
        if (value) { const Variant none, is{std::wstring_view(now)}; property(p.Get(), UIA_ValueValuePropertyId, none, is); }
        if (what & MOVED_THERE) UiaRaiseAutomationEvent(p.Get(), UIA_Text_TextSelectionChangedEventId);
    }
}
static void prompt() {
    if (promptly || !listening()) return;
    promptly = true;
    post([] {
        promptly = false;
        if (!listening()) { texts.clear(); composing.news.clear(); return; }
        tellFocus();
        tellTexts();
        tellComposition();
    });
}
static void textNews(Node *n, int what) {
    if (!n || !listening()) return;
    for (auto &[ref, had] : texts) if (ref.id == n->id) { had |= what; return; }
    texts.push_back({Ref(n), what});
    prompt();
}
void noticeFocus(Window &) { prompt(); }
void focusMoved(Node *) { prompt(); }
void highlighted(Node *n, uint32_t part) { lookAt({n, part}); prompt(); }
void wordsChanged(Node *n) { if (n) followWords(n); textNews(n, TYPED_THERE | MOVED_THERE); }
void composes(Window *w, std::wstring_view words, Range r, Range target, bool done) {
    Node *n = w ? w->focused() : nullptr;
    Words *t = n ? wordsOf({n, 0}) : nullptr;
    // A terminal reads what is composed as nothing that is in it yet.
    if (!t || !t->edits() || t->secret()) { composing.in = Ref(); composing.news.clear(); return; }
    if (composing.in.get() != n) composing.news.clear();
    composing.in = Ref(n);
    composing.at = done ? Range{} : r;
    composing.target = done ? Range{} : target;
    if (!listening()) return;
    composing.news.push_back({std::wstring(words), done});
    prompt();
}
void selectionChanged(Node *n) { textNews(n, MOVED_THERE); }
void changed(Node *n) {
    if (!listening()) return;
    if (Window *w = n ? n->window() : nullptr) remember(*w);
    noticeSoon();
}

// ---- Read aloud

static void say(Window *w, At a, const std::string &text, NotificationProcessing how, const std::wstring &about) {
    if (text.empty() || !w || !w->root() || !listening()) return;
    const std::wstring s = wide(text);
    BSTR words = SysAllocStringLen(s.data(), UINT(s.size())), activity = SysAllocStringLen(about.data(), UINT(about.size()));
    if (words && activity) UiaRaiseNotificationEvent(made(*w, a).Get(), NotificationKind_Other, how, words, activity);
    SysFreeString(words);
    SysFreeString(activity);
}
static std::set<std::string> &announced() { static auto &all = *new std::set<std::string>; return all; }
void announce(std::string_view text, bool urgent) {
    if (text.empty()) return;
    // A live region that shows the same words with this batch does not say them again.
    announced().emplace(text);
    // After the batch: what it is about may bring the window to the front.
    post([s = std::string(text), urgent] { say(front(), {}, s, urgent ? NotificationProcessing_ImportantMostRecent : NotificationProcessing_All, urgent ? L"vein.urgent" : L"vein.announcement"); });
}

// ---- Live regions

static std::map<uint64_t, Ref> regions;
static bool begun; // the first tree is there: what it holds is no news
void follows(Node *n) {
    Said *s = n->get<Said>();
    if (!s) return;
    if (s->live > LIVE_OFF || (s->live == LIVE_AUTO && in(s->role, bit(R_ALERT) | bit(R_STATUS)))) regions[n->id] = Ref(n);
    else if (regions.erase(n->id)) { s->heard = false; s->words.clear(); }
}
static void hear(Node *n) {
    Window *w = n->window();
    if (!w || hiddenIn(n)) return;
    Said *s = n->get<Said>();
    const bool whole = s->live == LIVE_AUTO; // `Alert` and `Status`
    std::vector<std::string> now = whole || !s->label.empty() ? std::vector<std::string>{readAloud(n)} : wordsIn(n);
    if (s->heard && now == s->words) return;
    const bool news = s->heard || (whole && begun);
    const auto had = std::exchange(s->words, now);
    s->heard = true;
    if (!news) return;
    std::string fresh;
    for (const std::string &one : now) if (!one.empty() && std::find(had.begin(), had.end(), one) == had.end() && !announced().count(one)) { if (!fresh.empty()) fresh += ", "; fresh += one; }
    const bool urgent = s->live == LIVE_NOW || (whole && s->role == R_ALERT);
    Node *e = elementOf(n);
    say(w, {e, 0}, fresh, urgent ? NotificationProcessing_ImportantMostRecent : NotificationProcessing_MostRecent, L"vein.live." + std::to_wstring(n->id));
}
static void settled() {
    std::vector<Ref> all;
    for (auto i = regions.begin(); i != regions.end();) if (i->second.get()) { all.push_back(i->second); ++i; } else i = regions.erase(i);
    for (const Ref &r : all) if (Node *n = r.get(); n && n->get<Said>()) hear(n);
    announced().clear();
    begun = true;
    if (!listening()) return;
    prompt(); // what a list highlights moves without the focus
    noticeSoon();
}

// ---- The user's settings

/// Narrator does not set the flag that other screen readers do.
static const wchar_t NARRATOR[] = L"Software\\Microsoft\\Narrator\\NoRoam";
static bool readsAloud() {
    BOOL on = FALSE;
    SystemParametersInfoW(SPI_GETSCREENREADER, 0, &on, 0);
    if (on) return true;
    DWORD runs = 0, size = sizeof runs;
    return RegGetValueW(HKEY_CURRENT_USER, NARRATOR, L"RunningState", RRF_RT_REG_DWORD, nullptr, &runs, &size) == ERROR_SUCCESS && runs == 1;
}
static std::string assist() {
    HIGHCONTRASTW contrast{sizeof contrast, 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0);
    DWORD percent = 100, size = sizeof percent;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Accessibility", L"TextScaleFactor", RRF_RT_REG_DWORD, nullptr, &percent, &size);
    Bytes b;
    b.u32((readsAloud() ? 1 : 0) | (reduceMotion() ? 2 : 0) | (contrast.dwFlags & HCF_HIGHCONTRASTON ? 4 : 0));
    b.f32(float(std::clamp<DWORD>(percent, 100, 225)) / 100);
    return b.b;
}
/// The sources, by their slots, and what each told last.
static std::map<uint32_t, std::string> watching;
static void assistChanged() {
    const std::string now = assist();
    std::vector<uint32_t> tell;
    for (auto &[slot, last] : watching) if (last != now) { last = now; tell.push_back(slot); }
    for (uint32_t slot : tell) if (watching.count(slot)) emit(slot, 2802, 0, now);
}
/// Narrator says that it runs in the registry, and nowhere else.
static void watchNarrator() {
    static HKEY key;
    static HANDLE rung, waits;
    // There from Narrator's first start on; until then it is looked for each time the user comes back to the app.
    if (key || RegOpenKeyExW(HKEY_CURRENT_USER, NARRATOR, 0, KEY_NOTIFY, &key) != ERROR_SUCCESS) return;
    rung = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    static const auto again = [] { RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_THREAD_AGNOSTIC, rung, TRUE); };
    again();
    RegisterWaitForSingleObject(&waits, rung, [](void *, BOOLEAN) { again(); post(assistChanged); }, nullptr, INFINITE, WT_EXECUTEDEFAULT);
}

VEIN_LOAD {
    hooks().settled = settled;
    hooks().focused = [](Window &w) {
        // The keyboard went on: what a screen reader was sent to before is left.
        static std::map<HWND, uint64_t> last;
        const uint64_t now = w.focused() ? w.focused()->id : 0;
        if (std::exchange(last[w.hwnd()], now) != now) lookAt({});
        prompt();
        if (!watching.empty()) { watchNarrator(); post(assistChanged); }
    };
    hooks().scrolled = [](Node &) { noticeSoon(); }; // rows came and went
    onCall("announce", [](uint32_t request, Reader r) {
        const std::string text(r.str());
        announce(text, r.flag());
        reply(request, 0);
    });
    onCall("access-focus", [](uint32_t request, Reader r) {
        const uint64_t low = r.u32(), id = low | uint64_t(r.u32()) << 32;
        // Once the frame it came with is there.
        post([request, id] {
            Node *n = tagged(id);
            // Itself when the keyboard goes there, else what it is read as.
            if (n) focus({canFocus(*n) || !elementOf(n) ? n : elementOf(n), 0});
            reply(request, n ? 0 : 1);
        });
    });
    onSource("assist", [](uint32_t slot, Reader) -> Stop {
        watchNarrator();
        // Told after the batch that asks for it.
        watching[slot] = "";
        post(assistChanged);
        return [slot] { watching.erase(slot); };
    });
    atLaunch([] {
        for (UINT message : {UINT(WM_SETTINGCHANGE), UINT(WM_SYSCOLORCHANGE)}) sys::onMessage(message, [](WPARAM, LPARAM) -> std::optional<LRESULT> { if (!watching.empty()) post(assistChanged); return std::nullopt; });
        return true;
    });
}
}
