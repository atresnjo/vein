// Adapted from other work and changed; see THIRD_PARTY.md.
// The app as a whole: what it was started with, one copy of it, its place among the others, and quitting.
#include "desktop.h"
#include "../system/settings.h"
#include <appmodel.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")

namespace vein::desk {

enum { ON_REOPEN = 3304, ON_QUITTING = 3305 };
static const wchar_t *const AFTER = L"VEIN_AFTER";

static uint32_t reopened, asked;     // the slots of those who listen, 0 for none
static bool keeps, single, hiddenApp; // goes on without windows; the only copy; `Policy.Hidden`
/// What `app hide` took off the screen: true for one that is minimized.
static auto &tookAway() { static auto &all = *new std::vector<std::pair<HWND, bool>>; return all; }

bool packaged() {
    static const bool yes = [] { UINT32 n = 0; return GetCurrentPackageFullName(&n, nullptr) != APPMODEL_ERROR_NO_PACKAGE; }();
    return yes;
}

// ---- Front and back

bool shows() {
    for (Window *w : windows()) if (!w->panel() && IsWindowVisible(w->hwnd())) return true;
    return false;
}
void toFront() {
    if (scripted() || hiddenApp) return;
    for (auto &[h, minimized] : std::exchange(tookAway(), {})) {
        if (!IsWindow(h)) continue;
        if (!minimized) ShowWindow(h, SW_SHOWNA);
        else if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    }
    Window *w = front();
    if (!w || !IsWindowVisible(w->hwnd())) return;
    if (IsIconic(w->hwnd())) ShowWindow(w->hwnd(), SW_RESTORE);
    SetForegroundWindow(w->hwnd());
}
static void hide() {
    if (scripted()) return;
    // Out of the taskbar a minimized window would lie above it as a small title bar.
    const bool minimized = inTaskbar();
    std::vector<HWND> all;
    for (Window *w : windows()) if (!w->panel() && w->open()) all.push_back(w->hwnd());
    for (HWND h : all) { tookAway().emplace_back(h, minimized); ShowWindow(h, minimized ? SW_MINIMIZE : SW_HIDE); }
}
void openedAgain() {
    if (reopened) emit(reopened, ON_REOPEN);
    else if (!shows()) actOnFront(5);
}
static void bounce(bool untilSeen) {
    Window *w = front();
    if (!w || scripted()) return;
    DWORD who = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &who);
    if (who == GetCurrentProcessId()) return;
    FLASHWINFO f{sizeof f, w->hwnd(), DWORD(untilSeen ? FLASHW_ALL | FLASHW_TIMERNOFG : FLASHW_ALL), untilSeen ? 0u : 1u, 0};
    FlashWindowEx(&f);
}

// ---- What it was started with

namespace {
struct Launch {
    std::vector<std::string> args, links, files;
    std::string task;
    bool plain() const { return links.empty() && files.empty() && task.empty(); }
};
bool isOurLink(std::string_view s) {
    const size_t colon = s.find(':');
    if (colon == s.npos || s.size() > 16384) return false;
    for (auto &scheme : app().schemes) if (sys::same(scheme, s.substr(0, colon))) return true;
    return false;
}
Launch readLaunch() {
    Launch l;
    int n = 0;
    wchar_t **all = CommandLineToArgvW(GetCommandLineW(), &n);
    const std::string task = narrow(TASK);
    for (int i = 1; all && i < n; i++) {
        const std::wstring one = all[i];
        // How Windows starts it for a notice, see system/notices_win.blood.
        if (one == L"-ToastActivated" || one == L"-Embedding") continue;
        const std::string s = narrow(one);
        if (s.starts_with(task)) { l.task = s.substr(task.size()); continue; }
        l.args.push_back(s);
        if (isOurLink(s)) { l.links.push_back(s); continue; }
        if (one.empty() || one[0] == L'-') continue;
        // Relative to where it was started, which another copy does not know.
        const std::wstring path = sys::filled([&](wchar_t *room, DWORD size) { return GetFullPathNameW(one.c_str(), size, room, nullptr); });
        if (GetFileAttributesW(sys::longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES) l.files.push_back(narrow(path));
    }
    LocalFree(all);
    return l;
}
Launch &launch() { static auto &l = *new Launch(readLaunch()); return l; }

void deliver(const Launch &l) {
    for (auto &link : l.links) sys::mail("link", link);
    if (!l.files.empty()) sys::mail("opened", sys::list(l.files).b);
    if (!l.task.empty()) taskChosen(l.task);
}

// ---- One copy
//
// The first one of an app holds a mutex, and its `sys::ear` has a title the others find. They hand it links and files, and
// end, as an app on the Mac gets them. One started without any goes on beside it, unless the app wants a single one.

const ULONG_PTR HANDS = 0x5665'696e; // "Vein"
enum : LRESULT { TOOK = 1, GO_ON = 2 };
HANDLE turn;

/// One with a data folder of its own, for trying something out, is another app.
const std::wstring &firstName() {
    static const auto &name = *new std::wstring(L"vein." + wide(app().id) + L"." + wide(sys::hexed(sys::digest(sys::lower(narrow(dataFolder())))).substr(0, 16)));
    return name;
}
bool isFirst() {
    if (!turn) turn = CreateMutexW(nullptr, FALSE, (L"Local\\" + firstName()).c_str());
    if (!turn) return true;
    static bool mine;
    if (mine) return true;
    const DWORD got = WaitForSingleObject(turn, 0);
    mine = got == WAIT_OBJECT_0 || got == WAIT_ABANDONED;
    if (mine) SetWindowTextW(sys::ear(), firstName().c_str());
    return mine;
}
/// Gives the first copy what this one was started with. True when it took it, and this one is not needed. `must` when the
/// app wants one copy, whatever the other one says.
bool handOver(bool must) {
    for (int tries = 0; tries < 100 && !isFirst(); tries++) {
        // It may be starting itself, or on its way out.
        HWND to = FindWindowW(L"VeinEar", firstName().c_str());
        if (!to) { Sleep(50); continue; }
        const Launch &l = launch();
        Bytes b = sys::list(l.args);
        b.b += sys::list(l.links).b;
        b.b += sys::list(l.files).b;
        b.str(l.task);
        b.u32(must);
        COPYDATASTRUCT data{HANDS, DWORD(b.b.size()), b.b.data()};
        DWORD who = 0;
        GetWindowThreadProcessId(to, &who);
        AllowSetForegroundWindow(who);
        DWORD_PTR said = 0;
        if (!SendMessageTimeoutW(to, WM_COPYDATA, 0, LPARAM(&data), SMTO_ABORTIFHUNG, 5000, &said)) {
            if (IsWindow(to)) return false;
            continue; // it ended meanwhile
        }
        return said == TOOK;
    }
    return false;
}
std::optional<LRESULT> handed(const COPYDATASTRUCT *data) {
    if (!data || data->dwData != HANDS || !data->lpData) return std::nullopt;
    Reader r{static_cast<const uint8_t *>(data->lpData), static_cast<const uint8_t *>(data->lpData) + data->cbData};
    Launch l;
    l.args = sys::takeList(r);
    l.links = sys::takeList(r);
    l.files = sys::takeList(r);
    l.task = r.str();
    const bool must = r.flag();
    // Without a window it was started again to have one, not to have a second copy.
    if (l.plain() && !must && !single && shows()) return GO_ON;
    std::erase_if(l.links, [](const std::string &s) { return !isOurLink(s); });
    // The other one waits for the answer, and Windows lets it give away the front only while it is there.
    toFront();
    post([l, must] {
        if (single || must) sys::mail("launched again", sys::list(l.args).b);
        deliver(l);
        if (l.plain() || !shows()) openedAgain();
        toFront();
    });
    return TOOK;
}
/// Ends this copy, which has no window yet or one nobody saw.
[[noreturn]] void leave() {
    sys::disk().finish();
    ExitProcess(0);
}

bool launched() {
    // One that `startNext` opened: the copy before it still writes its files.
    if (wchar_t pid[16]; GetEnvironmentVariableW(AFTER, pid, 16)) {
        SetEnvironmentVariableW(AFTER, nullptr);
        if (sys::Handle before{OpenProcess(SYNCHRONIZE, FALSE, DWORD(_wtoi(pid)))}) WaitForSingleObject(before.get(), 15000);
    }
    if (scripted()) return true;
    // `vein run` starts it to see the newest one, beside one that is installed.
    if (!isFirst() && !(developing() && launch().plain()) && handOver(false)) return false;
    deliver(launch());
    sys::aside(regOpens);
    return true;
}
void onlyOne() {
    if (scripted() || single) return;
    if (!isFirst() && handOver(true)) leave();
    single = true;
}
}

bool startNext() {
    SetEnvironmentVariableW(AFTER, std::to_wstring(GetCurrentProcessId()).c_str());
    std::wstring command = L"\"" + sys::program() + L"\"";
    STARTUPINFOW s{sizeof s};
    PROCESS_INFORMATION p{};
    const bool ok = CreateProcessW(sys::program().c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p);
    if (ok) {
        AllowSetForegroundWindow(p.dwProcessId);
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
    } else log("the app cannot start itself again: %s", sys::failureNow().words.c_str());
    SetEnvironmentVariableW(AFTER, nullptr);
    return ok;
}

/// One listener, which leaves its place empty unless another took it.
static SourceFn heardIn(uint32_t &place) {
    return [&place](uint32_t slot, Reader) -> Stop { place = slot; return [&place, slot] { if (place == slot) place = 0; }; };
}

VEIN_LOAD {
    sys::onMail("link");
    sys::onMail("opened");
    sys::onMail("launched again");
    onSource("reopened", heardIn(reopened));
    onSource("quitting", heardIn(asked));
    atLaunch(launched);
    atEnd([] { if (turn) { SetWindowTextW(sys::ear(), L""); ReleaseMutex(turn); } });
    sys::onMessage(WM_COPYDATA, [](WPARAM, LPARAM l) { return handed(reinterpret_cast<const COPYDATASTRUCT *>(l)); });
    hooks().keepsRunning = [] { return keeps; };
    // Whoever listens saves, asks, and ends with `app quit`, which does not come here.
    hooks().mayQuit = [] { if (!asked) return true; emit(asked, ON_QUITTING); return false; };

    onCall("app policy", [](uint32_t, Reader r) {
        const uint32_t p = r.u32();
        hiddenApp = p >= 2;
        if (!scripted()) taskbarPolicy(p == 0);
    });
    onCall("app activate", [](uint32_t, Reader) { toFront(); });
    onCall("app hide", [](uint32_t, Reader) { hide(); });
    onCall("app keep", [](uint32_t, Reader r) { keeps = r.flag(); });
    onCall("app bounce", [](uint32_t, Reader r) { bounce(r.flag()); });
    onCall("app single", [](uint32_t, Reader) { onlyOne(); });
    onCall("app quit", [](uint32_t, Reader) { post(quit); });
    onCall("app relaunch", [](uint32_t, Reader) { post([] { if (scripted() || startNext()) quit(); }); });
}
}
