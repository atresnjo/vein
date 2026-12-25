// Which font a family name means: the app's own ones, the system's, and names for a kind of font.
#include "layout.h"
#include "../system/system.h"
#pragma comment(lib, "dwrite.lib")

namespace vein::text {

static std::string own;                       // `vein.font_family`
static std::vector<std::wstring> files;       // the app's fonts, and those added while it runs
static Com<IDWriteFontCollection1> ours;
static bool made;
static std::unordered_map<std::string, std::pair<std::wstring, Com<IDWriteFontCollection>>> &found() { static auto &m = *new std::unordered_map<std::string, std::pair<std::wstring, Com<IDWriteFontCollection>>>; return m; }

static void gather(const std::wstring &folder) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring name = f.cFileName;
        if (name[0] == L'.') continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { gather(folder + L"\\" + name); continue; }
        std::string end = sys::lower(narrow(name.size() > 4 ? name.substr(name.size() - 4) : name));
        if (end == ".ttf" || end == ".otf" || end == ".ttc" || end == ".otc") files.push_back(folder + L"\\" + name);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}
static IDWriteFontCollection1 *collection() {
    static bool looked;
    if (!looked) { looked = true; gather(resourceFolder() + L"\\fonts"); }
    if (made) return ours.Get();
    made = true;
    ours.Reset();
    Com<IDWriteFactory5> f;
    Com<IDWriteFontSetBuilder1> builder;
    Com<IDWriteFontSet> set;
    if (files.empty() || FAILED(gfx().dwrite->QueryInterface(IID_PPV_ARGS(&f))) || FAILED(f->CreateFontSetBuilder(&builder))) return nullptr;
    for (auto &path : files) {
        Com<IDWriteFontFile> file;
        if (FAILED(f->CreateFontFileReference(path.c_str(), nullptr, &file)) || FAILED(builder->AddFontFile(file.Get()))) log("not a font: %s", narrow(path).c_str());
    }
    if (SUCCEEDED(builder->CreateFontSet(&set))) f->CreateFontCollectionFromFontSet(set.Get(), &ours);
    return ours.Get();
}
static bool has(IDWriteFontCollection *c, const std::wstring &name) {
    UINT32 at;
    BOOL there = FALSE;
    return c && SUCCEEDED(c->FindFamilyName(name.c_str(), &at, &there)) && there;
}
static IDWriteFontCollection *systems() {
    static const Com<IDWriteFontCollection> c = [] { Com<IDWriteFontCollection> c; gfx().dwrite->GetSystemFontCollection(&c); return c; }();
    return c.Get();
}
static std::wstring first(std::initializer_list<const wchar_t *> names) {
    for (auto *n : names) if (has(systems(), n)) return n;
    return L"Segoe UI";
}
static std::wstring plain(float size) {
    // The variable font has a cut for each range of sizes, under a name of its own.
    return first({size < 11 ? L"Segoe UI Variable Small" : size < 20 ? L"Segoe UI Variable Text" : L"Segoe UI Variable Display", L"Segoe UI"});
}
void setFamily(std::string_view s) { if (own != s) { own = std::string(s); found().clear(); } }

std::pair<std::wstring, Com<IDWriteFontCollection>> family(std::string_view families, bool mono, float size) {
    std::string all(families.empty() && !mono ? std::string_view(own) : families);
    std::string key = all + (mono ? "|m|" : "|p|") + (size < 11 ? 's' : size < 20 ? 't' : 'd');
    if (auto got = found().find(key); got != found().end()) return got->second;
    auto keep = [&](std::wstring name, IDWriteFontCollection *c) { return found()[key] = {std::move(name), c}; };
    for (std::string_view rest = all; !rest.empty();) {
        std::string_view one = rest.substr(0, rest.find(','));
        rest.remove_prefix(std::min(rest.size(), one.size() + 1));
        std::string name;
        for (char c : one) if (c != '\'' && c != '"') name += c;
        while (!name.empty() && name.front() == ' ') name.erase(0, 1);
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name.empty()) continue;
        const std::string low = sys::lower(name);
        if (low == "system-ui" || low == "sans-serif" || low == "ui-sans-serif" || low == "-apple-system" || low == "ui-rounded") return keep(plain(size), nullptr);
        if (low == "serif" || low == "ui-serif") return keep(first({L"Sitka Text", L"Cambria", L"Georgia"}), nullptr);
        if (low == "monospace" || low == "ui-monospace") { mono = true; break; }
        std::wstring w = wide(name);
        if (has(collection(), w)) return keep(w, ours.Get());
        if (has(systems(), w)) return keep(w, nullptr);
    }
    return mono ? keep(first({L"Cascadia Mono", L"Consolas"}), nullptr) : keep(plain(size), nullptr);
}

std::string addFont(std::string_view bytes) {
    // DirectWrite reads it for as long as it is in use, so it lies in a file that the next start clears away.
    std::wstring folder = cacheFolder() + L"\\fonts";
    static bool cleared;
    if (!std::exchange(cleared, true)) {
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &f);
        if (h != INVALID_HANDLE_VALUE) { do if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((folder + L"\\" + f.cFileName).c_str()); while (FindNextFileW(h, &f)); FindClose(h); }
    }
    std::wstring path = folder + L"\\" + sys::uniqueName();
    if (!sys::makeFolder(folder) || !sys::writeFile(path, bytes)) return {};
    Com<IDWriteFontFile> file;
    Com<IDWriteFactory5> f;
    Com<IDWriteFontSetBuilder1> builder;
    Com<IDWriteFontSet> set;
    Com<IDWriteFontCollection1> one;
    Com<IDWriteFontFamily1> first;
    Com<IDWriteLocalizedStrings> names;
    UINT32 at = 0, length = 0;
    BOOL there = FALSE;
    if (FAILED(gfx().dwrite->QueryInterface(IID_PPV_ARGS(&f))) || FAILED(f->CreateFontFileReference(path.c_str(), nullptr, &file)) || FAILED(f->CreateFontSetBuilder(&builder)) || FAILED(builder->AddFontFile(file.Get()))
        || FAILED(builder->CreateFontSet(&set)) || FAILED(f->CreateFontCollectionFromFontSet(set.Get(), &one)) || !one->GetFontFamilyCount() || FAILED(one->GetFontFamily(0, &first)) || FAILED(first->GetFamilyNames(&names))) {
        file.Reset(); set.Reset(); one.Reset(); first.Reset(); names.Reset();
        DeleteFileW(path.c_str());
        return {};
    }
    names->FindLocaleName(L"en-us", &at, &there);
    if (!there) at = 0;
    names->GetStringLength(at, &length);
    std::wstring name(length + 1, 0);
    names->GetString(at, name.data(), length + 1);
    name.resize(length);
    collection();
    files.push_back(path);
    made = false;
    found().clear();
    return narrow(name);
}
}
