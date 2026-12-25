// Media views by their key, addresses, what the user allows, and pictures that are loaded.
#include "blood.h"
#include "media.h"
#include "../system/http.h"
#include <bit>
#include <mfapi.h>
#include <shlwapi.h>
#include <unordered_map>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "windowscodecs.lib")

/// The media views made in Blood: host/win/media/media.blood.
extern "C" bool VeinDoerAct(const char *key, uint64_t length, uint32_t op, vein::plain::Reader args, uint32_t request);

namespace vein::media {

// ---- By their key

static auto &doers() { static auto &all = *new std::unordered_map<std::string, Doer *>; return all; }

void Doer::keep(std::string_view key) {
    if (key != kept) {
        if (auto i = doers().find(kept); i != doers().end() && i->second == this) doers().erase(i);
        kept = key;
    }
    doers()[kept] = this;
}
Doer::~Doer() {
    if (auto i = doers().find(kept); i != doers().end() && i->second == this) doers().erase(i);
}

// ---- Events and answers

double takeDouble(Reader &r) { return std::bit_cast<double>(sys::take64(r)); }
void putDouble(Bytes &b, double n) { sys::put64(b, std::bit_cast<uint64_t>(n)); }

void tell(Ref node, uint32_t code, float b, std::string body) {
    if (sys::onMain()) { if (node) emit(node.slot, code, b, body); return; }
    post([=, body = std::move(body)] { if (node) emit(node.slot, code, b, body); });
}
void unsupported(uint32_t request) { sys::answer(request, sys::UNSUPPORTED, "not supported"); }
void allowed(uint32_t request, uint32_t a) {
    Bytes b;
    b.u32(a);
    sys::answer(request, sys::DONE, b.b);
}

std::string said(HRESULT hr) {
    // Media Foundation keeps its words in a library of its own, which nobody loaded for them.
    static const HMODULE own = LoadLibraryExW(L"mferror.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_SEARCH_SYSTEM32);
    wchar_t *text = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD n = FormatMessageW(flags | FORMAT_MESSAGE_FROM_SYSTEM, nullptr, DWORD(hr), 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    if (!n && own) n = FormatMessageW(flags | FORMAT_MESSAGE_FROM_HMODULE, own, DWORD(hr), 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    while (n && (text[n - 1] <= L' ' || text[n - 1] == L'.')) n--;
    std::string s = n ? narrow({text, n}) : "";
    LocalFree(text);
    if (s.empty()) {
        char code[32];
        snprintf(code, sizeof code, "Windows error 0x%08lX", static_cast<unsigned long>(hr));
        s = code;
    }
    return s;
}

bool ready() {
    static const bool there = [] {
        for (const wchar_t *one : {L"mfplat.dll", L"mfreadwrite.dll", L"mf.dll"})
            if (!LoadLibraryExW(one, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) return false;
        return SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL));
    }();
    return there;
}

// ---- Addresses

std::string schemeOf(std::string_view s) {
    const size_t colon = s.find(':');
    if (colon == s.npos || colon < 2 || !isalpha(static_cast<unsigned char>(s[0]))) return {};
    for (char c : s.substr(0, colon)) if (!isalnum(static_cast<unsigned char>(c)) && c != '+' && c != '-' && c != '.') return {};
    std::string name = sys::lower(s.substr(0, colon));
    return name == "app" || name == "temp" || name == "documents" || name == "cache" ? std::string() : name;
}
std::wstring pathOf(std::string_view s) {
    if (s.empty()) return {};
    const std::string scheme = schemeOf(s);
    if (scheme.empty()) return sys::fileOf(s);
    if (scheme != "file") return {};
    std::wstring path(32768, L'\0');
    DWORD n = DWORD(path.size());
    if (FAILED(PathCreateFromUrlW(wide(s).c_str(), path.data(), &n, 0))) return {};
    path.resize(n);
    return path;
}
std::wstring linkOf(const std::wstring &file) {
    if (file.empty()) return {};
    std::wstring url(32768, L'\0');
    DWORD n = DWORD(url.size());
    if (FAILED(UrlCreateFromPathW(file.c_str(), url.data(), &n, 0))) return {};
    url.resize(n);
    return url;
}
std::wstring link(std::string_view s) {
    if (s.empty()) return {};
    return schemeOf(s).empty() ? linkOf(sys::fileOf(s)) : wide(s);
}
std::wstring temp(std::wstring_view extension) {
    std::wstring folder = sys::filled([](wchar_t *room, DWORD size) { return GetTempPathW(size, room); });
    return folder + sys::uniqueName() + L"." + std::wstring(extension);
}

// ---- What the user allows

/// "Allow", "Deny" or "Prompt" at one place of Windows' own record; "" when it has none.
static std::wstring consent(HKEY root, const std::wstring &key) {
    wchar_t v[16] = {};
    DWORD n = sizeof v;
    return RegGetValueW(root, key.c_str(), L"Value", RRF_RT_REG_SZ, nullptr, v, &n) == ERROR_SUCCESS ? v : L"";
}
uint32_t privacy(const wchar_t *what) {
    const std::wstring at = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\") + what;
    const std::wstring policy = L"Software\\Policies\\Microsoft\\Windows\\AppPrivacy";
    const wchar_t *rule = !wcscmp(what, L"webcam") ? L"LetAppsAccessCamera" : !wcscmp(what, L"microphone") ? L"LetAppsAccessMicrophone" : L"LetAppsAccessLocation";
    DWORD ruled = 0, n = sizeof ruled;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, policy.c_str(), rule, RRF_RT_REG_DWORD, nullptr, &ruled, &n) == ERROR_SUCCESS && ruled == 2) return ALLOW_RESTRICTED;
    // The switch of the computer, the user's, the one for programs that come from no store, and what was said to this one,
    // whose path is written with "#" for "\".
    if (consent(HKEY_LOCAL_MACHINE, at) == L"Deny") return ALLOW_RESTRICTED;
    if (consent(HKEY_CURRENT_USER, at) == L"Deny" || consent(HKEY_CURRENT_USER, at + L"\\NonPackaged") == L"Deny") return ALLOW_DENIED;
    std::wstring self = sys::program();
    for (wchar_t &c : self) if (c == L'\\') c = L'#';
    const std::wstring own = consent(HKEY_CURRENT_USER, at + L"\\NonPackaged\\" + self);
    return own == L"Deny" ? ALLOW_DENIED : own == L"Prompt" ? ALLOW_NOT_ASKED : ALLOW_GRANTED;
}
void askPrivacy(uint32_t request, bool asking, const wchar_t *page, std::function<uint32_t()> now) {
    const uint32_t is = now();
    if (!asking || is != ALLOW_NOT_ASKED || scripted() || openOutside(std::wstring(L"ms-settings:") + page)) { allowed(request, is); return; }
    struct Looks { Timer timer; bool away = false; };
    auto l = std::make_shared<Looks>();
    l->timer = every(500, [=] {
        const HWND in = GetForegroundWindow();
        DWORD whose = 0;
        GetWindowThreadProcessId(in, &whose);
        const bool here = in && whose == GetCurrentProcessId();
        if (!here) l->away = true;
        const uint32_t is = now();
        if (is == ALLOW_NOT_ASKED && !(here && l->away)) return;
        cancel(l->timer);
        allowed(request, is);
    });
}

// ---- Pictures

ID2D1Bitmap *Still::on(ID2D1DeviceContext *dc) {
    if (!bitmap || made != gfx().generation) {
        bitmap = nullptr;
        made = gfx().generation;
        const auto how = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(dc->CreateBitmap({w, h}, pixels.data(), w * 4, how, &bitmap))) return nullptr;
    }
    return bitmap.Get();
}
std::shared_ptr<Still> decode(const void *bytes, size_t size, HRESULT &hr, UINT most) {
    Com<IWICImagingFactory> wic;
    Com<IWICStream> stream;
    Com<IWICBitmapDecoder> decoder;
    Com<IWICBitmapFrameDecode> frame;
    Com<IWICFormatConverter> plain;
    Com<IWICBitmapScaler> smaller;
    auto s = std::make_shared<Still>();
    if (size > UINT32_MAX) { hr = E_OUTOFMEMORY; return nullptr; }
    if (FAILED(hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))
        || FAILED(hr = wic->CreateStream(&stream))
        || FAILED(hr = stream->InitializeFromMemory(static_cast<BYTE *>(const_cast<void *>(bytes)), DWORD(size)))
        || FAILED(hr = wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(hr = decoder->GetFrame(0, &frame)) || FAILED(hr = frame->GetSize(&s->w, &s->h))) return nullptr;
    if (!s->w || !s->h) { hr = WINCODEC_ERR_BADIMAGE; return nullptr; }
    IWICBitmapSource *from = frame.Get();
    if (const UINT longer = std::max(s->w, s->h); longer > most) {
        s->w = std::max(1u, UINT(uint64_t(s->w) * most / longer));
        s->h = std::max(1u, UINT(uint64_t(s->h) * most / longer));
        if (FAILED(hr = wic->CreateBitmapScaler(&smaller)) || FAILED(hr = smaller->Initialize(from, s->w, s->h, WICBitmapInterpolationModeFant))) return nullptr;
        from = smaller.Get();
    }
    s->pixels.resize(size_t(s->w) * s->h * 4);
    if (FAILED(hr = wic->CreateFormatConverter(&plain))
        || FAILED(hr = plain->Initialize(from, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
        || FAILED(hr = plain->CopyPixels(nullptr, s->w * 4, UINT(s->pixels.size()), s->pixels.data()))) return nullptr;
    return s;
}

static bool young(const std::wstring &file, int days) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(sys::longPath(file).c_str(), GetFileExInfoStandard, &d)) return false;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    const auto ticks = [](FILETIME t) { return int64_t(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime); };
    return ticks(now) - ticks(d.ftLastWriteTime) < int64_t(days) * 86400 * 10000000;
}

namespace {
/// One picture on its way.
struct Loading : std::enable_shared_from_this<Loading> {
    Loaded then;
    std::shared_ptr<sys::Fetch> web;
    std::string from;
    std::wstring keep;

    void done(std::shared_ptr<Still> s, const std::string &why) {
        web = nullptr;
        if (auto tell = std::exchange(then, nullptr)) tell(std::move(s), why);
    }
    void read(std::wstring file, int days) {
        sys::aside([me = shared_from_this(), file = std::move(file), days] {
            HRESULT hr = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
            std::shared_ptr<Still> s;
            if (!days || young(file, days))
                if (auto bytes = sys::readFile(file)) s = decode(bytes->data(), bytes->size(), hr);
            const std::string why = s ? "" : said(hr);
            post([me, s, why, days] { if (!s && days && me->then) me->ask(); else me->done(s, why); });
        });
    }
    /// What was kept is better than nothing, however old it is.
    void without(const std::string &why) {
        web = nullptr;
        if (keep.empty()) { done(nullptr, why); return; }
        sys::aside([me = shared_from_this(), why] {
            HRESULT hr;
            std::shared_ptr<Still> s;
            if (auto bytes = sys::readFile(me->keep)) s = decode(bytes->data(), bytes->size(), hr);
            post([me, s, why] { me->done(s, s ? "" : why); });
        });
    }
    void ask() {
        auto to = sys::address(from);
        if (!to) { done(nullptr, "no address of a picture"); return; }
        sys::Ask a;
        a.to = *to;
        a.headers = {{"Accept", "image/*"}};
        a.whole = true;
        sys::Failure why;
        sys::Fetch::Ear ear;
        ear.end = [me = shared_from_this()](const sys::Failure *f) {
            if (!me->then || !me->web) return;
            if (f) { me->without(f->words); return; }
            const uint32_t status = me->web->answer().status;
            if (status < 200 || status > 299) { me->without("the server answered " + std::to_string(status)); return; }
            sys::aside([me, bytes = std::move(me->web->body())] {
                HRESULT hr;
                auto s = decode(bytes.data(), bytes.size(), hr);
                if (s && !me->keep.empty() && sys::makeFolder(sys::folderOf(me->keep))) sys::writeFile(me->keep, bytes);
                const std::string why = s ? "" : said(hr);
                post([me, s, why] { me->done(s, why); });
            });
        };
        web = sys::fetch(std::move(a), std::move(ear), why);
        if (!web) done(nullptr, why.words);
    }
};
}
Stop load(const std::string &from, Loaded then, const std::wstring &keep, int days) {
    auto one = std::make_shared<Loading>();
    one->then = std::move(then);
    one->from = from;
    one->keep = keep;
    const std::string scheme = schemeOf(from);
    if (scheme.empty() || scheme == "file") one->read(pathOf(from), 0);
    else if (!keep.empty()) one->read(keep, std::max(days, 1));
    else post([one] { if (one->then) one->ask(); });
    return [one] {
        one->then = nullptr;
        if (one->web) one->web->drop();
        one->web = nullptr;
    };
}

Rect fitted(float w, float h, Size box, uint32_t fit) {
    if (fit == 2 || w <= 0 || h <= 0) return {0, 0, box.w, box.h};
    const float across = box.w / w, down = box.h / h, by = fit == 1 ? std::max(across, down) : std::min(across, down);
    return {(box.w - w * by) / 2, (box.h - h * by) / 2, w * by, h * by};
}

VEIN_LOAD {
    onCall("media.do", [](uint32_t request, Reader a) {
        const std::string key(a.str());
        const uint32_t op = a.u32();
        if (auto i = doers().find(key); i != doers().end()) i->second->act(op, a, request);
        else if (VeinDoerAct(key.data(), key.size(), op, plain::of(a), request)) {}
        else reply(request, sys::NOTHING, "no media view with the key " + key);
    });
}

}
