// Adapted from other work and changed; see THIRD_PARTY.md.
//
// The clipboard, and the formats that it and drags share.
#include "clipboard.h"
#include "../system/system.h"
#include <shlwapi.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace vein::board {

// ---- Formats

static UINT named(const wchar_t *name) { return RegisterClipboardFormatW(name); }
static UINT htmlFormat() { static const UINT f = named(L"HTML Format"); return f; }
static UINT urlFormat() { static const UINT f = named(CFSTR_INETURLW); return f; }
struct Kind { std::string_view name; UINT format; };
static const std::vector<Kind> &known() {
    static const auto &all = *new std::vector<Kind>{
        {"public.utf8-plain-text", CF_UNICODETEXT}, {"public.html", htmlFormat()}, {"public.rtf", named(L"Rich Text Format")}, {"public.url", urlFormat()},
        {"public.png", named(L"PNG")}, {"public.jpeg", named(L"JFIF")}, {"com.compuserve.gif", named(L"GIF")}, {"public.tiff", CF_TIFF},
        {"com.microsoft.bmp", CF_DIB}, {"com.microsoft.bmp", CF_DIBV5}, {"com.microsoft.bmp", CF_BITMAP}, {"public.file-url", CF_HDROP}};
    return all;
}
UINT formatOf(std::string_view kind) {
    for (auto &k : known()) if (k.name == kind) return k.format;
    return kind.empty() ? 0 : named(wide(kind).c_str());
}
static std::string nameOf(UINT format) {
    for (auto &k : known()) if (k.format == format) return std::string(k.name);
    // Those with a number alone are Windows' own, and are made from the ones above.
    wchar_t name[256];
    const int n = format >= 0xC000 ? GetClipboardFormatNameW(format, name, int(std::size(name))) : 0;
    return narrow({name, size_t(n)});
}

HGLOBAL memory(std::string_view bytes) {
    // Memory of no size cannot be locked.
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, std::max<size_t>(bytes.size(), 1));
    void *p = h ? GlobalLock(h) : nullptr;
    if (!p) { if (h) GlobalFree(h); return nullptr; }
    if (bytes.empty()) *static_cast<char *>(p) = 0; else memcpy(p, bytes.data(), bytes.size());
    GlobalUnlock(h);
    return h;
}
std::optional<std::string> bytesOf(HGLOBAL h) {
    const void *p = h ? GlobalLock(h) : nullptr;
    if (!p) return std::nullopt;
    std::string s(static_cast<const char *>(p), GlobalSize(h));
    GlobalUnlock(h);
    return s;
}

// Windows ends lines with "\r\n", Blood with "\n".
static std::string withReturns(std::string_view s) {
    std::string out;
    out.reserve(s.size() + s.size() / 16);
    for (size_t i = 0; i < s.size(); i++) { if (s[i] == '\n' && (i == 0 || s[i - 1] != '\r')) out += '\r'; out += s[i]; }
    return out;
}
static std::string withoutReturns(std::string s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); i++) if (s[i] != '\r' || i + 1 == s.size() || s[i + 1] != '\n') s[n++] = s[i];
    s.resize(n);
    return s;
}
static std::string wideBytes(std::string_view text) {
    const std::wstring w = wide(withReturns(text));
    return std::string(reinterpret_cast<const char *>(w.c_str()), (w.size() + 1) * sizeof(wchar_t));
}
static std::string fromWideBytes(const std::string &bytes) {
    std::wstring all(bytes.size() / sizeof(wchar_t), 0);
    memcpy(all.data(), bytes.data(), all.size() * sizeof(wchar_t));
    return withoutReturns(narrow(std::wstring_view(all).substr(0, all.find(L'\0'))));
}

/// A piece of HTML with the page and the offsets around it that Windows wants.
static std::string htmlBytes(std::string_view piece) {
    static const char HEAD[] = "Version:0.9\r\nStartHTML:%010zu\r\nEndHTML:%010zu\r\nStartFragment:%010zu\r\nEndFragment:%010zu\r\n";
    static const std::string_view BEFORE = "<html><body>\r\n<!--StartFragment-->", AFTER = "<!--EndFragment-->\r\n</body></html>";
    char head[160];
    const size_t start = size_t(snprintf(head, sizeof head, HEAD, size_t(0), size_t(0), size_t(0), size_t(0)));
    const size_t from = start + BEFORE.size(), to = from + piece.size();
    snprintf(head, sizeof head, HEAD, start, to + AFTER.size(), from, to);
    std::string all(head);
    all.append(BEFORE).append(piece).append(AFTER);
    all.push_back(0);
    return all;
}
static std::string pieceOf(std::string all) {
    all.resize(std::min(all.size(), all.find('\0')));
    const size_t page = std::min(all.find('<'), all.size());
    auto offset = [&](const char *name) -> size_t {
        const size_t i = all.find(name);
        if (i >= page) return all.npos;
        const long long n = strtoll(all.c_str() + i + strlen(name), nullptr, 10);
        return n < 0 ? all.npos : size_t(n);
    };
    size_t from = offset("StartFragment:"), to = offset("EndFragment:");
    if (from == all.npos || to == all.npos || from > to || to > all.size()) { from = offset("StartHTML:"); to = std::min(offset("EndHTML:"), all.size()); }
    if (from == all.npos || from > to) { from = page; to = all.size(); }
    std::string piece = all.substr(from, to - from);
    // Cells of a spreadsheet come without the table they are in, and mean nothing by themselves.
    const size_t first = piece.find_first_not_of(" \t\r\n");
    auto begins = [&](std::string_view tag) {
        if (first == piece.npos || !sys::same(std::string_view(piece).substr(first, tag.size()), tag)) return false;
        const size_t after = first + tag.size();
        return after >= piece.size() || !isalnum(static_cast<unsigned char>(piece[after]));
    };
    if (begins("<td") || begins("<th")) piece = "<table><tr>" + piece + "</tr></table>";
    else if (begins("<tr") || begins("<col") || begins("<colgroup") || begins("<tbody") || begins("<thead")) piece = "<table>" + piece + "</table>";
    return piece;
}
static std::string filesBytes(const std::vector<std::wstring> &files) {
    DROPFILES head{};
    head.pFiles = sizeof head;
    head.fWide = TRUE;
    std::wstring names;
    for (auto &f : files) { names += f; names += L'\0'; }
    names += L'\0';
    std::string all(reinterpret_cast<const char *>(&head), sizeof head);
    return all.append(reinterpret_cast<const char *>(names.data()), names.size() * sizeof(wchar_t));
}

std::vector<std::pair<UINT, std::string>> written(const Clip &c) {
    std::vector<std::pair<UINT, std::string>> all;
    if (!c.files.empty()) {
        all.emplace_back(CF_HDROP, filesBytes(c.files));
        // Who pastes them copies them; without this some apps ask.
        const DWORD how = DROPEFFECT_COPY | DROPEFFECT_LINK;
        all.emplace_back(named(CFSTR_PREFERREDDROPEFFECT), std::string(reinterpret_cast<const char *>(&how), sizeof how));
        return all;
    }
    for (auto &[kind, bytes] : c.data) {
        const UINT f = formatOf(kind);
        if (f && f != CF_HDROP) all.emplace_back(f, f == CF_UNICODETEXT || f == urlFormat() ? wideBytes(bytes) : f == htmlFormat() ? htmlBytes(bytes) : bytes);
    }
    if (!c.html.empty()) all.emplace_back(htmlFormat(), htmlBytes(c.html));
    if (!c.text.empty()) all.emplace_back(CF_UNICODETEXT, wideBytes(c.text));
    if (!c.image.empty()) for (auto &one : pictured(c.image)) all.push_back(std::move(one));
    return all;
}

// ---- Reading

bool Held::has(std::string_view kind) {
    if (kind == "com.microsoft.bmp") return has(UINT(CF_DIB)) || has(UINT(CF_DIBV5));
    const UINT f = formatOf(kind);
    return f && (has(f) || (f == CF_UNICODETEXT && has(UINT(CF_TEXT))));
}
std::optional<std::string> Held::text() {
    if (auto b = bytes(CF_UNICODETEXT)) return fromWideBytes(*b);
    // An old app drags only this, in the code page of the computer; the app's own is UTF-8.
    auto b = bytes(CF_TEXT);
    if (!b) return std::nullopt;
    b->resize(std::min(b->size(), b->find('\0')));
    DWORD page = 0;
    GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER, reinterpret_cast<wchar_t *>(&page), sizeof page / sizeof(wchar_t));
    std::wstring w(b->size(), 0);
    w.resize(size_t(std::max(MultiByteToWideChar(page ? page : 1252, 0, b->data(), int(b->size()), w.data(), int(w.size())), 0)));
    return withoutReturns(narrow(w));
}
std::optional<std::string> Held::html() {
    auto b = bytes(htmlFormat());
    return b ? std::optional(pieceOf(std::move(*b))) : std::nullopt;
}
std::vector<std::wstring> Held::files() {
    std::vector<std::wstring> all;
    auto b = bytes(CF_HDROP);
    HGLOBAL h = b && b->size() >= sizeof(DROPFILES) ? memory(*b) : nullptr;
    if (!h) return all;
    auto drop = static_cast<HDROP>(h);
    const UINT count = DragQueryFileW(drop, UINT(-1), nullptr, 0);
    for (UINT i = 0; i < count; i++) {
        std::wstring name(DragQueryFileW(drop, i, nullptr, 0) + 1, 0);
        name.resize(DragQueryFileW(drop, i, name.data(), UINT(name.size())));
        if (sys::isWhole(name)) all.push_back(std::move(name));
    }
    GlobalFree(h);
    return all;
}
std::optional<std::string> Held::data(std::string_view kind) {
    const UINT f = formatOf(kind);
    if (f == CF_UNICODETEXT) return text();
    if (f == htmlFormat()) return html();
    if (f == CF_HDROP) {
        // The first one's address, as the Mac answers.
        auto all = files();
        if (all.empty()) return std::nullopt;
        // Each of its characters takes nine at most.
        std::wstring url(all.front().size() * 9 + 16, 0);
        DWORD size = DWORD(url.size());
        if (FAILED(UrlCreateFromPathW(all.front().c_str(), url.data(), &size, 0))) return std::nullopt;
        url.resize(size);
        return narrow(url);
    }
    auto b = f ? bytes(f) : std::nullopt;
    if (b && f == CF_DIB) { b = bmpOf(*b); if (b->empty()) return std::nullopt; }
    return b && f == urlFormat() ? std::optional(fromWideBytes(*b)) : b;
}
std::vector<std::string> Held::kinds() {
    std::vector<std::string> all;
    for (UINT f : formats()) if (auto name = nameOf(f); !name.empty() && std::find(all.begin(), all.end(), name) == all.end()) all.push_back(std::move(name));
    return all;
}

// ---- The clipboard

static bool open() {
    // Right after a copy, what keeps a history of them or shares them with another computer has it for a moment.
    for (int i = 0; i < 12; i++) { if (OpenClipboard(sys::ear())) return true; Sleep(DWORD(5 + i)); }
    return OpenClipboard(sys::ear());
}
Now::Now() : on(open()) {}
Now::~Now() { if (on) CloseClipboard(); }
bool Now::has(UINT format) { return IsClipboardFormatAvailable(format); }
std::optional<std::string> Now::bytes(UINT format) { return on && has(format) ? bytesOf(GetClipboardData(format)) : std::nullopt; }
static std::vector<UINT> listed() {
    // Known without opening it.
    std::vector<UINT> all(64);
    UINT n = 0;
    while (!GetUpdatedClipboardFormats(all.data(), UINT(all.size()), &n)) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || all.size() > 4096) return {};
        all.resize(all.size() * 2);
    }
    all.resize(n);
    return all;
}
std::vector<UINT> Now::formats() { return listed(); }

bool hasText() { return IsClipboardFormatAvailable(CF_UNICODETEXT); }
std::optional<std::string> text() {
    if (!hasText()) return std::nullopt;
    return Now().text();
}
static bool put(const std::vector<std::pair<UINT, std::string>> &all) {
    if (!open()) return false;
    DWORD error = EmptyClipboard() ? 0 : GetLastError();
    if (!error) for (auto &[format, bytes] : all) {
        HGLOBAL h = memory(bytes);
        if (h && SetClipboardData(format, h)) continue; // the memory is the clipboard's now
        error = GetLastError();
        if (h) GlobalFree(h);
        break;
    }
    CloseClipboard();
    SetLastError(error);
    return !error;
}
bool copy(const Clip &c) { return put(written(c)); }
bool copy(std::string_view text) {
    if (text.empty()) return put({});
    return put({{UINT(CF_UNICODETEXT), wideBytes(text)}});
}

// ---- What Blood asks

/// What is on it, without opening it.
struct Listed final : Held {
    using Held::has;
    bool has(UINT format) override { return IsClipboardFormatAvailable(format); }
    std::optional<std::string> bytes(UINT) override { return std::nullopt; }
    std::vector<UINT> formats() override { return listed(); }
};
static Bytes holds() {
    uint32_t f = 0;
    if (hasText()) f |= 1;
    if (IsClipboardFormatAvailable(htmlFormat())) f |= 2;
    if (IsClipboardFormatAvailable(CF_HDROP)) f |= 8;
    if (Listed().hasPicture()) f |= 4;
    Bytes b;
    b.u32(f);
    b.u32(GetClipboardSequenceNumber());
    b.str(sys::joined(Listed().kinds(), "\n"));
    return b;
}
static void read(uint32_t request, uint32_t what, std::string_view kind) {
    Now now;
    if (!now) { sys::answer(request, sys::failureNow()); return; }
    if (what == 2) {
        auto make = now.picture();
        if (!make) { reply(request, sys::NOTHING); return; }
        sys::aside([=] {
            auto p = make();
            if (!p) { sys::answer(request, sys::NOTHING); return; }
            Bytes b;
            b.u32(p->w); b.u32(p->h);
            b.str(p->kind); b.str(p->bytes);
            sys::answer(request, sys::DONE, std::move(b.b));
        });
        return;
    }
    std::optional<std::string> found;
    if (what == 3) {
        std::vector<std::string> paths;
        for (auto &f : now.files()) paths.push_back(narrow(f));
        if (!paths.empty()) found = sys::list(paths).b;
    } else found = what == 4 ? now.data(kind) : what == 1 ? now.html() : now.text();
    if (found) reply(request, sys::DONE, *found); else reply(request, sys::NOTHING);
}

VEIN_LOAD {
    hooks().copy = [](std::string_view text) { if (!copy(text)) log("could not copy: %s", sys::failureNow().words.c_str()); };
    onCall("clipboard.write", [](uint32_t request, Reader r) {
        Clip c;
        c.text = r.str(); c.html = r.str();
        c.image = r.data();
        std::string kind(r.str()), bytes(r.data());
        if (!kind.empty()) c.data.emplace_back(std::move(kind), std::move(bytes));
        for (auto &path : sys::takeList(r)) if (auto f = sys::fileOf(path); !f.empty()) c.files.push_back(std::move(f));
        const bool ok = copy(c);
        const auto why = sys::failureNow();
        if (!ok) log("could not copy: %s", why.words.c_str());
        if (ok) reply(request, sys::DONE); else sys::answer(request, why);
    });
    onCall("clipboard.read", [](uint32_t request, Reader r) { const uint32_t what = r.u32(); read(request, what, r.str()); });

    static auto &followers = *new sys::Followers;
    sys::onMessage(WM_CLIPBOARDUPDATE, [](WPARAM, LPARAM) -> std::optional<LRESULT> { followers.tell(); return 0; });
    sys::onState("clipboard", [] { return std::optional(holds()); }, [](std::function<void()> changed) -> Stop {
        if (!followers.any()) AddClipboardFormatListener(sys::ear());
        return [stop = followers.add(std::move(changed))] { stop(); if (!followers.any()) RemoveClipboardFormatListener(sys::ear()); };
    });
}
}
