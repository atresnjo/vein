// Adapted from other work and changed; see THIRD_PARTY.md.
//
// `View.dropping`, and what parts take themselves: things dragged into the app's windows.
#include "drag.h"
#include "../controls/flyout.h"
#include "../overlay/menu.h"
#include "../system/system.h"
#include <commctrl.h>
#include <shlwapi.h>
#include <windowsx.h>
#include <wrl/implements.h>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "uuid.lib")

namespace vein::drag {

enum { ENTER, STEP, LEAVE, DROP };

/// Facet 13: the files a node wants.
struct Wants : Extra { bool moves = false; std::string kinds; };
struct Taker : Extra { Takes how; };

// ---- Which files

/// Words for a kind of file, by its ending: those Windows does not know by itself.
static bool listed(std::string_view kind, const std::string &end) {
    static const std::map<std::string, std::set<std::string>, std::less<>> ALL{
        {"image", {"png", "jpg", "jpeg", "gif", "webp", "heic", "heif", "avif", "svg", "tif", "tiff", "bmp", "ico", "jxl", "psd"}},
        {"movie", {"mp4", "m4v", "mov", "mkv", "webm", "avi", "mpg", "mpeg", "wmv"}},
        {"audio", {"mp3", "m4a", "aac", "wav", "flac", "ogg", "opus", "aif", "aiff", "caf", "wma", "mid", "midi"}},
        {"text", {"txt", "md", "markdown", "rtf", "html", "htm", "xml", "csv", "tsv", "json", "yaml", "yml", "toml", "ini", "log", "css", "js", "mjs", "ts", "tsx", "jsx", "c", "h", "cc", "cpp", "hpp",
                  "cs", "go", "rs", "py", "rb", "php", "java", "kt", "swift", "m", "mm", "lua", "sh", "ps1", "bat", "cmd", "sql", "tex", "srt", "vtt", "ics", "vcf", "blood"}}};
    auto i = ALL.find(kind);
    return i != ALL.end() && i->second.count(end);
}
static bool perceived(std::string_view kind, const std::string &end) {
    PERCEIVED is = PERCEIVED_TYPE_UNSPECIFIED;
    PERCEIVEDFLAG flags = 0;
    if (end.empty() || FAILED(AssocGetPerceivedType(wide("." + end).c_str(), &is, &flags, nullptr))) return false;
    return kind == "image" ? is == PERCEIVED_TYPE_IMAGE : kind == "movie" ? is == PERCEIVED_TYPE_VIDEO : kind == "audio" ? is == PERCEIVED_TYPE_AUDIO : is == PERCEIVED_TYPE_TEXT;
}
/// One ending for those that are written in more ways.
static std::string_view usual(std::string_view end) {
    static const std::pair<std::string_view, std::string_view> SAME[] = {{"jpeg", "jpg"}, {"jpe", "jpg"}, {"tiff", "tif"}, {"htm", "html"}, {"markdown", "md"}, {"yml", "yaml"}, {"mpeg", "mpg"}, {"aiff", "aif"}, {"midi", "mid"}};
    for (auto &[from, to] : SAME) if (end == from) return to;
    return end;
}
static bool fits(std::string_view kinds, const std::wstring &path, bool folder) {
    if (kinds.empty()) return true;
    const std::wstring name = sys::nameOf(path);
    const size_t dot = name.rfind(L'.');
    const std::string end = dot == name.npos ? "" : sys::lower(narrow(name.substr(dot + 1)));
    while (!kinds.empty()) {
        const std::string one = sys::lower(kinds.substr(0, kinds.find(',')));
        kinds.remove_prefix(std::min(kinds.size(), one.size() + 1));
        if (one == "folder") { if (folder) return true; }
        else if (one == "image" || one == "movie" || one == "audio" || one == "text") { if (!folder && (listed(one, end) || perceived(one, end))) return true; }
        else if (!end.empty() && usual(one) == usual(end)) return true;
    }
    return false;
}

// ---- What is over a window

/// What a drag carries.
class Carried final : public board::Held {
public:
    explicit Carried(IDataObject *d) : data(d) {}
    using Held::has;
    bool has(UINT format) override { FORMATETC f = as(format); return data->QueryGetData(&f) == S_OK; }
    std::optional<std::string> bytes(UINT format) override {
        FORMATETC f = as(format);
        STGMEDIUM m{};
        if (FAILED(data->GetData(&f, &m))) return std::nullopt;
        auto b = m.tymed == TYMED_HGLOBAL ? board::bytesOf(m.hGlobal) : std::nullopt;
        ReleaseStgMedium(&m);
        return b;
    }
    std::vector<UINT> formats() override {
        std::vector<UINT> all;
        Com<IEnumFORMATETC> each;
        FORMATETC f;
        if (FAILED(data->EnumFormatEtc(DATADIR_GET, &each)) || !each) return all;
        while (each->Next(1, &f, nullptr) == S_OK) { all.push_back(f.cfFormat); CoTaskMemFree(f.ptd); }
        return all;
    }
    Com<IDataObject> data;
private:
    static FORMATETC as(UINT format) { return {CLIPFORMAT(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }
};

/// One drag, from its coming into a window to its leaving or its end.
struct Visit {
    Carried what;
    std::vector<std::wstring> files;
    std::vector<Promised> later;
    std::map<std::string, bool> known; // by the kinds asked for
    explicit Visit(IDataObject *d) : what(d), files(what.files()) { if (files.empty()) later = promised(d); }

    std::vector<std::string> chosen(const std::string &kinds) {
        std::vector<std::string> all;
        for (auto &f : files) if (fits(kinds, f, !kinds.empty() && isFolder(f))) all.push_back(narrow(f));
        return all;
    }
    std::vector<Promised> promises(const std::string &kinds) {
        std::vector<Promised> all;
        for (auto &p : later) if (fits(kinds, p.path.front(), p.folder || p.path.size() > 1)) all.push_back(p);
        return all;
    }
    /// Looked at once for each: it asks the disk.
    bool pleases(const std::string &kinds) {
        auto i = known.find(kinds);
        if (i == known.end()) i = known.emplace(kinds, !chosen(kinds).empty() || !promises(kinds).empty()).first;
        return i->second;
    }
private:
    static bool isFolder(const std::wstring &path) {
        const DWORD a = GetFileAttributesW(sys::longPath(path).c_str());
        return a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_DIRECTORY;
    }
};

static uint32_t modsOf(DWORD keys) { return (keys & MK_SHIFT ? M_SHIFT : 0) | (keys & MK_CONTROL ? M_CTRL : 0) | (GetKeyState(VK_MENU) & 0x8000 ? M_ALT : 0); }
static void tell(Node &n, uint32_t phase, Point at, const std::vector<std::string> &paths = {}) {
    Bytes b;
    b.u32(phase); b.f32(at.x); b.f32(at.y);
    b.b += sys::list(paths).b;
    b.f32(n.frame.w);
    emit(n.slot, 10, 0, b);
}

/// Takes what is dragged over one window.
class Door final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDropTarget> {
public:
    Door(HWND h, Window *w) : handle(h), window(w) { CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper)); }
    /// The window goes.
    void shut() { window = nullptr; visit.reset(); on = {}; }

    STDMETHODIMP DragEnter(IDataObject *data, DWORD keys, POINTL p, DWORD *effect) override {
        if (!effect) return E_INVALIDARG;
        visit.reset();
        on = {};
        if (window && data) visit = std::make_unique<Visit>(data);
        *effect = step(keys, p, *effect);
        POINT at{p.x, p.y};
        if (helper) helper->DragEnter(handle, data, &at, *effect);
        return S_OK;
    }
    STDMETHODIMP DragOver(DWORD keys, POINTL p, DWORD *effect) override {
        if (!effect) return E_INVALIDARG;
        *effect = step(keys, p, *effect);
        POINT at{p.x, p.y};
        if (helper) helper->DragOver(&at, *effect);
        return S_OK;
    }
    STDMETHODIMP DragLeave() override {
        if (helper) helper->DragLeave();
        leave();
        visit.reset();
        return S_OK;
    }
    STDMETHODIMP Drop(IDataObject *data, DWORD keys, POINTL p, DWORD *effect) override {
        if (!effect) return E_INVALIDARG;
        // What it carries now, which may be more than it said on the way.
        if (window && data && visit) visit->what.data = data;
        const uint32_t allowed = *effect;
        *effect = step(keys, p, allowed);
        POINT at{p.x, p.y};
        if (helper) helper->Drop(data, &at, *effect);
        *effect = *effect ? take(keys, allowed, *effect) : NONE;
        visit.reset();
        return S_OK;
    }

private:
    HWND handle;
    Window *window;
    Com<IDropTargetHelper> helper;
    std::unique_ptr<Visit> visit;
    Ref on;      // the node it is over, which wants it
    Point last;  // in its points

    Over overOf(Node &n, Point at, DWORD keys, uint32_t allowed) { return {at, visit->what, allowed, modsOf(keys), carrying()}; }
    void leave() {
        Node *n = std::exchange(on, {}).get();
        if (!n) return;
        if (Taker *t = n->get<Taker>(); t && taken) { auto left = t->how.left; if (left) left(*n); }
        else if (n->get<Wants>()) tell(*n, LEAVE, last);
    }
    uint32_t step(DWORD keys, POINTL p, uint32_t allowed) {
        if (!window || !visit) return NONE;
        POINT q{p.x, p.y};
        ScreenToClient(handle, &q);
        const Point at{q.x / window->scale(), q.y / window->scale()};
        // Whoever is innermost and wants it.
        Node *to = nullptr;
        uint32_t does = NONE;
        bool byItself = false;
        for (Node *n = under(*window, at, [](Node &n) { return n.get<Taker>() || n.get<Wants>(); }); n && !to; n = n->parent) {
            if (Taker *t = n->get<Taker>(); t && t->how.over) {
                auto over = t->how.over;
                const Ref still(n);
                does = over(*n, overOf(*n, n->local(at), keys, allowed)) & allowed;
                if (does) { to = n; byItself = true; break; }
                if (!still || !window || !visit) return NONE;
            }
            // Never a move: who carries them would take them away.
            const uint32_t can = allowed & COPY ? COPY : allowed & LINK;
            if (Wants *w = n->get<Wants>(); w && can && visit->pleases(w->kinds)) { to = n; does = can; }
        }
        if (on.get() != to || taken != byItself) {
            const Ref next(to);
            leave();
            to = next.get();
            on = next;
            taken = byItself;
            if (!to) return NONE;
            last = to->local(at);
            if (!byItself) tell(*to, ENTER, last);
        } else if (to) {
            const Point now = to->local(at);
            const bool moved = now.x != last.x || now.y != last.y;
            last = now;
            if (Wants *w = to->get<Wants>(); w && !byItself && w->moves && moved) tell(*to, STEP, now);
        }
        return does;
    }
    uint32_t take(DWORD keys, uint32_t allowed, uint32_t does) {
        Node *n = std::exchange(on, {}).get();
        if (!n || !visit) return NONE;
        if (Taker *t = n->get<Taker>(); t && taken) {
            auto dropped = t->how.dropped;
            return dropped ? dropped(*n, overOf(*n, last, keys, allowed)) & allowed : NONE;
        }
        Wants *w = n->get<Wants>();
        if (!w) return NONE;
        const std::string kinds = w->kinds;
        if (auto paths = visit->chosen(kinds); !paths.empty()) { tell(*n, DROP, last, paths); return does; }
        auto later = visit->promises(kinds);
        if (later.empty()) { tell(*n, LEAVE, last); return NONE; }
        receive(visit->what.data.Get(), std::move(later), [to = Ref(n), at = last](std::vector<std::string> paths) {
            if (Node *n = to.get()) tell(*n, paths.empty() ? LEAVE : DROP, at, paths);
        });
        return does;
    }
    bool taken = false; // by a part, not with files for Blood
};

// ---- Windows

static auto &doors() { static auto &all = *new std::map<HWND, std::pair<Window *, Com<Door>>>; return all; }
static LRESULT CALLBACK hear(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    auto i = doors().find(h);
    Window *w = i == doors().end() ? nullptr : i->second.first;
    auto at = [&] { return Point{GET_X_LPARAM(lp) / w->scale(), GET_Y_LPARAM(lp) / w->scale()}; };
    switch (msg) {
        // A press that only closes a menu carries nothing away.
        case WM_LBUTTONDOWN: if (w && !standsIn() && !menu::isOpen() && !controls::flyout::closedBy(*w, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) pressed(*w, at()); break;
        case WM_MOUSEMOVE: if (w && wp & MK_LBUTTON && stepped(*w, at())) return 0; break;
        case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: letGo(); break;
        case WM_DESTROY:
            if (!w) break;
            RevokeDragDrop(h);
            i->second.second->shut();
            doors().erase(i);
            break;
        case WM_NCDESTROY: RemoveWindowSubclass(h, hear, id); break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}
static void open(Ref node, int tries) {
    Node *n = node.get();
    Window *w = n ? n->window() : nullptr;
    HWND h = w ? w->hwnd() : nullptr;
    if (!h) { if (n && tries) after(50, [=] { open(node, tries - 1); }); return; } // one that floats may get its window later
    if (doors().count(h)) return;
    auto door = Microsoft::WRL::Make<Door>(h, w);
    if (!door || !SetWindowSubclass(h, hear, 1, 0)) return;
    if (HRESULT hr = RegisterDragDrop(h, door.Get()); FAILED(hr)) log("nothing can be dropped on a window: 0x%08lx", hr);
    doors()[h] = {w, door};
}
void watch(Node *n) { afterCommit([r = Ref(n)] { open(r, 4); }); }

void takes(Node *n, Takes how) { if (n) { n->ensure<Taker>().how = std::move(how); watch(n); } }
void takesNot(Node *n) { if (n) n->drop<Taker>(); }
bool wantsFiles(const Node *n) { for (; n; n = n->parent) if (n->get<Wants>()) return true; return false; }

VEIN_LOAD {
    onFacet(13, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) { n->drop<Wants>(); return; }
        auto &w = n->ensure<Wants>();
        w.moves = r.flag();
        w.kinds = r.str();
        watch(n);
    });
}
}
