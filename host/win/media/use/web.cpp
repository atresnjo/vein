// Adapted from other work and changed; see THIRD_PARTY.md.
//
// Web pages with WebView2: `web` of native/media.blood. A page draws into a visual of its window, which is cut, turned and
// covered like any other content, and gets the pointer from here; the keyboard it takes itself, in a window of its own that
// nobody sees. Everything in WebView2 comes later: what the app asks for before a page is there waits for it.
#if !__has_include(<WebView2.h>)
#error "WebView2.h is missing: run tools/windows/setup"
#endif
#include "web_files.h"
#include "../../access/access.h"
#include "../../drop/drag.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <windowsx.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <cmath>
#include <set>

#pragma comment(lib, "WebView2LoaderStatic.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "windowsapp.lib")

namespace vein::media {
namespace {
using Microsoft::WRL::Callback;

enum { W_SCRIPTS = 1, W_SCROLL = 2, W_ZOOM = 4, W_SWIPES = 8, W_INCOGNITO = 16, W_DECIDE = 32, W_SAVE = 64, W_ASK = 128 };

/// Where a page is said to be that was written by the app and has a folder for its pictures and styles: WebView2 lets no page
/// be at a `file:` address that is not the file's own text. Only this view answers for it.
constexpr const char *FOLDER = "https://vein-files.invalid/";
constexpr const wchar_t *BRIDGE = L"window.vein={postMessage:function(t){window.chrome.webview.postMessage(String(t))}};";

std::string withoutFragment(const std::string &url) { return url.substr(0, url.find('#')); }
/// As browsers count: `https://a.b` is `https://a.b/`.
bool sameDocument(const std::string &a, const std::string &b) {
    const auto plain = [](std::string s) {
        s = withoutFragment(s);
        const size_t at = s.find("://"), path = at == s.npos ? s.npos : s.find_first_of("/?", at + 3);
        if (at != s.npos && path == s.npos) s += '/';
        if (at != s.npos) for (size_t i = 0; i < std::min(path, s.size()); i++) s[i] = char(tolower(static_cast<unsigned char>(s[i])));
        return s;
    };
    return plain(a) == plain(b);
}
std::string typeOf(const std::wstring &file) {
    static const std::pair<const wchar_t *, const char *> ALL[] = {
        {L".html", "text/html; charset=utf-8"}, {L".htm", "text/html; charset=utf-8"}, {L".css", "text/css"}, {L".js", "text/javascript"}, {L".mjs", "text/javascript"},
        {L".json", "application/json"}, {L".svg", "image/svg+xml"}, {L".png", "image/png"}, {L".jpg", "image/jpeg"}, {L".jpeg", "image/jpeg"}, {L".gif", "image/gif"},
        {L".webp", "image/webp"}, {L".avif", "image/avif"}, {L".ico", "image/x-icon"}, {L".woff", "font/woff"}, {L".woff2", "font/woff2"}, {L".ttf", "font/ttf"},
        {L".otf", "font/otf"}, {L".wasm", "application/wasm"}, {L".mp4", "video/mp4"}, {L".webm", "video/webm"}, {L".mp3", "audio/mpeg"}, {L".m4a", "audio/mp4"},
        {L".wav", "audio/wav"}, {L".pdf", "application/pdf"}, {L".txt", "text/plain; charset=utf-8"}, {L".xml", "text/xml"},
    };
    const wchar_t *end = PathFindExtensionW(file.c_str());
    for (auto &[ext, type] : ALL) if (!_wcsicmp(ext, end)) return type;
    return "application/octet-stream";
}
/// Text as JavaScript writes it, which is JSON too.
std::string quoted(std::string_view s) {
    std::string all = "\"";
    char code[8];
    for (size_t i = 0; i < s.size(); i++) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == '"' || c == '\\') { all += '\\'; all += char(c); }
        else if (c < ' ' || c == '<') { snprintf(code, sizeof code, "\\u%04x", c); all += code; }
        // Two characters that end a line in older engines
        else if (c == 0xE2 && i + 2 < s.size() && s[i + 1] == char(0x80) && (s[i + 2] == char(0xA8) || s[i + 2] == char(0xA9))) { all += s[i + 2] == char(0xA8) ? "\\u2028" : "\\u2029"; i += 2; }
        else all += char(c);
    }
    return all + '"';
}
/// Null for what is no failure: the page went elsewhere before it was there.
const char *wrong(COREWEBVIEW2_WEB_ERROR_STATUS status) {
    static const char *const ALL[] = {
        "the page could not be loaded", "the certificate is for another server", "the certificate has expired", "the certificate of this computer has errors",
        "the certificate was revoked", "the certificate is not valid", "the server cannot be reached", "the server took too long", "the server's answer is not valid",
        "the connection was broken off", "the connection was reset", "there is no internet connection", "the server cannot be connected to", "there is no server with this name",
        nullptr, "the server led to a place that is none", "the page could not be loaded", "the server wants to know who asks", "the proxy wants to know who asks",
    };
    return size_t(status) < std::size(ALL) ? ALL[status] : ALL[0];
}

// ---- WebView2 itself: one for the app

using Environment = std::function<void(HRESULT, ICoreWebView2Environment *)>;
struct Browser {
    Com<ICoreWebView2Environment> made;
    std::vector<Environment> waiting;
};
Browser &browser() { static auto &one = *new Browser; return one; }
void environment(Environment then) {
    Browser &b = browser();
    if (b.made) { then(S_OK, b.made.Get()); return; }
    b.waiting.push_back(std::move(then));
    if (b.waiting.size() > 1) return;
    const auto all = [](HRESULT hr, ICoreWebView2Environment *e) {
        browser().made = SUCCEEDED(hr) ? e : nullptr;
        for (auto &one : std::exchange(browser().waiting, {})) one(hr, e);
    };
    const std::wstring folder = dataFolder() + L"\\WebView2";
    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, folder.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([all](HRESULT hr, ICoreWebView2Environment *e) { all(hr, e); return S_OK; }).Get());
    if (FAILED(hr)) post([all, hr] { all(hr, nullptr); });
}
/// The folder WebView2 would save files in, which stays empty: a name in it is never taken, so it is the server's own.
const std::wstring &emptyFolder() { static const std::wstring f = [] { std::wstring s = cacheFolder() + L"\\downloads"; sys::makeFolder(s); return s; }(); return f; }

/// A page. It stays open for as long as the view or a download needs it.
struct Page {
    Com<ICoreWebView2CompositionController> composition;
    Com<ICoreWebView2Controller> controller;
    Com<ICoreWebView2> web;
    ~Page() { if (controller) controller->Close(); }
    template <class T> Com<T> as() const { Com<T> t; if (web) web.As(&t); return t; }
    template <class T> Com<T> controls() const { Com<T> t; if (controller) controller.As(&t); return t; }
    template <class T> Com<T> settings() const {
        Com<ICoreWebView2Settings> s;
        Com<T> t;
        if (web && SUCCEEDED(web->get_Settings(&s))) s.As(&t);
        return t;
    }
};

// ---- The view

class Web final : public Doer, public access::Speaks {
public:
    Web() { all().push_back(this); }
    ~Web() override { std::erase(all(), this); }
    static std::vector<Web *> &all() { static auto &them = *new std::vector<Web *>; return them; }

    void args(Reader a) override;
    void act(uint32_t op, Reader a, uint32_t request) override;
    void gone() override;
    void draw(Draw &) override { if (shownDark != dark()) post([me = Ref(this)] { if (Web *w = of(me)) w->colors(); }); }
    IDCompositionVisual *visual() override;
    void placed(const Placement &p) override { at = p; known = true; place(); }

    bool hits(Point p) override { return (page && p.x >= 0 && p.y >= 0 && p.x < frame.w && p.y < frame.h) || Node::hits(p); }
    bool press(const Press &p) override;
    uint32_t rolls() override { return 3; } // a finger WebView2 did not take
    HCURSOR systemCursor(Point) override { return cursorNow; }
    bool focusable() override { return true; }
    bool types() override { return true; }
    void focus(bool on, Focused how) override;
    void axAbout(uint32_t part, access::About &a) override { if (!part) { a.role = access::R_DOCUMENT; a.name = title; } }

    /// A finger or a pen in its window; false when it cannot be handed on.
    bool finger(UINT32 id, UINT msg, Point at);
    void sideButton(UINT msg, WPARAM wp, Point at);
    void windowMoved() { if (page) page->controller->NotifyParentWindowPositionChanged(); }

private:
    enum Life { NONE, MAKING, OPEN, DEAD };
    static Web *of(Ref r) { return static_cast<Web *>(r.get()); }
    /// What runs while the view is there; WebView2 hears S_OK in any case.
    template <class I, class... A, class F> Com<I> on(F f) {
        return Callback<I>([me = Ref(this), n = which, f](A... a) -> HRESULT { if (Web *w = of(me); w && w->which == n) f(*w, a...); return S_OK; });
    }

    void start();
    void make(ICoreWebView2Environment *e);
    void opened(ICoreWebView2CompositionController *c);
    void listen();
    void listenFrame(ICoreWebView2Frame *f);
    void listenInput();
    void fail(const std::string &why) { emit(slot, ON_MEDIA_FAIL, 0, why); }
    void failLater(std::string why) { post([me = Ref(this), why = std::move(why)] { if (Web *w = of(me)) w->fail(why); }); }
    /// Runs it now, or once the page is there and has its scripts.
    void whenOpen(std::function<void()> f) { if (life == OPEN && !adding && queue.empty()) f(); else queue.push_back(std::move(f)); }
    void flush() { while (life == OPEN && !adding && !queue.empty()) { auto f = std::move(queue.front()); queue.pop_front(); f(); } }
    void settle();
    void scripts();
    void colors();
    void place();
    void placeVisuals(float dots);
    void close();

    // Going somewhere
    void load();
    void go(std::function<void()> how, std::string shown = {}) { own = Own{how, std::move(shown)}; how(); }
    void navigate(const std::string &uri) { if (page && FAILED(page->web->Navigate(wide(uri).c_str()))) { own.reset(); fail("no address of a page: " + uri); } }
    void starting(ICoreWebView2NavigationStartingEventArgs *a);
    void frameStarting(ICoreWebView2NavigationStartingEventArgs *a);
    void begin(UINT64 id, const std::string &shown);
    void completed(ICoreWebView2NavigationCompletedEventArgs *a);
    void requested(ICoreWebView2WebResourceRequestedEventArgs *a);
    void ask(uint32_t how, const std::string &shown, std::function<void(bool)> then);
    void answerAsked(bool yes) { if (auto f = std::exchange(asked, nullptr)) f(yes); }
    void historyTo(const std::string &uri);
    void watchRequests(const wchar_t *what, COREWEBVIEW2_WEB_RESOURCE_CONTEXT of);
    std::string shownAs(const std::string &uri) const;
    void tellState();
    void heard(HRESULT got, LPWSTR text, const std::function<HRESULT(LPWSTR *)> &json);
    void download(ICoreWebView2DownloadStartingEventArgs *a);
    void cancelAll(Download::What why) { for (auto &one : std::map(*downloads)) one.second->cancel(why); }
    void run(uint32_t request, const std::string &script);
    void open(const std::string &where, const std::vector<std::string> &headers);

    POINT pixels(Point p) const { const Window *w = window(); const float k = w ? w->scale() : 1; return {LONG(std::floor(p.x * k)), LONG(std::floor(p.y * k))}; }
    void mouse(COREWEBVIEW2_MOUSE_EVENT_KIND kind, UINT32 data, POINT p);
    void takeDrops();

    // What the app said
    std::string url, html, agent, before, after;
    uint32_t flags = W_SCRIPTS | W_SCROLL;
    bool given = false;

    Life life = NONE;
    uint32_t which = 0;               // which page this is: what an earlier one says is late
    Com<ICoreWebView2Environment> made;
    std::shared_ptr<Page> page;
    std::deque<std::function<void()>> queue;
    int adding = 0;                   // scripts on their way into the page
    uint32_t scripting = 0;
    std::wstring bridged, beforeId, usualAgent;
    std::set<std::wstring> watched;

    // Where it is, and where it goes
    struct Own { std::function<void()> how; std::string shown; };
    std::optional<Own> own;           // what this view asked for, until it begins
    std::optional<std::string> pass;  // an address the app has allowed, until it begins
    UINT64 current = 0;
    std::string where, title, told;
    float progress = 0;
    bool loading = false, stopped = false;
    double broughtFile = 0;           // when a page last became a download
    std::function<void(bool)> asked;
    struct Held { UINT64 id; std::string uri, shown; uint32_t how; };
    std::vector<Held> held;           // they go on until their request is there, and wait then
    std::string htmlAt;               // the address `html` is said to be at
    std::wstring folder;              // what `FOLDER` stands for
    std::set<uint32_t> asking;        // scripts nobody has answered yet
    std::shared_ptr<Download::All> downloads = std::make_shared<Download::All>();

    // How it shows
    Com<IDCompositionVisual> outer, inner;
    Com<IDCompositionEffectGroup> fading;
    uint32_t visualsOf = 0;
    Placement at{};
    bool known = false, visible = false, shownDark = false;
    RECT bounds{};
    float raster = 0;
    HWND in = nullptr;

    HCURSOR cursorNow = nullptr;
    bool keyboard = false;
    Com<IDataObject> dragged;
};

// Making it

void Web::args(Reader a) {
    keep(a.str());
    const std::string u(a.str()), h(a.str());
    const uint32_t f = a.u32(), had = given ? flags : f;
    agent = a.str();
    const std::string b(a.str()), e(a.str());
    flags = f;
    after = e;
    if (had & (W_SAVE | W_ASK) && !(f & (W_SAVE | W_ASK))) cancelAll(Download::OFF);
    if (b != before) { before = b; if (life == OPEN) scripts(); }
    if (life == OPEN) settle();
    const bool other = !given || u != url || h != html;
    given = true;
    if (other) {
        url = u;
        html = h;
        whenOpen([this] { load(); }); // it goes with the view
    }
    // It has its window by then.
    if (life == NONE) { life = MAKING; afterCommit([me = Ref(this)] { if (Web *w = of(me)) w->start(); }); takeDrops(); }
}
void Web::start() {
    life = MAKING;
    const uint32_t n = ++which;
    environment([me = Ref(this), n](HRESULT hr, ICoreWebView2Environment *e) {
        Web *w = of(me);
        if (!w || w->which != n) return;
        if (SUCCEEDED(hr)) { w->make(e); return; }
        w->life = DEAD;
        w->fail(hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? "web pages need Microsoft's WebView2 Runtime, which is not installed" : "no web pages: " + said(hr));
    });
}
void Web::make(ICoreWebView2Environment *e) {
    made = e;
    const Window *w = window() ? window() : front();
    in = w ? w->hwnd() : nullptr;
    const auto done = on<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler, HRESULT, ICoreWebView2CompositionController *>([](Web &w, HRESULT hr, ICoreWebView2CompositionController *c) {
        if (SUCCEEDED(hr) && c) { w.opened(c); return; }
        w.life = DEAD;
        w.fail("no web page: " + said(hr));
    });
    HRESULT hr = E_NOINTERFACE;
    if (flags & W_INCOGNITO) {
        Com<ICoreWebView2Environment10> able;
        Com<ICoreWebView2ControllerOptions> how;
        if (SUCCEEDED(hr = made.As(&able)) && SUCCEEDED(hr = able->CreateCoreWebView2ControllerOptions(&how)) && SUCCEEDED(hr = how->put_IsInPrivateModeEnabled(TRUE)))
            hr = able->CreateCoreWebView2CompositionControllerWithOptions(in, how.Get(), done.Get());
    } else if (Com<ICoreWebView2Environment3> able; SUCCEEDED(hr = made.As(&able))) hr = able->CreateCoreWebView2CompositionController(in, done.Get());
    // One that cannot keep its secrets does not open instead.
    if (FAILED(hr)) { life = DEAD; fail("no web page: " + said(hr)); }
}
void Web::opened(ICoreWebView2CompositionController *c) {
    auto p = std::make_shared<Page>();
    p->composition = c;
    HRESULT hr = p->composition.As(&p->controller);
    if (SUCCEEDED(hr)) hr = p->controller->get_CoreWebView2(&p->web);
    if (FAILED(hr)) { life = DEAD; fail("no web page: " + said(hr)); return; }
    page = p;
    life = OPEN;
    visualsOf = 0;
    raster = 0;
    bounds = {};
    visible = false;
    watched.clear();
    if (auto one = page->controls<ICoreWebView2Controller3>()) one->put_ShouldDetectMonitorScaleChanges(FALSE); // `place` says it
    page->controller->put_IsVisible(FALSE);
    usualAgent.clear();
    if (auto s = page->settings<ICoreWebView2Settings2>()) usualAgent = wide(wordsOf(s.Get(), &ICoreWebView2Settings2::get_UserAgent));
    settle();
    colors();
    listen();
    listenInput();
    bridged = beforeId = {};
    adding = 0;
    scripts();
    redraw();
    if (known) place();
    if (Window *w = window(); w && w->focused() == this && w->active()) focus(true, Focused::Told);
    flush();
}
/// What can change while a page shows.
void Web::settle() {
    if (auto s = page->settings<ICoreWebView2Settings>()) {
        s->put_IsScriptEnabled(!!(flags & W_SCRIPTS));
        s->put_IsStatusBarEnabled(FALSE);
        s->put_AreDevToolsEnabled(developing());
        s->put_IsZoomControlEnabled(!!(flags & W_ZOOM));
        s->put_IsBuiltInErrorPageEnabled(FALSE);
        s->put_AreHostObjectsAllowed(FALSE);
    }
    if (auto s = page->settings<ICoreWebView2Settings2>()) s->put_UserAgent(agent.empty() ? usualAgent.c_str() : wide(agent).c_str());
    if (auto s = page->settings<ICoreWebView2Settings3>()) s->put_AreBrowserAcceleratorKeysEnabled(FALSE); // Ctrl+F and F5 are the app's
    if (auto s = page->settings<ICoreWebView2Settings4>()) { s->put_IsPasswordAutosaveEnabled(FALSE); s->put_IsGeneralAutofillEnabled(FALSE); }
    if (auto s = page->settings<ICoreWebView2Settings5>()) s->put_IsPinchZoomEnabled(!!(flags & W_ZOOM));
    if (auto s = page->settings<ICoreWebView2Settings6>()) s->put_IsSwipeNavigationEnabled(!!(flags & W_SWIPES));
}
/// Pages that know the dark show it when the app does.
void Web::colors() {
    shownDark = dark();
    Com<ICoreWebView2Profile> p;
    if (!page) return;
    if (auto w = page->as<ICoreWebView2_13>(); w && SUCCEEDED(w->get_Profile(&p))) {
        p->put_PreferredColorScheme(shownDark ? COREWEBVIEW2_PREFERRED_COLOR_SCHEME_DARK : COREWEBVIEW2_PREFERRED_COLOR_SCHEME_LIGHT);
        p->put_DefaultDownloadFolderPath(emptyFolder().c_str());
    }
}
/// The bridge in every frame, and the app's own script in the page itself. The one for after it loaded runs in `listen`.
void Web::scripts() {
    const auto add = [&](const std::wstring &text, std::wstring Web::*id) {
        adding++;
        const uint32_t n = scripting;
        const HRESULT hr = page->web->AddScriptToExecuteOnDocumentCreated(text.c_str(), on<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler, HRESULT, LPCWSTR>([n, id](Web &w, HRESULT, LPCWSTR got) {
            w.adding--;
            // Another one took its place meanwhile.
            if (got && id == &Web::beforeId && n != w.scripting) w.page->web->RemoveScriptToExecuteOnDocumentCreated(got);
            else if (got) w.*id = got;
            w.flush();
        }).Get());
        if (FAILED(hr)) adding--;
    };
    scripting++;
    if (bridged.empty()) { bridged = L"?"; add(BRIDGE, &Web::bridged); }
    if (!beforeId.empty()) page->web->RemoveScriptToExecuteOnDocumentCreated(std::exchange(beforeId, {}).c_str());
    if (!before.empty()) add(L"if(window===window.top){\n" + wide(before) + L"\n}", &Web::beforeId);
}
/// The page goes; what is still written goes on until it has stopped.
void Web::close() {
    which++;
    held.clear();
    adding = 0;
    loading = false;
    keyboard = false;
    cursorNow = nullptr;
    dragged = nullptr;
    outer = inner = nullptr;
    if (!page) return;
    page->controller->put_IsVisible(FALSE);
    page->composition->put_RootVisualTarget(nullptr);
    // Never from within one of its own events.
    post([p = std::exchange(page, nullptr)] {});
}
void Web::gone() {
    answerAsked(false);
    cancelAll(Download::OFF);
    const bool had = keyboard;
    const HWND w = window() ? window()->hwnd() : nullptr;
    close();
    life = DEAD;
    queue.clear();
    if (had && w && GetForegroundWindow() == GetAncestor(w, GA_ROOT)) SetFocus(w);
    for (uint32_t request : std::exchange(asking, {})) reply(request, sys::CANCELLED);
}

// What it says

void Web::listen() {
    EventRegistrationToken t;
    ICoreWebView2 *w = page->web.Get();
    w->add_NavigationStarting(on<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) { w.starting(a); }).Get(), &t);
    w->add_FrameNavigationStarting(on<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) { w.frameStarting(a); }).Get(), &t);
    w->add_NavigationCompleted(on<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) { w.completed(a); }).Get(), &t);
    w->add_ContentLoading(on<ICoreWebView2ContentLoadingEventHandler, ICoreWebView2 *, ICoreWebView2ContentLoadingEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) {
        UINT64 id = 0;
        a->get_NavigationId(&id);
        // It was to wait for an answer, and came by a way that nobody could stop it on.
        if (std::any_of(w.held.begin(), w.held.end(), [&](const Held &h) { return h.id == id; })) { w.page->web->Stop(); w.navigate("about:blank"); return; }
        w.progress = std::max(w.progress, 0.5f);
        w.tellState();
    }).Get(), &t);
    w->add_SourceChanged(on<ICoreWebView2SourceChangedEventHandler, ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *>([](Web &w, ICoreWebView2 *, auto *) { w.tellState(); }).Get(), &t);
    w->add_HistoryChanged(on<ICoreWebView2HistoryChangedEventHandler, ICoreWebView2 *, IUnknown *>([](Web &w, ICoreWebView2 *, IUnknown *) { w.tellState(); }).Get(), &t);
    w->add_DocumentTitleChanged(on<ICoreWebView2DocumentTitleChangedEventHandler, ICoreWebView2 *, IUnknown *>([](Web &w, ICoreWebView2 *, IUnknown *) { w.tellState(); access::changed(&w); }).Get(), &t);
    w->add_WebMessageReceived(on<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) {
        LPWSTR s = nullptr;
        const HRESULT hr = a->TryGetWebMessageAsString(&s);
        w.heard(hr, s, [a](LPWSTR *out) { return a->get_WebMessageAsJson(out); });
    }).Get(), &t);
    w->add_WebResourceRequested(on<ICoreWebView2WebResourceRequestedEventHandler, ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) { w.requested(a); }).Get(), &t);
    w->add_NewWindowRequested(on<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) {
        // A page's new window opens here.
        a->put_Handled(TRUE);
        const std::string to = wordsOf(a, &ICoreWebView2NewWindowRequestedEventArgs::get_Uri);
        if (!to.empty() && to != "about:blank") post([me = Ref(&w), to] { if (Web *w = of(me); w && w->page) w->page->web->Navigate(wide(to).c_str()); });
    }).Get(), &t);
    w->add_ProcessFailed(on<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) {
        COREWEBVIEW2_PROCESS_FAILED_KIND kind;
        if (FAILED(a->get_ProcessFailedKind(&kind))) return;
        const bool whole = kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
        if (!whole && kind != COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) return; // the others start again by themselves
        w.loading = false;
        if (whole) {
            // Nothing of it can be used again.
            browser().made = nullptr;
            w.answerAsked(false);
            for (uint32_t request : std::exchange(w.asking, {})) sys::answer(request, sys::FAILED, "the page's process ended");
            w.close();
            w.life = DEAD;
            w.redraw();
        }
        emit(w.slot, ON_WEB_GONE);
    }).Get(), &t);
    if (auto two = page->as<ICoreWebView2_2>()) two->add_DOMContentLoaded(on<ICoreWebView2DOMContentLoadedEventHandler, ICoreWebView2 *, ICoreWebView2DOMContentLoadedEventArgs *>([](Web &w, ICoreWebView2 *, auto *) {
        if (!w.after.empty()) w.page->web->ExecuteScript(wide(w.after).c_str(), nullptr);
        w.progress = std::max(w.progress, 0.8f);
        w.tellState();
    }).Get(), &t);
    if (auto four = page->as<ICoreWebView2_4>()) {
        four->add_FrameCreated(on<ICoreWebView2FrameCreatedEventHandler, ICoreWebView2 *, ICoreWebView2FrameCreatedEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) {
            Com<ICoreWebView2Frame> f;
            if (SUCCEEDED(a->get_Frame(&f))) w.listenFrame(f.Get());
        }).Get(), &t);
        four->add_DownloadStarting(on<ICoreWebView2DownloadStartingEventHandler, ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *>([](Web &w, ICoreWebView2 *, auto *a) { w.download(a); }).Get(), &t);
    }
}
/// What a frame says comes from itself, and so does the news of one in it.
void Web::listenFrame(ICoreWebView2Frame *f) {
    EventRegistrationToken t;
    Com<ICoreWebView2Frame2> says;
    Com<ICoreWebView2Frame7> holds;
    if (SUCCEEDED(f->QueryInterface(IID_PPV_ARGS(&says)))) says->add_WebMessageReceived(on<ICoreWebView2FrameWebMessageReceivedEventHandler, ICoreWebView2Frame *, ICoreWebView2WebMessageReceivedEventArgs *>([](Web &w, ICoreWebView2Frame *, auto *a) {
        LPWSTR s = nullptr;
        const HRESULT hr = a->TryGetWebMessageAsString(&s);
        w.heard(hr, s, [a](LPWSTR *out) { return a->get_WebMessageAsJson(out); });
    }).Get(), &t);
    if (SUCCEEDED(f->QueryInterface(IID_PPV_ARGS(&holds)))) holds->add_FrameCreated(on<ICoreWebView2FrameChildFrameCreatedEventHandler, ICoreWebView2Frame *, ICoreWebView2FrameCreatedEventArgs *>([](Web &w, ICoreWebView2Frame *, auto *a) {
        Com<ICoreWebView2Frame> f;
        if (SUCCEEDED(a->get_Frame(&f))) w.listenFrame(f.Get());
    }).Get(), &t);
}
void Web::heard(HRESULT got, LPWSTR text, const std::function<HRESULT(LPWSTR *)> &json) {
    if (FAILED(got) && FAILED(json(&text))) return;
    const sys::CoString own(text);
    emit(slot, ON_WEB_MESSAGE, 0, narrow(text ? text : L""));
}
std::string Web::shownAs(const std::string &uri) const {
    if (uri.rfind(FOLDER, 0) == 0 && !folder.empty()) return narrow(linkOf(folder + L"\\")) + uri.substr(strlen(FOLDER));
    // The address WebView2 makes up for a text it is given.
    return uri.rfind("data:text/html;charset=utf-8;base64,", 0) == 0 && !html.empty() ? "about:blank" : uri;
}
void Web::tellState() {
    if (!page) return;
    BOOL back = FALSE, forward = FALSE;
    page->web->get_CanGoBack(&back);
    page->web->get_CanGoForward(&forward);
    title = wordsOf(page->web.Get(), &ICoreWebView2::get_DocumentTitle);
    where = shownAs(wordsOf(page->web.Get(), &ICoreWebView2::get_Source));
    Bytes b;
    b.u32((loading ? 1 : 0) | (back ? 2 : 0) | (forward ? 4 : 0));
    b.str(where);
    b.str(title);
    // The same is not told twice.
    std::string now = b.b;
    now.append(reinterpret_cast<const char *>(&progress), sizeof progress);
    if (now == told) return;
    told = std::move(now);
    emit(slot, ON_WEB_STATE, progress, b);
}

// Going somewhere

void Web::load() {
    htmlAt.clear();
    folder.clear();
    const std::string at = narrow(link(url));
    const bool local = schemeOf(at) == "file", web = schemeOf(at) == "http" || schemeOf(at) == "https";
    if (html.empty()) {
        if (!at.empty()) go([this, at] { navigate(at); }, at);
        else if (!url.empty()) failLater("outside the app's folders");
        return;
    }
    // A text has no address of its own, and may not be longer than two megabytes.
    if (!local && !web && html.size() < 1500000) {
        const std::wstring text = wide(html);
        go([this, text] { if (page) page->web->NavigateToString(text.c_str()); }, "about:blank");
        return;
    }
    if (web) htmlAt = at;
    else {
        std::wstring file = local ? pathOf(url) : L"";
        const bool whole = file.empty() || file.back() == L'\\' || sys::isFolder(file);
        folder = whole ? file : sys::folderOf(file);
        while (!folder.empty() && folder.back() == L'\\') folder.pop_back();
        const std::string all = narrow(linkOf(file));
        htmlAt = FOLDER + (whole ? "" : all.substr(all.rfind('/') + 1));
    }
    if (web) watchRequests(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
    else watchRequests(L"https://vein-files.invalid/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    go([this, to = htmlAt] { navigate(to); }, shownAs(htmlAt));
}
void Web::watchRequests(const wchar_t *what, COREWEBVIEW2_WEB_RESOURCE_CONTEXT of) {
    if (!watched.insert(std::wstring(what) + L" " + std::to_wstring(of)).second) return;
    // With frames that have a process of their own.
    if (auto w = page->as<ICoreWebView2_22>()) w->AddWebResourceRequestedFilterWithRequestSourceKinds(what, of, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL);
    else page->web->AddWebResourceRequestedFilter(what, of);
}
/// The page is about to go to an address. With `decide` the app is asked first: it stays where it is, and goes once that is
/// allowed. What is sent along with a form would be lost by that, so such a one goes on and waits at its request.
void Web::starting(ICoreWebView2NavigationStartingEventArgs *a) {
    const std::string uri = wordsOf(a, &ICoreWebView2NavigationStartingEventArgs::get_Uri);
    BOOL redirected = FALSE, user = FALSE, sends = FALSE;
    UINT64 id = 0;
    a->get_IsRedirected(&redirected);
    a->get_IsUserInitiated(&user);
    a->get_NavigationId(&id);
    std::optional<Own> mine;
    if (!redirected) mine = std::exchange(own, std::nullopt);
    const std::string shown = mine && !mine->shown.empty() ? mine->shown : shownAs(uri);
    const bool passes = pass && *pass == uri;
    if (!redirected || passes) pass.reset();
    if (!(flags & W_DECIDE) || passes) { begin(id, shown); return; }

    COREWEBVIEW2_NAVIGATION_KIND kind = COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
    if (Com<ICoreWebView2NavigationStartingEventArgs3> three; SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&three)))) three->get_NavigationKind(&kind);
    const bool fresh = kind == COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
    const uint32_t how = 1 | (fresh && user && !mine ? 2 : 0);
    if (Com<ICoreWebView2HttpRequestHeaders> h; !mine && SUCCEEDED(a->get_RequestHeaders(&h)) && h) h->Contains(L"Content-Type", &sends);
    if (sends && uri.rfind("http", 0) == 0) {
        watchRequests(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
        held.push_back({id, withoutFragment(uri), shown, how});
        return;
    }
    a->put_Cancel(TRUE);
    std::function<void()> again;
    if (mine) again = [this, one = *mine] { go(one.how, one.shown); };
    else if (kind == COREWEBVIEW2_NAVIGATION_KIND_RELOAD) again = [this] { page->web->Reload(); };
    else if (kind == COREWEBVIEW2_NAVIGATION_KIND_BACK_OR_FORWARD) again = [this, uri] { historyTo(uri); };
    else again = [this, uri] { navigate(uri); };
    ask(how, shown, [this, uri, again](bool yes) {
        if (!yes || !page) return;
        pass = uri;
        again();
    });
}
void Web::ask(uint32_t how, const std::string &shown, std::function<void(bool)> then) {
    answerAsked(false); // the last one counts
    asked = std::move(then);
    emit(slot, ON_WEB_ASK, float(how), shown);
}
/// A frame waits at its request too: it could not be sent on its way again from here. What comes from no server, the page
/// has made itself.
void Web::frameStarting(ICoreWebView2NavigationStartingEventArgs *a) {
    const std::string uri = wordsOf(a, &ICoreWebView2NavigationStartingEventArgs::get_Uri);
    if (!(flags & W_DECIDE) || uri.rfind("http", 0)) return;
    BOOL user = FALSE;
    a->get_IsUserInitiated(&user);
    watchRequests(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
    if (held.size() > 64) held.erase(held.begin());
    held.push_back({0, withoutFragment(uri), uri, user ? 2u : 0u});
}
/// Back or forward to an address: the entry of the history nearest to where it is.
void Web::historyTo(const std::string &uri) {
    page->web->CallDevToolsProtocolMethod(L"Page.getNavigationHistory", L"{}", on<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler, HRESULT, LPCWSTR>([uri](Web &w, HRESULT hr, LPCWSTR got) {
        int entry = -1;
        if (SUCCEEDED(hr) && got) try {
            namespace json = winrt::Windows::Data::Json;
            const auto o = json::JsonObject::Parse(got);
            const int now = int(o.GetNamedNumber(L"currentIndex"));
            const auto all = o.GetNamedArray(L"entries");
            int best = INT_MAX;
            for (int i = 0; i < int(all.Size()); i++) {
                const auto one = all.GetObjectAt(uint32_t(i));
                if (i == now || narrow(one.GetNamedString(L"url")) != uri || std::abs(i - now) >= best) continue;
                best = std::abs(i - now);
                entry = int(one.GetNamedNumber(L"id"));
            }
        } catch (const winrt::hresult_error &) {}
        if (entry < 0) w.navigate(uri);
        else w.page->web->CallDevToolsProtocolMethod(L"Page.navigateToHistoryEntry", (L"{\"entryId\":" + std::to_wstring(entry) + L"}").c_str(), nullptr);
    }).Get());
}
void Web::begin(UINT64 id, const std::string &shown) {
    current = id;
    loading = true;
    stopped = false;
    progress = 0.1f;
    emit(slot, ON_WEB_START, 0, shown);
    tellState();
}
void Web::completed(ICoreWebView2NavigationCompletedEventArgs *a) {
    UINT64 id = 0;
    BOOL good = FALSE;
    COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
    int http = 0;
    a->get_NavigationId(&id);
    a->get_IsSuccess(&good);
    a->get_WebErrorStatus(&status);
    if (Com<ICoreWebView2NavigationCompletedEventArgs2> two; SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&two)))) two->get_HttpStatusCode(&http);
    std::erase_if(held, [&](const Held &h) { return h.id && h.id == id; });
    if (id != current) return;
    loading = false;
    progress = 1;
    tellState();
    // The page a server sends to say that there is none is one too.
    if (good || (status == COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN && http >= 400)) { emit(slot, ON_WEB_LOAD, 0, where); return; }
    if (status == COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED) {
        // It is said of a page that became a file, too, and that may be known only later.
        const double began = now();
        vein::after(300, [me = Ref(this), id, began] {
            Web *w = of(me);
            if (w && w->current == id && !w->stopped && w->broughtFile < began - 1000) w->fail(wrong(COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED));
        });
        return;
    }
    if (const char *why = wrong(status)) fail(why);
}
void Web::requested(ICoreWebView2WebResourceRequestedEventArgs *a) {
    Com<ICoreWebView2WebResourceRequest> r;
    if (FAILED(a->get_Request(&r))) return;
    const std::string uri = withoutFragment(wordsOf(r.Get(), &ICoreWebView2WebResourceRequest::get_Uri));
    COREWEBVIEW2_WEB_RESOURCE_CONTEXT context = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    a->get_ResourceContext(&context);
    const auto answer = [&](IStream *s, int status, const wchar_t *words, const std::string &headers) {
        Com<ICoreWebView2WebResourceResponse> out;
        if (SUCCEEDED(made->CreateWebResourceResponse(s, status, words, wide(headers).c_str(), &out))) a->put_Response(out.Get());
    };
    if (context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT && !htmlAt.empty() && sameDocument(uri, htmlAt)) {
        Com<IStream> s;
        s.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(html.data()), UINT(html.size())));
        answer(s.Get(), 200, L"OK", "Content-Type: text/html; charset=utf-8");
        return;
    }
    if (uri.rfind(FOLDER, 0) == 0) {
        std::string rest = uri.substr(strlen(FOLDER));
        std::wstring name = wide(rest.substr(0, rest.find('?')));
        DWORD n = DWORD(name.size()) + 1;
        name.resize(n);
        if (FAILED(UrlUnescapeW(name.data(), nullptr, &n, URL_UNESCAPE_INPLACE | URL_UNESCAPE_AS_UTF8))) name.clear();
        name.resize(wcslen(name.c_str()));
        for (wchar_t &c : name) if (c == L'/') c = L'\\';
        const std::wstring file = name.empty() || folder.empty() ? L"" : sys::realPath(folder + L"\\" + name);
        Com<IStream> s;
        if (!file.empty() && sys::isInside(file, sys::realPath(folder)) && SUCCEEDED(SHCreateStreamOnFileEx(sys::longPath(file).c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &s)))
            answer(s.Get(), 200, L"OK", "Content-Type: " + typeOf(file));
        else answer(nullptr, 404, L"Not Found", "");
        return;
    }
    const auto it = context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT ? std::find_if(held.begin(), held.end(), [&](const Held &h) { return h.uri == uri; }) : held.end();
    if (it == held.end()) return;
    const Held h = *it;
    Com<ICoreWebView2Deferral> later;
    if (FAILED(a->GetDeferral(&later))) return;
    held.erase(it);
    ask(h.how, h.shown, [this, h, later, args = Com<ICoreWebView2WebResourceRequestedEventArgs>(a), env = made](bool yes) {
        if (yes) { if (h.id) begin(h.id, h.shown); }
        else {
            // A server that has nothing to say leaves the page where it is.
            Com<ICoreWebView2WebResourceResponse> none;
            if (SUCCEEDED(env->CreateWebResourceResponse(nullptr, 204, L"No Content", L"", &none))) args->put_Response(none.Get());
        }
        later->Complete();
    });
}
void Web::download(ICoreWebView2DownloadStartingEventArgs *a) {
    a->put_Handled(TRUE); // nothing of WebView2's own shows
    broughtFile = now();
    if (!(flags & (W_SAVE | W_ASK))) { a->put_Cancel(TRUE); return; }
    auto d = std::make_shared<Download>();
    d->owner = Ref(this);
    d->all = downloads;
    d->page = page;
    d->ask = flags & W_ASK;
    d->id = sys::lower(narrow(sys::uniqueName()));
    (*downloads)[d->id] = d;
    d->begin(a);
}

// What the app asks

void Web::act(uint32_t op, Reader a, uint32_t request) {
    const auto later = [&](std::function<void()> f) { whenOpen([this, f = std::move(f)] { if (page) f(); }); };
    switch (op) {
        case 3:
            if (life == DEAD) { whenOpen([this] { load(); }); start(); }
            else later([this] { page->web->Reload(); });
            break;
        case 4: later([this] { page->web->GoBack(); }); break;
        case 5: later([this] { page->web->GoForward(); }); break;
        case 6: later([this] { stopped = true; answerAsked(false); page->web->Stop(); }); break;
        case 7: {
            const std::string script(a.str());
            if (life == DEAD) { reply(request, sys::FAILED, "the page is gone"); return; }
            if (request) asking.insert(request);
            whenOpen([this, request, script] { run(request, script); });
            return;
        }
        case 8: {
            const std::string text = "window.dispatchEvent(new MessageEvent('message',{data:" + quoted(a.str()) + "}))";
            later([this, text] { page->web->ExecuteScript(wide(text).c_str(), nullptr); });
            break;
        }
        case 9: answerAsked(a.flag()); break;
        case 10: {
            const std::string to(a.str());
            const auto headers = sys::takeList(a);
            whenOpen([this, to, headers] { open(to, headers); });
            break;
        }
        case 12: {
            const auto it = downloads->find(std::string(a.str()));
            const std::string path(a.str());
            const bool over = a.flag();
            if (it == downloads->end() || !it->second->waits()) { reply(request, sys::NOTHING, "no download with this id waits"); return; }
            const auto d = it->second;
            if (const std::string why = d->save(path, over); !why.empty()) { d->wait(); reply(request, sys::FAILED, why); return; }
            break;
        }
        case 13:
            if (const auto it = downloads->find(std::string(a.str())); it != downloads->end()) std::shared_ptr(it->second)->cancel(Download::CANCELLED);
            break;
    }
    reply(request, sys::DONE);
}
/// What a script answered, as JSON.
void Web::run(uint32_t request, const std::string &script) {
    const auto done = [request](Web &w, int32_t status, const std::string &s) { if (w.asking.erase(request)) reply(request, status, s); };
    HRESULT hr = E_FAIL;
    if (!page) { done(*this, sys::FAILED, "the page is gone"); return; }
    if (auto w = page->as<ICoreWebView2_21>()) hr = w->ExecuteScriptWithResult(wide(script).c_str(), on<ICoreWebView2ExecuteScriptWithResultCompletedHandler, HRESULT, ICoreWebView2ExecuteScriptResult *>([done](Web &w, HRESULT hr, ICoreWebView2ExecuteScriptResult *r) {
        BOOL good = FALSE;
        if (FAILED(hr) || !r || FAILED(r->get_Succeeded(&good))) { done(w, sys::FAILED, said(FAILED(hr) ? hr : E_FAIL)); return; }
        if (good) {
            const std::string s = wordsOf(r, &ICoreWebView2ExecuteScriptResult::get_ResultAsJson);
            done(w, sys::DONE, s.empty() ? "null" : s);
            return;
        }
        Com<ICoreWebView2ScriptException> e;
        std::string why, name;
        if (SUCCEEDED(r->get_Exception(&e)) && e) { why = wordsOf(e.Get(), &ICoreWebView2ScriptException::get_Message); name = wordsOf(e.Get(), &ICoreWebView2ScriptException::get_Name); }
        done(w, sys::FAILED, why.empty() ? name.empty() ? "the script failed" : name : why);
    }).Get());
    // An older WebView2 does not tell a script that failed from one that answers nothing.
    else hr = page->web->ExecuteScript(wide(script).c_str(), on<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([done](Web &w, HRESULT hr, LPCWSTR s) {
        if (FAILED(hr)) done(w, sys::FAILED, said(hr)); else done(w, sys::DONE, s ? narrow(s) : "null");
    }).Get());
    if (FAILED(hr)) done(*this, sys::FAILED, said(hr));
}
void Web::open(const std::string &where, const std::vector<std::string> &headers) {
    const std::string to = narrow(link(where));
    if (to.empty()) { fail(where.empty() ? "no address of a page" : "outside the app's folders"); return; }
    std::string lines;
    for (const std::string &h : headers) {
        const size_t colon = h.find(':');
        if (colon == h.npos || h.find_first_of("\r\n") != h.npos) continue;
        const auto trim = [](std::string s) { s.erase(0, std::min(s.find_first_not_of(" \t"), s.size())); s.resize(s.find_last_not_of(" \t") + 1); return s; };
        lines += trim(h.substr(0, colon)) + ": " + trim(h.substr(colon + 1)) + "\r\n";
    }
    go([this, to, lines] {
        Com<ICoreWebView2Environment2> able;
        Com<ICoreWebView2WebResourceRequest> r;
        const auto w = page ? page->as<ICoreWebView2_2>() : nullptr;
        if (lines.empty() || !w || FAILED(made.As(&able)) || FAILED(able->CreateWebResourceRequest(wide(to).c_str(), L"GET", nullptr, wide(lines).c_str(), &r)) || FAILED(w->NavigateWithWebResourceRequest(r.Get()))) navigate(to);
    }, to);
}

// How it shows

IDCompositionVisual *Web::visual() {
    if (!page) return nullptr;
    if (outer && visualsOf == gfx().generation) return outer.Get();
    outer = inner = nullptr;
    fading = nullptr;
    IDCompositionDevice *d = gfx().dcomp;
    if (FAILED(d->CreateVisual(&outer)) || FAILED(d->CreateVisual(&inner)) || FAILED(d->CreateEffectGroup(&fading)) || FAILED(outer->AddVisual(inner.Get(), TRUE, nullptr))
        || FAILED(page->composition->put_RootVisualTarget(inner.Get()))) { outer = inner = nullptr; return nullptr; }
    outer->SetEffect(fading.Get());
    visualsOf = gfx().generation;
    // Where the view stands is told once, and these may be others than those that heard it.
    if (const Window *w = window(); w && known) placeVisuals(w->scale());
    return outer.Get();
}
void Web::placeVisuals(float dots) {
    if (!outer) return;
    Matrix m = at.at;
    for (float *f : {&m._11, &m._12, &m._21, &m._22}) *f /= dots;
    inner->SetTransform(m);
    outer->SetClip(at.clip);
    fading->SetOpacity(at.opacity);
}
/// The page works in pixels: it is as large as the view is without a transform, and that turns and moves it.
void Web::place() {
    if (!page) return;
    Window *w = window();
    if (!at.shown || !w) {
        if (std::exchange(visible, false)) page->controller->put_IsVisible(FALSE);
        return;
    }
    if (w->hwnd() != in) { in = w->hwnd(); page->controller->put_ParentWindow(in); }
    const float k = w->scale();
    placeVisuals(k);
    if (raster != k) { raster = k; if (auto c = page->controls<ICoreWebView2Controller3>()) c->put_RasterizationScale(k); }
    RECT r{LONG(std::lround(at.at.dx)), LONG(std::lround(at.at.dy)), 0, 0};
    r.right = r.left + LONG(std::lround(at.bounds.w * k));
    r.bottom = r.top + LONG(std::lround(at.bounds.h * k));
    if (memcmp(&r, &bounds, sizeof r)) { bounds = r; page->controller->put_Bounds(r); }
    if (!std::exchange(visible, true)) page->controller->put_IsVisible(TRUE);
}

// The pointer and the keyboard

void Web::mouse(COREWEBVIEW2_MOUSE_EVENT_KIND kind, UINT32 data, POINT p) {
    if (!page) return;
    int keys = 0;
    const auto down = [](int vk) { return GetKeyState(vk) < 0; };
    if (down(VK_LBUTTON)) keys |= MK_LBUTTON;
    if (down(VK_RBUTTON)) keys |= MK_RBUTTON;
    if (down(VK_MBUTTON)) keys |= MK_MBUTTON;
    if (down(VK_XBUTTON1)) keys |= MK_XBUTTON1;
    if (down(VK_XBUTTON2)) keys |= MK_XBUTTON2;
    if (down(VK_SHIFT)) keys |= MK_SHIFT;
    if (down(VK_CONTROL)) keys |= MK_CONTROL;
    if (kind == COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE) { keys = 0; p = {}; }
    page->composition->SendMouseInput(kind, static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys), data, p);
}
bool Web::press(const Press &p) {
    if (!page) return false;
    const POINT q = pixels(p.at);
    static const COREWEBVIEW2_MOUSE_EVENT_KIND KINDS[3][3] = {
        {COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN, COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK, COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP},
        {COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN, COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK, COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP},
        {COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN, COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK, COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP},
    };
    const auto &kinds = KINDS[std::min(p.button, 2u)];
    switch (p.phase) {
        case P_DOWN: mouse(kinds[p.clicks && p.clicks % 2 == 0 ? 1 : 0], 0, q); return true;
        case P_UP: case P_CANCEL: mouse(kinds[2], 0, q); return true;
        case P_MOVE: case P_HOVER: mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE, 0, q); return true;
        case P_LEAVE: mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE, 0, q); return true;
        case P_WHEEL:
            if (p.wheel[1]) mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL, UINT32(p.wheel[1]), q);
            if (p.wheel[0]) mouse(COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL, UINT32(p.wheel[0]), q);
            return p.wheel[0] || p.wheel[1];
    }
    return false;
}
void Web::sideButton(UINT msg, WPARAM wp, Point p) {
    mouse(msg == WM_XBUTTONUP ? COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_UP : msg == WM_XBUTTONDOWN ? COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOUBLE_CLICK,
          GET_XBUTTON_WPARAM(wp), pixels(local(p)));
}
bool Web::finger(UINT32 id, UINT msg, Point p) {
    Com<ICoreWebView2Environment3> able;
    Com<ICoreWebView2PointerInfo> out;
    POINTER_INFO is{};
    if (!page || FAILED(made.As(&able)) || !GetPointerInfo(id, &is) || FAILED(able->CreateCoreWebView2PointerInfo(&out))) return false;
    // From where it is in the window to where that is on the page, also in the finer units of the device.
    const POINT on = pixels(local(p));
    POINT was = is.ptPixelLocation;
    ScreenToClient(in, &was);
    const LONG dx = on.x - was.x, dy = on.y - was.y;
    POINT corner{};
    ClientToScreen(in, &corner);
    const auto moved = [&](POINT q) { return POINT{q.x - corner.x + dx, q.y - corner.y + dy}; };
    RECT device{}, display{};
    GetPointerDeviceRects(is.sourceDevice, &device, &display);
    const float kx = display.right > display.left ? float(device.right - device.left) / float(display.right - display.left) : 1;
    const float ky = display.bottom > display.top ? float(device.bottom - device.top) / float(display.bottom - display.top) : 1;
    const auto fine = [&](POINT q) { return POINT{q.x + LONG(float(dx - corner.x) * kx), q.y + LONG(float(dy - corner.y) * ky)}; };
    out->put_PointerKind(is.pointerType);
    out->put_PointerId(is.pointerId);
    out->put_FrameId(is.frameId);
    out->put_PointerFlags(is.pointerFlags);
    out->put_PointerDeviceRect(device);
    out->put_DisplayRect(display);
    out->put_PixelLocation(on);
    out->put_HimetricLocation(fine(is.ptHimetricLocation));
    out->put_PixelLocationRaw(moved(is.ptPixelLocationRaw));
    out->put_HimetricLocationRaw(fine(is.ptHimetricLocationRaw));
    out->put_Time(is.dwTime);
    out->put_HistoryCount(is.historyCount);
    out->put_InputData(is.InputData);
    out->put_KeyStates(is.dwKeyStates);
    out->put_PerformanceCount(is.PerformanceCount);
    out->put_ButtonChangeKind(is.ButtonChangeType);
    if (POINTER_TOUCH_INFO t{}; is.pointerType == PT_TOUCH && GetPointerTouchInfo(id, &t)) {
        const auto box = [&](RECT r) { OffsetRect(&r, dx - corner.x, dy - corner.y); return r; };
        out->put_TouchFlags(t.touchFlags);
        out->put_TouchMask(t.touchMask);
        out->put_TouchContact(box(t.rcContact));
        out->put_TouchContactRaw(box(t.rcContactRaw));
        out->put_TouchOrientation(t.orientation);
        out->put_TouchPressure(t.pressure);
    }
    if (POINTER_PEN_INFO t{}; is.pointerType == PT_PEN && GetPointerPenInfo(id, &t)) {
        out->put_PenFlags(t.penFlags);
        out->put_PenMask(t.penMask);
        out->put_PenPressure(t.pressure);
        out->put_PenRotation(t.rotation);
        out->put_PenTiltX(t.tiltX);
        out->put_PenTiltY(t.tiltY);
    }
    return SUCCEEDED(page->composition->SendPointerInput(static_cast<COREWEBVIEW2_POINTER_EVENT_KIND>(msg), out.Get()));
}
void Web::focus(bool on, Focused how) {
    if (!page) return;
    if (on) {
        if (!keyboard) page->controller->MoveFocus(how == Focused::Next ? COREWEBVIEW2_MOVE_FOCUS_REASON_NEXT : how == Focused::Previous ? COREWEBVIEW2_MOVE_FOCUS_REASON_PREVIOUS : COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return;
    }
    // Something else in the window has it now. When the window lost it, asking for it would take it back.
    if (const Window *w = window(); w && w->active() && keyboard) SetFocus(w->hwnd());
    keyboard = false;
}
void Web::listenInput() {
    EventRegistrationToken t;
    page->composition->add_CursorChanged(on<ICoreWebView2CursorChangedEventHandler, ICoreWebView2CompositionController *, IUnknown *>([](Web &w, ICoreWebView2CompositionController *c, IUnknown *) {
        c->get_Cursor(&w.cursorNow);
        cursorChanged(&w);
    }).Get(), &t);
    page->controller->add_GotFocus(on<ICoreWebView2FocusChangedEventHandler, ICoreWebView2Controller *, IUnknown *>([](Web &w, ICoreWebView2Controller *, IUnknown *) {
        w.keyboard = true;
        if (Window *in = w.window(); in && in->focused() != &w) in->focus(&w);
    }).Get(), &t);
    page->controller->add_LostFocus(on<ICoreWebView2FocusChangedEventHandler, ICoreWebView2Controller *, IUnknown *>([](Web &w, ICoreWebView2Controller *, IUnknown *) { w.keyboard = false; }).Get(), &t);
    page->controller->add_MoveFocusRequested(on<ICoreWebView2MoveFocusRequestedEventHandler, ICoreWebView2Controller *, ICoreWebView2MoveFocusRequestedEventArgs *>([](Web &w, ICoreWebView2Controller *, auto *a) {
        COREWEBVIEW2_MOVE_FOCUS_REASON way = COREWEBVIEW2_MOVE_FOCUS_REASON_NEXT;
        a->get_Reason(&way);
        a->put_Handled(TRUE);
        focusNext(&w, way != COREWEBVIEW2_MOVE_FOCUS_REASON_PREVIOUS);
    }).Get(), &t);
    page->controller->add_AcceleratorKeyPressed(on<ICoreWebView2AcceleratorKeyPressedEventHandler, ICoreWebView2Controller *, ICoreWebView2AcceleratorKeyPressedEventArgs *>([](Web &w, ICoreWebView2Controller *, auto *a) {
        COREWEBVIEW2_KEY_EVENT_KIND kind;
        COREWEBVIEW2_PHYSICAL_KEY_STATUS is{};
        UINT vk = 0;
        a->get_KeyEventKind(&kind);
        a->get_VirtualKey(&vk);
        a->get_PhysicalKeyStatus(&is);
        const uint32_t m = mods();
        const bool down = kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || kind == COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN;
        // What the page needs itself to edit a text, and what writes a letter with the right Alt key.
        if (m == M_CTRL && vk && vk < 128 && strchr("ACVXYZ", int(vk))) return;
        if (GetKeyState(VK_RMENU) < 0 && m & M_CTRL) return;
        if (!(m & (M_CTRL | M_ALT)) && !(vk >= VK_F1 && vk <= VK_F24) && vk != VK_ESCAPE) return;
        Window *in = w.window();
        if (in && keyTo(*in, vk, is.ScanCode | (is.IsExtendedKey ? 0x100 : 0), down, is.WasKeyDown)) a->put_Handled(TRUE);
    }).Get(), &t);
}

// Drops: the page decides what it does with each

void Web::takeDrops() {
    drag::Takes how;
    how.over = [](Node &n, const drag::Over &o) -> uint32_t {
        Web &w = static_cast<Web &>(n);
        const auto c = w.page ? [&] { Com<ICoreWebView2CompositionController3> c; w.page->composition.As(&c); return c; }() : nullptr;
        if (!c) return drag::NONE;
        DWORD effect = o.allowed;
        const DWORD keys = MK_LBUTTON | (o.mods & M_SHIFT ? MK_SHIFT : 0) | (o.mods & M_CTRL ? MK_CONTROL : 0);
        const POINT p = w.pixels(o.at);
        if (w.dragged) return SUCCEEDED(c->DragOver(keys, p, &effect)) ? effect & o.allowed : uint32_t(drag::NONE);
        board::Clip all;
        all.files = o.what.files();
        all.text = o.what.text().value_or("");
        all.html = o.what.html().value_or("");
        if (FAILED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&w.dragged)))) return drag::NONE;
        for (auto &[format, bytes] : board::written(all)) {
            FORMATETC f{CLIPFORMAT(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM m{};
            m.tymed = TYMED_HGLOBAL;
            m.hGlobal = board::memory(bytes);
            if (m.hGlobal && FAILED(w.dragged->SetData(&f, &m, TRUE))) GlobalFree(m.hGlobal);
        }
        return SUCCEEDED(c->DragEnter(w.dragged.Get(), keys, p, &effect)) ? effect & o.allowed : uint32_t(drag::NONE);
    };
    how.left = [](Node &n) {
        Web &w = static_cast<Web &>(n);
        Com<ICoreWebView2CompositionController3> c;
        if (std::exchange(w.dragged, nullptr) && w.page && SUCCEEDED(w.page->composition.As(&c))) c->DragLeave();
    };
    how.dropped = [](Node &n, const drag::Over &o) -> uint32_t {
        Web &w = static_cast<Web &>(n);
        Com<ICoreWebView2CompositionController3> c;
        const auto what = std::exchange(w.dragged, nullptr);
        DWORD effect = o.allowed;
        if (!what || !w.page || FAILED(w.page->composition.As(&c))) return drag::NONE;
        return SUCCEEDED(c->Drop(what.Get(), (o.mods & M_SHIFT ? MK_SHIFT : 0) | (o.mods & M_CTRL ? MK_CONTROL : 0), w.pixels(o.at), &effect)) ? effect : uint32_t(drag::NONE);
    };
    drag::takes(this, std::move(how));
}

Web *webAt(Window &w, Point p) { return dynamic_cast<Web *>(under(w, p)); }

/// The buttons at the side of a mouse, which only a page wants from here.
bool heardInput(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    if (Web::all().empty()) return false;
    if (msg == WM_MOVE) for (Web *one : Web::all()) if (one->window() == &w) one->windowMoved();
    if (msg != WM_XBUTTONDOWN && msg != WM_XBUTTONUP && msg != WM_XBUTTONDBLCLK) return false;
    const Point p{GET_X_LPARAM(lp) / w.scale(), GET_Y_LPARAM(lp) / w.scale()};
    Web *on = webAt(w, p);
    if (!on) return false;
    on->sideButton(msg, wp, p);
    result = TRUE;
    return true;
}
/// Fingers and pens on a page are its own, so that it can be pinched and drawn on.
bool heardHand(Window &w, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    static auto &hands = *new std::map<UINT32, Ref>;
    static UINT32 outside = 0; // one that closes something open, as a click there would
    static bool hovers = false;
    if (Web::all().empty() && hands.empty() && !outside) return false;
    const UINT32 id = GET_POINTERID_WPARAM(wp);
    POINTER_INPUT_TYPE type;
    if (!GetPointerType(id, &type) || (type != PT_TOUCH && type != PT_PEN)) return false;
    // Of one that is taken away it says the window it went to, and not where it is.
    POINT where{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (msg == WM_POINTERCAPTURECHANGED) if (POINTER_INFO is{}; GetPointerInfo(id, &is)) where = is.ptPixelLocation;
    const Point p = w.fromScreen(where);
    const bool ends = msg == WM_POINTERUP || msg == WM_POINTERCAPTURECHANGED || msg == WM_POINTERLEAVE;
    const LPARAM as = MAKELPARAM(int(std::lround(p.x * w.scale())), int(std::lround(p.y * w.scale())));
    LRESULT ignored = 0;
    if (outside && id == outside) {
        hooks().message(w, ends ? WM_LBUTTONUP : WM_MOUSEMOVE, ends ? 0 : MK_LBUTTON, as, ignored);
        if (ends) outside = 0;
        return true;
    }
    const auto it = hands.find(id);
    if (it != hands.end()) {
        // It stays with the page it went down on.
        Web *on = static_cast<Web *>(it->second.get());
        if (ends) hands.erase(it);
        // The page has no word for one that is taken away, and would wait for its end.
        if (on) on->finger(id, msg == WM_POINTERCAPTURECHANGED ? WM_POINTERLEAVE : msg, p);
        return true;
    }
    const bool above = msg == WM_POINTERUPDATE && type == PT_PEN && !IS_POINTER_INCONTACT_WPARAM(wp);
    Web *on = msg == WM_POINTERDOWN || above ? webAt(w, p) : nullptr;
    if (above) {
        if (on && !std::exchange(hovers, true)) penHovers(nullptr, {}); // nothing beside the page has it any longer
        if (!on) hovers = false;
        return on && on->finger(id, msg, p);
    }
    if (!on) return false;
    if (hooks().message(w, WM_LBUTTONDOWN, MK_LBUTTON, as, ignored)) { outside = id; return true; }
    // That may have closed the page.
    if (on = webAt(w, p); !on) return true;
    const Ref page(on);
    w.focus(on, Focused::Clicked);
    if (on = static_cast<Web *>(page.get()); !on) return true;
    if (!on->finger(id, msg, p)) return false;
    hands[id] = page;
    return true;
}

VEIN_LOAD {
    onNative("web", [] { return new Web; }, [](Reader, float w) { return Size{w, 320}; });
    hooks().message = heardInput;
    hooks().hand = heardHand;
}

}
}
