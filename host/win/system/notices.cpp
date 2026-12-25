// Adapted from other work and changed; see THIRD_PARTY.md.
// Notices of the app: Windows' toasts, now or later. Windows knows an app without a package by what the registry has under its
// id: a name, an icon, and the class (COM) whose `Activate` hears a press, for which it starts the app when that does not run.
//
// Windows has nothing that repeats: so many times ahead are planned, and more each time the app runs.
#include "settings.h"
#include "../desktop/desktop.h"
#include <chrono>
#include <mmsystem.h>
#include <notificationactivationcallback.h>
#include <wrl/implements.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Notifications.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "windowsapp.lib")

namespace vein::sys {

namespace {
namespace toasts = winrt::Windows::UI::Notifications;
using winrt::Windows::Data::Xml::Dom::XmlDocument;
using winrt::Windows::Foundation::DateTime;
using winrt::Windows::Foundation::TimeSpan;

/// Of all of them: a toast is found by its tag and this.
const wchar_t *const GROUP = L"vein";
const wchar_t *const KEPT = L"notices";
Queue &turns() { static auto &q = *new Queue; return q; }

enum Repeat : uint32_t { NEVER, HOURLY, DAILY, WEEKLY, MONTHLY, YEARLY };
struct Action { std::string id, title; bool opens, danger; std::string reply; };
struct Notice {
    std::string id, title, subtitle, body, sound, group;
    uint64_t at = 0;
    uint32_t repeat = NEVER;
    bool silent = false;
    std::vector<Action> actions;
};
Notice readNotice(Reader r) {
    Notice n;
    n.id = r.str(); n.title = r.str(); n.subtitle = r.str(); n.body = r.str();
    n.at = take64(r);
    n.repeat = r.u32();
    n.silent = r.flag();
    n.sound = r.str(); n.group = r.str();
    for (uint32_t left = r.u32(); left && r.at && r.at < r.end; left--) {
        Action a;
        a.id = r.str(); a.title = r.str(); a.opens = r.flag(); a.danger = r.flag(); a.reply = r.str();
        n.actions.push_back(std::move(a));
    }
    return n;
}

// ---- What a toast says

std::string escaped(std::string_view s) {
    std::string out;
    for (unsigned char c : s) switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\t': case '\n': case '\r': out += char(c); break;
        default: if (c >= ' ') out += char(c); // the others no XML can have
    }
    return out;
}
/// Any text for XML and back, and between the bars of `pressed`.
std::string opened(std::string_view hex) {
    std::string out;
    auto digit = [](char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; };
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out += char(digit(hex[i]) << 4 | digit(hex[i + 1]));
    return out;
}
/// What comes back with a press: the notice, the button, whether it opens the app, and the field that goes with it.
std::string pressOf(const Notice &n, const Action *a, bool opens, std::string_view field) {
    return hexed(n.id) + "|" + (a ? hexed(a->id) : "") + "|" + (opens ? "1" : "0") + "|" + std::string(field);
}
/// The sound it comes with when that is Windows' to play.
std::string soundOf(const Notice &n) {
    if (n.silent) return "<audio silent=\"true\"/>";
    if (n.sound.empty()) return "";
    // Only an app in a package may name a file. For the others the app plays it, while it runs.
    return desk::packaged() ? "<audio src=\"ms-appx:///resources/" + escaped(n.sound) + "\"/>" : "";
}
std::wstring xmlOf(const Notice &n, bool mute) {
    std::string s = "<toast useButtonStyle=\"true\" launch=\"" + pressOf(n, nullptr, true, "") + "\"><visual><binding template=\"ToastGeneric\">";
    for (auto *line : {&n.title, &n.subtitle, &n.body}) if (!line->empty() || line == &n.title) s += "<text>" + escaped(*line) + "</text>";
    s += "</binding></visual>" + (mute ? "<audio silent=\"true\"/>" : soundOf(n));
    if (!n.actions.empty()) {
        s += "<actions>";
        // Windows takes five of each, and the fields before the buttons.
        const size_t count = std::min<size_t>(n.actions.size(), 5);
        auto field = [&](size_t i) { return n.actions[i].reply.empty() ? std::string() : "f" + std::to_string(i); };
        for (size_t i = 0; i < count; i++) if (!field(i).empty()) s += "<input id=\"" + field(i) + "\" type=\"text\" placeHolderContent=\"" + escaped(n.actions[i].reply) + "\"/>";
        for (size_t i = 0; i < count; i++) {
            const Action &a = n.actions[i];
            s += "<action content=\"" + escaped(a.title) + "\" arguments=\"" + pressOf(n, &a, a.opens, field(i)) + "\" activationType=\"" + (a.opens ? "foreground" : "background") + "\"";
            if (!field(i).empty()) s += " hint-inputId=\"" + field(i) + "\"";
            if (a.danger) s += " hint-buttonStyle=\"Critical\"";
            s += "/>";
        }
        s += "</actions>";
    }
    return wide(s + "</toast>");
}
/// 64 characters at most.
winrt::hstring tagOf(std::string_view id) {
    const std::wstring w = wide(id);
    return winrt::hstring(!w.empty() && w.size() <= 64 ? w : wide(hexed(digest(id))));
}

// ---- Presses

GUID classOf() {
    static const GUID g = [] {
        GUID g;
        const std::string d = digest("vein.notices:" + app().id);
        memcpy(&g, d.data(), sizeof g);
        g.Data3 = (g.Data3 & 0x0FFF) | 0x4000;
        g.Data4[0] = (g.Data4[0] & 0x3F) | 0x80;
        return g;
    }();
    return g;
}
void pressed(const std::string &what, const std::map<std::string, std::string> &fields) {
    std::vector<std::string> parts{""};
    for (char c : what) if (c == '|') parts.emplace_back(); else parts.back() += c;
    if (parts.size() < 4) return;
    auto typed = fields.find(parts[3]);
    Bytes b;
    b.str(opened(parts[0]));
    b.str(opened(parts[1]));
    b.str(typed == fields.end() ? std::string() : typed->second);
    mail("notice", b.b);
    if (parts[2] != "1") return;
    // Now: Windows lets the app come to the front only during the press.
    desk::toFront();
    post([] { if (!desk::shows()) { desk::openedAgain(); desk::toFront(); } });
}

using namespace Microsoft::WRL;
struct Presses final : RuntimeClass<RuntimeClassFlags<ClassicCom>, INotificationActivationCallback> {
    STDMETHODIMP Activate(LPCWSTR, LPCWSTR what, const NOTIFICATION_USER_INPUT_DATA *data, ULONG count) override {
        std::map<std::string, std::string> fields;
        for (ULONG i = 0; data && i < count; i++) if (data[i].Key && data[i].Value) fields[narrow(data[i].Key)] = narrow(data[i].Value);
        if (what) pressed(narrow(what), fields);
        return S_OK;
    }
};
struct MakesPresses final : RuntimeClass<RuntimeClassFlags<ClassicCom>, IClassFactory> {
    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID as, void **out) override {
        *out = nullptr;
        return outer ? CLASS_E_NOAGGREGATION : Make<Presses>().CopyTo(as, out);
    }
    STDMETHODIMP LockServer(BOOL) override { return S_OK; }
};
/// From here on the presses come to this copy of the app, on the main thread.
void hear() {
    static bool hears;
    if (std::exchange(hears, true) || scripted()) return;
    DWORD ticket;
    if (HRESULT hr = CoRegisterClassObject(classOf(), Make<MakesPresses>().Get(), CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &ticket); FAILED(hr)) log("nothing hears the notices: %s", failure(DWORD(hr)).words.c_str());
}

// ---- Who shows them. All from here on is on `turns`.

std::wstring idKey() { return L"Software\\Classes\\AppUserModelId\\" + wide(app().id); }
void introduce() {
    static bool done;
    if (std::exchange(done, true) || desk::packaged()) return;
    wchar_t name[40];
    StringFromGUID2(classOf(), name, 40);
    const std::wstring icon = under(dataFolder(), L"notice.png");
    makeFolder(dataFolder());
    DWORD e = desk::regPut(idKey(), L"DisplayName", wide(app().name));
    if (!e && desk::iconToFile(256, icon)) e = desk::regPut(idKey(), L"IconUri", icon);
    if (!e) e = desk::regPut(L"Software\\Classes\\CLSID\\" + std::wstring(name) + L"\\LocalServer32", nullptr, L"\"" + program() + L"\" -ToastActivated");
    if (!e) e = desk::regPut(idKey(), L"CustomActivator", name);
    if (e) log("Windows does not learn whose the notices are: %s", failure(e).words.c_str());
}
toasts::ToastNotifier shower() {
    introduce();
    return desk::packaged() ? toasts::ToastNotificationManager::CreateToastNotifier() : toasts::ToastNotificationManager::CreateToastNotifier(winrt::hstring(wide(app().id)));
}
/// Windows does not ask: they show until the user turns them off in the settings. It knows nothing of an app that showed none.
bool allowed(const toasts::ToastNotifier &by) {
    try { return by.Setting() == toasts::NotificationSetting::Enabled; }
    catch (winrt::hresult_error const &e) { if (e.code() == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) return true; throw; }
}
void unplan(const toasts::ToastNotifier &by, const winrt::hstring *tag) {
    for (auto one : by.GetScheduledToastNotifications()) if (one.Group() == GROUP && (!tag || one.Tag() == *tag)) by.RemoveFromSchedule(one);
}

// ---- When

uint64_t nowMs() {
    FILETIME f;
    GetSystemTimePreciseAsFileTime(&f);
    return ((uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10000;
}
SYSTEMTIME localOf(uint64_t ms) {
    const uint64_t t = ms * 10000 + 116444736000000000ull;
    const FILETIME f{DWORD(t), DWORD(t >> 32)};
    SYSTEMTIME utc, local;
    if (!FileTimeToSystemTime(&f, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return {};
    return local;
}
uint64_t msOf(const SYSTEMTIME &local) {
    SYSTEMTIME utc;
    FILETIME f;
    if (!TzSpecificLocalTimeToSystemTime(nullptr, &local, &utc) || !SystemTimeToFileTime(&utc, &f)) return 0;
    return ((uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10000;
}
/// The next times after `now` that `at` stands for: the minute of it, the time of day, that and the weekday, the day of the
/// month, or the day of the year. A month without that day is left out.
std::vector<uint64_t> timesOf(uint64_t at, uint32_t repeat, uint64_t now) {
    using namespace std::chrono;
    const uint64_t HOUR = 3600'000;
    // About two weeks, two months, and years of the rare ones.
    const size_t most = repeat == HOURLY ? 336 : repeat == DAILY ? 60 : repeat == WEEKLY ? 52 : repeat == MONTHLY ? 24 : 5;
    std::vector<uint64_t> all;
    if (repeat == HOURLY) {
        uint64_t t = now - now % HOUR + at % HOUR;
        if (t <= now) t += HOUR;
        for (; all.size() < most; t += HOUR) all.push_back(t);
        return all;
    }
    SYSTEMTIME is = localOf(at);
    const SYSTEMTIME today = localOf(now);
    const year_month_day first{year(today.wYear), month(today.wMonth), day(today.wDay)};
    auto add = [&](year_month_day d) {
        if (!d.ok()) return;
        is.wYear = WORD(int(d.year()));
        is.wMonth = WORD(unsigned(d.month()));
        is.wDay = WORD(unsigned(d.day()));
        if (const uint64_t t = msOf(is); t > now) all.push_back(t);
    };
    const unsigned dayOf = is.wDay, monthOf = is.wMonth, weekdayOf = is.wDayOfWeek;
    if (!is.wYear || !today.wYear) return all;
    for (int k = 0; all.size() < most && k < 4000; k++) {
        if (repeat == DAILY) add(year_month_day{sys_days(first) + days(k)});
        else if (repeat == WEEKLY) { const sys_days d = sys_days(first) + days(k); if (weekday(d).c_encoding() == weekdayOf) add(year_month_day{d}); }
        else if (repeat == MONTHLY) { const year_month m = first.year() / first.month() + months(k); add(m / day(dayOf)); }
        else { add((first.year() + years(k)) / month(monthOf) / day(dayOf)); if (k > 40) break; }
    }
    return all;
}
void plan(const toasts::ToastNotifier &by, const Notice &n, uint64_t at) {
    XmlDocument d;
    d.LoadXml(xmlOf(n, false));
    toasts::ScheduledToastNotification t(d, DateTime(TimeSpan(int64_t(at) * 10000 + 116444736000000000ll)));
    t.Tag(tagOf(n.id));
    t.Group(GROUP);
    by.AddToSchedule(t);
}
/// Plans those of a repeating notice that are not planned yet.
void planAhead(const toasts::ToastNotifier &by, const Notice &n) {
    std::set<uint64_t> there;
    const winrt::hstring tag = tagOf(n.id);
    for (auto one : by.GetScheduledToastNotifications()) if (one.Group() == GROUP && one.Tag() == tag)
        there.insert(uint64_t(one.DeliveryTime().time_since_epoch().count() - 116444736000000000ll) / 10000);
    for (uint64_t t : timesOf(n.at, n.repeat, nowMs())) if (!there.count(t)) plan(by, n, t);
}
void planMore() {
    try {
        const Pairs all = keptPairs(KEPT);
        if (all.empty()) return;
        const auto by = shower();
        for (auto &[id, bytes] : all) {
            auto *at = reinterpret_cast<const uint8_t *>(bytes.data());
            planAhead(by, readNotice({at, at + bytes.size()}));
        }
    } catch (winrt::hresult_error const &e) { log("the notices that repeat are not planned further: %s", winrt::to_string(e.message()).c_str()); }
}

// ---- What the app asks for

/// What repeats is kept as the app wrote it. `at` stands for a day in there, also when it was 0 for now.
void keepNotice(const std::string &id, const std::string *bytes) {
    Pairs all = keptPairs(KEPT);
    const size_t had = all.size();
    std::erase_if(all, [&](auto &one) { return one.first == id; });
    if (!bytes && all.size() == had) return;
    if (bytes) all.emplace_back(id, *bytes);
    keepPairs(KEPT, std::move(all));
}
/// A sound of the app's own for a notice without a package: whether it can be played now.
std::wstring playable(const Notice &n) {
    if (n.silent || n.sound.empty() || desk::packaged()) return {};
    const std::wstring path = file(n.sound);
    QUERY_USER_NOTIFICATION_STATE state;
    const bool heard = SUCCEEDED(SHQueryUserNotificationState(&state)) && state == QUNS_ACCEPTS_NOTIFICATIONS;
    return heard && path.size() > 4 && !_wcsicmp(path.c_str() + path.size() - 4, L".wav") && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES ? path : std::wstring();
}
void show(uint32_t request, const std::string &bytes) {
    try {
        auto *from = reinterpret_cast<const uint8_t *>(bytes.data());
        Notice n = readNotice({from, from + bytes.size()});
        const auto by = shower();
        if (!allowed(by)) { answer(request, DENIED, "the user does not allow notifications"); return; }
        const winrt::hstring tag = tagOf(n.id);
        unplan(by, &tag);
        const uint64_t now = nowMs();
        if (n.repeat != NEVER) {
            std::string kept = bytes;
            if (!n.at) {
                n.at = now;
                // Where `readNotice` finds it, after the four texts.
                Bytes before;
                for (auto *s : {&n.id, &n.title, &n.subtitle, &n.body}) before.str(*s);
                Bytes at;
                put64(at, now);
                kept.replace(before.b.size(), 8, at.b);
            }
            keepNotice(n.id, &kept);
            planAhead(by, n);
        } else {
            keepNotice(n.id, nullptr);
            if (n.at > now) plan(by, n, n.at);
            else {
                const std::wstring sound = playable(n);
                XmlDocument d;
                d.LoadXml(xmlOf(n, !sound.empty()));
                toasts::ToastNotification t(d);
                t.Tag(tag);
                t.Group(GROUP);
                by.Show(t);
                if (!sound.empty()) PlaySoundW(sound.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
            }
        }
        answer(request, DONE);
    } catch (winrt::hresult_error const &e) { answer(request, FAILED, winrt::to_string(e.message())); }
}
void takeBack(const std::string *id) {
    try {
        if (id) keepNotice(*id, nullptr); else keepPairs(KEPT, {});
        const winrt::hstring tag = id ? tagOf(*id) : winrt::hstring(), of(wide(app().id));
        unplan(shower(), id ? &tag : nullptr);
        const auto shown = toasts::ToastNotificationManager::History();
        if (desk::packaged()) { if (id) shown.Remove(tag, GROUP); else shown.RemoveGroup(GROUP); }
        else if (id) shown.Remove(tag, GROUP, of);
        else shown.RemoveGroup(GROUP, of);
    } catch (winrt::hresult_error const &) {} // there were none
}
}

VEIN_LOAD {
    turns();
    onMail("notice");
    atLaunch([] {
        if (scripted()) return true;
        // Notices of an earlier run may lie there still, and the press on one may have started this run.
        if (desk::packaged() || desk::regText(idKey(), L"CustomActivator")) hear();
        turns().run(planMore);
        every(12 * 3600'000, [] { turns().run(planMore); });
        return true;
    });
    onCall("notice.permission", [](uint32_t request, Reader) {
        if (scripted()) { reply(request, UNSUPPORTED); return; }
        turns().run([request] {
            try {
                Bytes b;
                b.u32(allowed(shower()) ? 2 : 1);
                answer(request, DONE, b.b);
            } catch (winrt::hresult_error const &e) { answer(request, UNSUPPORTED, winrt::to_string(e.message())); }
        });
    });
    onCall("notice.show", [](uint32_t request, Reader r) {
        if (scripted()) { reply(request, UNSUPPORTED); return; }
        hear();
        turns().run([request, bytes = std::string(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at))] { show(request, bytes); });
    });
    onCall("notice.cancel", [](uint32_t, Reader r) {
        if (!scripted()) turns().run([id = std::string(r.str())] { takeBack(&id); });
    });
    onCall("notice.clear", [](uint32_t, Reader) {
        if (!scripted()) turns().run([] { takeBack(nullptr); });
    });
}
}
