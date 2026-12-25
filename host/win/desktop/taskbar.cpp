// The app's button in the taskbar: whether there is one, its badge and progress, and the menu of `desktop.dock` as the tasks
// of its jump list. Windows shows the documents opened last there by itself, once their types are the app's.
#include "desktop.h"
#include "../overlay/words.h"
#include <atomic>
#include <propkey.h>
#include <propvarutil.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "propsys.lib")

namespace vein::desk {

const wchar_t *const TASK = L"--vein-task=";

namespace {
enum { ON_MENU = 3301 };

bool shown = true;       // the windows have buttons
std::string badge;
float progress = -1;
std::map<int, HICON> &badges() { static auto &all = *new std::map<int, HICON>; return all; } // by their size, for `badge`

ITaskbarList3 *bar() {
    static ITaskbarList3 *b = [] {
        ITaskbarList3 *b = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&b))) && FAILED(b->HrInit())) { b->Release(); b = nullptr; }
        return b;
    }();
    return b;
}

// ---- Badge and progress

HICON badgeOf(int side) {
    if (auto known = badges().find(side); known != badges().end()) return known->second;
    std::wstring words = wide(badge);
    const bool number = std::all_of(words.begin(), words.end(), [](wchar_t c) { return c >= '0' && c <= '9'; });
    // What nobody could read at this size is only a dot.
    if (words.size() > 2) words = number ? L"99+" : L"";
    return badges()[side] = iconDrawn(side, [&](Draw &d) {
        const float r = side / 2.f;
        d.dc->FillEllipse({{r, r}, r, r}, brush(D2D1::ColorF(0xC42B1C)));
        lettersIn(d, words, {side * 0.09f, 0, side * 0.82f, float(side)}, side * 0.72f, D2D1::ColorF(D2D1::ColorF::White));
    });
}
void dress(HWND h) {
    if (!bar() || scripted()) return;
    if (!shown) { bar()->DeleteTab(h); return; }
    HICON icon = badge.empty() ? nullptr : badgeOf(GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(h)));
    bar()->SetOverlayIcon(h, icon, wide(badge).c_str());
    bar()->SetProgressState(h, progress < 0 ? TBPF_NOPROGRESS : TBPF_NORMAL);
    if (progress >= 0) bar()->SetProgressValue(h, ULONGLONG(std::lround(std::min(progress, 1.f) * 1000)), 1000);
}
void dressAll() { for (Window *w : windows()) if (!w->panel()) dress(w->hwnd()); }
void show(std::string words, float done) {
    if (done != done) done = -1;
    if (words == badge && done == progress) return;
    if (words != badge) {
        for (auto &[side, icon] : badges()) if (icon) DestroyIcon(icon);
        badges().clear();
        badge = std::move(words);
    }
    progress = done;
    dressAll();
}

// ---- The jump list
//
// Choosing a task starts the app once more, with the task on its command line; `desk::launched` hands that to the copy that
// runs. A list outlives the app that wrote it, so a task is known by its place and its title.

struct Task { std::string title; int n = 0; bool line = false; bool operator==(const Task &) const = default; };
struct { uint32_t slot = 0; std::vector<Task> tasks; bool described = false; std::string chosen; } dock;

std::string nameOfTask(const Task &t) {
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : t.title) hash = (hash ^ c) * 1099511628211ull;
    char s[40];
    snprintf(s, sizeof s, "%d-%016llx", t.n, static_cast<unsigned long long>(hash));
    return s;
}
std::vector<Task> readTasks(Reader r) {
    enum { ITEM = 1, MENU, END, LINE, HEADER, ROLE };
    enum { DISABLED = 4, SETTINGS = 64 };
    struct Around { std::string title; bool off; };
    std::vector<Around> around;
    std::vector<Task> all;
    for (int n = 0; r.at && r.at < r.end;) {
        const uint32_t kind = r.u32(), flags = r.u32();
        std::string title(r.str());
        r.str(); // its shortcut
        if (const size_t bar = title.find('|'); bar != title.npos) title.erase(0, bar + 1);
        const bool off = flags & DISABLED || (!around.empty() && around.back().off);
        if (kind == MENU) around.push_back({title, off});
        else if (kind == END) { if (!around.empty()) around.pop_back(); }
        else if (kind == LINE) { if (!all.empty() && !all.back().line) all.push_back({"", 0, true}); }
        else if (kind == ITEM) {
            const int place = n++;
            if (title.empty() && flags & SETTINGS) title = words::own(words::Settings);
            if (off || title.empty()) continue;
            // There are no menus in a menu here.
            for (size_t i = around.size(); i-- > 0;) if (!around[i].title.empty()) title = around[i].title + " \u203A " + title;
            all.push_back({title, place});
        }
    }
    while (!all.empty() && all.back().line) all.pop_back();
    return all;
}

Com<IShellLinkW> linkOf(const Task &t) {
    Com<IShellLinkW> link;
    Com<IPropertyStore> store;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) || FAILED(link.As(&store))) return nullptr;
    PROPVARIANT v;
    if (t.line) {
        InitPropVariantFromBoolean(TRUE, &v);
        store->SetValue(PKEY_AppUserModel_IsDestListSeparator, v);
    } else {
        link->SetPath(sys::program().c_str());
        link->SetArguments((TASK + wide(nameOfTask(t))).c_str());
        link->SetIconLocation(sys::program().c_str(), 0);
        if (FAILED(InitPropVariantFromString(wide(t.title).c_str(), &v))) return nullptr;
        store->SetValue(PKEY_Title, v);
        PropVariantClear(&v);
    }
    return SUCCEEDED(store->Commit()) ? link : nullptr;
}
HRESULT write(const std::vector<Task> &tasks, bool documents) {
    const std::wstring id = wide(app().id);
    Com<ICustomDestinationList> list;
    Com<IObjectCollection> all;
    Com<IObjectArray> removed;
    UINT room = 0;
    HRESULT hr = CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&list));
    if (FAILED(hr)) return hr;
    // Without a list of ours Windows makes one with the documents alone.
    if (tasks.empty()) return list->DeleteList(id.c_str());
    if (FAILED(hr = list->SetAppID(id.c_str())) || FAILED(hr = list->BeginList(&room, IID_PPV_ARGS(&removed)))
        || FAILED(hr = CoCreateInstance(CLSID_EnumerableObjectCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all)))) return hr;
    if (documents) list->AppendKnownCategory(KDC_RECENT);
    for (auto &t : tasks) if (auto link = linkOf(t)) all->AddObject(link.Get());
    if (FAILED(hr = list->AddUserTasks(all.Get()))) { list->AbortList(); return hr; }
    return list->CommitList();
}
/// The newest one wins, whatever thread is faster.
void keepList(std::vector<Task> tasks) {
    static std::atomic<uint32_t> newest;
    if (scripted()) return;
    sys::apart([tasks = std::move(tasks), turn = ++newest, documents = !app().files.empty()] {
        static std::mutex one;
        std::lock_guard l(one);
        if (turn != newest) return;
        if (HRESULT hr = write(tasks, documents); FAILED(hr)) log("no jump list: %s", sys::failure(DWORD(hr)).words.c_str());
    });
}
void choose() {
    if (!dock.described || dock.chosen.empty()) return;
    const std::string task = std::exchange(dock.chosen, {});
    const Task *found = nullptr;
    // Where it was when the list was written, else wherever it went since.
    for (auto &t : dock.tasks) if (!t.line && nameOfTask(t) == task) found = &t;
    if (!found) for (auto &t : dock.tasks) if (!t.line && nameOfTask(t).substr(nameOfTask(t).find('-')) == task.substr(std::min(task.size(), task.find('-')))) { found = &t; break; }
    if (found) emit(dock.slot, ON_MENU, float(found->n));
}

Stop docked(uint32_t slot, Reader r) {
    const std::string words(r.str());
    show(words, r.f32());
    auto tasks = readTasks(r);
    dock.slot = slot;
    if (!std::exchange(dock.described, true) || tasks != dock.tasks) { dock.tasks = tasks; keepList(std::move(tasks)); }
    // Not while the batch is applied that describes it.
    if (!dock.chosen.empty()) post(choose);
    return sys::claim("dock", [] {
        show("", -1);
        dock.described = false;
        dock.tasks.clear();
        keepList({});
    });
}
}

bool inTaskbar() { return shown; }
void taskbarPolicy(bool on) {
    if (std::exchange(shown, on) == on || !bar()) return;
    for (Window *w : windows()) if (!w->panel() && IsWindowVisible(w->hwnd())) {
        if (on) bar()->AddTab(w->hwnd());
        dress(w->hwnd());
    }
}
void taskChosen(const std::string &task) { dock.chosen = task; choose(); }

VEIN_LOAD {
    onSource("dock", docked);
    // Each time Windows makes a button: for a new window, and for all of them when Explorer starts again.
    hooks().message = [](Window &w, UINT m, WPARAM, LPARAM, LRESULT &) {
        static const UINT made = RegisterWindowMessageW(L"TaskbarButtonCreated");
        if (m == made && !w.panel() && (!shown || !badge.empty() || progress >= 0)) dress(w.hwnd());
        return false;
    };
}
}
