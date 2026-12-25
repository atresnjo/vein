// Asking for files and folders, where to save, and what the user gave the app before.
#include "dialogs.h"
#include <shobjidl.h>
#include <wrl/implements.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace vein::sys {

// ---- One dialog after the other

static auto &waiting() { static auto &all = *new std::deque<std::function<void(HWND)>>; return all; }
static bool showing;
static void showNext() {
    if (showing || waiting().empty()) return;
    showing = true;
    auto show = std::move(waiting().front());
    waiting().pop_front();
    apart([show = std::move(show), over = owner()] {
        show(over);
        post([] { showing = false; showNext(); });
    });
}
void ask(std::function<void(HWND)> show) {
    waiting().push_back(std::move(show));
    // What is asked for while operations are applied opens over the window they leave.
    post(showNext);
}
bool mirrored() {
    DWORD layout = 0;
    auto all = languages();
    if (!all.empty()) GetLocaleInfoEx(wide(all.front()).c_str(), LOCALE_IREADINGLAYOUT | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&layout), sizeof layout / sizeof(wchar_t));
    return layout == 1;
}

// ---- What the user gave the app to keep. Windows lets an app open again whatever its user may, so all there is to
// remember is which file it was, for when it was moved or renamed.

namespace { struct Kept { std::string path; uint64_t disk = 0; std::string id; }; }
static std::wstring keptIn() { return under(dataFolder(), L"access.bin"); }
static std::vector<Kept> &kept() {
    static auto &all = *[] {
        auto *all = new std::vector<Kept>;
        std::string bytes = readFile(keptIn()).value_or("");
        auto *p = reinterpret_cast<const uint8_t *>(bytes.data());
        for (Reader r{p, p + bytes.size()}; r.at < r.end;) { Kept k; k.path = r.str(); k.disk = take64(r); k.id = r.str(); if (!k.path.empty()) all->push_back(std::move(k)); }
        return all;
    }();
    return all;
}
static void storeKept() {
    Bytes b;
    for (auto &k : kept()) { b.str(k.path); put64(b, k.disk); b.str(k.id); }
    disk().run([bytes = std::move(b.b)] { makeFolder(dataFolder()); if (!writeFile(keptIn(), bytes)) log("could not keep what was picked: %s", failureNow().words.c_str()); });
}
static bool samePath(const std::string &a, const std::string &b) { return !_wcsicmp(wide(a).c_str(), wide(b).c_str()); }
static bool forget(const std::string &path) {
    auto &all = kept();
    const size_t before = all.size();
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Kept &k) { return samePath(k.path, path); }), all.end());
    return all.size() != before;
}
static HANDLE openPlainly(const std::wstring &path) {
    return CreateFileW(longPath(path).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
}
/// Which file a path names now; without an id where the disk has none.
static Kept marked(const std::wstring &path) {
    Kept k{narrow(path), 0, {}};
    Handle h(openPlainly(path));
    FILE_ID_INFO i;
    if (h.get() != INVALID_HANDLE_VALUE && GetFileInformationByHandleEx(h.get(), FileIdInfo, &i, sizeof i)) {
        k.disk = i.VolumeSerialNumber;
        k.id.assign(reinterpret_cast<const char *>(&i.FileId), sizeof i.FileId);
    }
    return k;
}
/// Where it is now, empty when it is gone. A program that saves puts another file in its place, so the path counts first.
static std::wstring whereNow(const Kept &k) {
    const std::wstring path = wide(k.path);
    if (GetFileAttributesW(longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES) return path;
    if (k.id.size() != sizeof(FILE_ID_128)) return {};
    std::wstring root(path.size() + 2, 0);
    if (!GetVolumePathNameW(path.c_str(), root.data(), DWORD(root.size()))) return {};
    root.resize(wcslen(root.c_str()));
    Handle volume(openPlainly(root));
    FILE_ID_INFO i;
    if (volume.get() == INVALID_HANDLE_VALUE || !GetFileInformationByHandleEx(volume.get(), FileIdInfo, &i, sizeof i) || i.VolumeSerialNumber != k.disk) return {};
    FILE_ID_DESCRIPTOR d{sizeof d, ExtendedFileIdType, {}};
    memcpy(&d.ExtendedFileId, k.id.data(), sizeof d.ExtendedFileId);
    Handle h(OpenFileById(volume.get(), &d, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, FILE_FLAG_BACKUP_SEMANTICS));
    std::wstring now = h.get() && h.get() != INVALID_HANDLE_VALUE ? realPath(h.get()) : std::wstring();
    // What was thrown away is not where the user wants it.
    return now.find(L"\\$Recycle.Bin\\") == now.npos && now.find(L"\\$RECYCLE.BIN\\") == now.npos ? now : std::wstring();
}
/// Answers with the paths picked, and remembers them first when the app keeps them. On any thread.
static void give(uint32_t request, const std::vector<std::wstring> &paths, bool keep) {
    std::vector<std::string> names;
    std::vector<Kept> marks;
    for (auto &p : paths) { names.push_back(narrow(p)); if (keep) marks.push_back(marked(p)); }
    post([request, names = std::move(names), marks = std::move(marks)] {
        for (auto &k : marks) { forget(k.path); kept().push_back(k); }
        if (!marks.empty()) storeKept();
        reply(request, DONE, list(names));
    });
}

// ---- File types

/// The extensions of Apple's names for types, which apps ask with on every system.
static const std::pair<const char *, const char *> TYPES[] = {
    {"public.image", "png jpg jpeg jpe jfif gif webp heic heif avif tif tiff bmp svg ico"},
    {"public.png", "png"}, {"public.jpeg", "jpg jpeg jpe jfif"}, {"com.compuserve.gif", "gif"}, {"org.webmproject.webp", "webp"}, {"public.heic", "heic"},
    {"public.heif", "heif heic"}, {"public.avif", "avif"}, {"public.tiff", "tif tiff"}, {"com.microsoft.bmp", "bmp"}, {"public.svg-image", "svg"}, {"com.microsoft.ico", "ico"},
    {"public.audiovisual-content", "mp4 m4v mov avi mkv webm wmv mpg mpeg mp3 m4a aac wav flac ogg opus wma aif aiff"},
    {"public.movie", "mp4 m4v mov avi mkv webm wmv mpg mpeg"}, {"public.video", "mp4 m4v mov avi mkv webm wmv mpg mpeg"},
    {"public.mpeg-4", "mp4 m4v"}, {"com.apple.quicktime-movie", "mov"}, {"public.avi", "avi"}, {"public.mpeg", "mpg mpeg"},
    {"public.audio", "mp3 m4a aac wav flac ogg opus wma aif aiff"}, {"public.mp3", "mp3"}, {"public.mpeg-4-audio", "m4a"}, {"com.microsoft.waveform-audio", "wav"},
    {"public.aiff-audio", "aif aiff"}, {"org.xiph.flac", "flac"},
    {"public.text", "txt text md markdown csv tsv log json xml yaml yml toml ini html htm css js ts rtf"},
    {"public.plain-text", "txt text md markdown csv tsv log"}, {"public.utf8-plain-text", "txt text"}, {"net.daringfireball.markdown", "md markdown"},
    {"public.comma-separated-values-text", "csv"}, {"public.tab-separated-values-text", "tsv"}, {"public.json", "json"}, {"public.xml", "xml"}, {"public.yaml", "yaml yml"},
    {"public.html", "html htm"}, {"public.css", "css"}, {"com.netscape.javascript-source", "js"}, {"public.rtf", "rtf"}, {"com.adobe.pdf", "pdf"}, {"org.idpf.epub-container", "epub"},
    {"public.source-code", "c h cc cpp hpp m mm swift rs go py rb java kt js ts tsx jsx cs php sh ps1 blood"}, {"public.shell-script", "sh"}, {"public.python-script", "py"},
    {"public.archive", "zip tar gz tgz bz2 xz 7z rar"}, {"public.zip-archive", "zip"}, {"com.pkware.zip-archive", "zip"}, {"org.gnu.gnu-zip-archive", "gz tgz"}, {"public.tar-archive", "tar"},
    {"public.font", "ttf otf ttc woff woff2"}, {"com.microsoft.word.doc", "doc"}, {"org.openxmlformats.wordprocessingml.document", "docx"},
    {"org.openxmlformats.spreadsheetml.sheet", "xlsx"}, {"org.openxmlformats.presentationml.presentation", "pptx"},
    {"com.microsoft.excel.xls", "xls"}, {"com.microsoft.powerpoint.ppt", "ppt"}, {"com.apple.ical.ics", "ics"}, {"public.vcard", "vcf"}, {"public.database", "db sqlite"},
};
std::vector<std::string> extensionsOf(const std::vector<std::string> &types) {
    std::vector<std::string> all;
    auto add = [&](std::string_view one) { if (std::find(all.begin(), all.end(), one) == all.end()) all.emplace_back(one); };
    for (std::string t : types) {
        t = lower(t);
        if (!t.empty() && t[0] == '.') t.erase(0, 1);
        if (t.empty()) continue;
        if (t.find('.') == t.npos) { if (t.find_first_of("*?\\/:;") == t.npos) add(t); continue; }
        if (t == "public.item" || t == "public.data" || t == "public.content" || t == "public.composite-content") return {};
        for (auto &[name, extensions] : TYPES) if (t == name) {
            std::string_view rest = extensions;
            while (!rest.empty()) { auto one = rest.substr(0, rest.find(' ')); rest.remove_prefix(std::min(rest.size(), one.size() + 1)); add(one); }
        }
    }
    return all;
}
/// The same as `*.png;*.jpg`.
static std::wstring patterns(const std::vector<std::string> &types) {
    std::vector<std::string> all;
    for (auto &one : extensionsOf(types)) all.push_back("*." + one);
    return wide(joined(all, ";"));
}
/// What Explorer calls a type, or the patterns themselves for several.
static std::wstring nameFor(const std::wstring &patterns) {
    SHFILEINFOW i{};
    if (patterns.find(L';') == patterns.npos && SHGetFileInfoW(patterns.substr(1).c_str(), FILE_ATTRIBUTE_NORMAL, &i, sizeof i, SHGFI_USEFILEATTRIBUTES | SHGFI_TYPENAME) && *i.szTypeName) return i.szTypeName;
    return patterns;
}

// ---- Opening

static std::wstring pathOf(IShellItem *item) {
    PWSTR p = nullptr;
    if (!item || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) return {};
    CoString held(p);
    return p;
}
namespace {
/// Windows picks either files or folders. Where both will do, the dialog for files has a button that takes the folder.
class TakesFolder final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IFileDialogEvents, IFileDialogControlEvents> {
public:
    std::wstring taken;
    STDMETHODIMP OnButtonClicked(IFileDialogCustomize *c, DWORD) override {
        Com<IFileDialog> dialog;
        Com<IShellItem> item;
        if (FAILED(c->QueryInterface(IID_PPV_ARGS(&dialog)))) return S_OK;
        // The one that is selected, else the one that is open. A .zip says it is a folder too.
        SFGAOF is = 0;
        if (FAILED(dialog->GetCurrentSelection(&item)) || !item || FAILED(item->GetAttributes(SFGAO_FOLDER | SFGAO_STREAM | SFGAO_FILESYSTEM, &is)) || (is & (SFGAO_FOLDER | SFGAO_STREAM | SFGAO_FILESYSTEM)) != (SFGAO_FOLDER | SFGAO_FILESYSTEM)) {
            item.Reset();
            dialog->GetFolder(&item);
        }
        taken = pathOf(item.Get());
        if (!taken.empty()) dialog->Close(S_OK);
        return S_OK;
    }
    STDMETHODIMP OnItemSelected(IFileDialogCustomize *, DWORD, DWORD) override { return S_OK; }
    STDMETHODIMP OnCheckButtonToggled(IFileDialogCustomize *, DWORD, BOOL) override { return S_OK; }
    STDMETHODIMP OnControlActivating(IFileDialogCustomize *, DWORD) override { return S_OK; }
    STDMETHODIMP OnFileOk(IFileDialog *) override { return S_OK; }
    STDMETHODIMP OnFolderChanging(IFileDialog *, IShellItem *) override { return S_OK; }
    STDMETHODIMP OnFolderChange(IFileDialog *) override { return S_OK; }
    STDMETHODIMP OnSelectionChange(IFileDialog *) override { return S_OK; }
    STDMETHODIMP OnShareViolation(IFileDialog *, IShellItem *, FDE_SHAREVIOLATION_RESPONSE *r) override { *r = FDESVR_DEFAULT; return S_OK; }
    STDMETHODIMP OnTypeChange(IFileDialog *) override { return S_OK; }
    STDMETHODIMP OnOverwrite(IFileDialog *, IShellItem *, FDE_OVERWRITE_RESPONSE *r) override { *r = FDEOR_DEFAULT; return S_OK; }
};
}
static std::wstring folderWords() {
    static const std::pair<const char *, const wchar_t *> ALL[] = {
        {"ja", L"このフォルダーを選択"}, {"zh-hant", L"選擇此資料夾"}, {"zh-tw", L"選擇此資料夾"}, {"zh-hk", L"選擇此資料夾"}, {"zh", L"选择此文件夹"}, {"ko", L"이 폴더 선택"},
        {"de", L"Diesen Ordner wählen"}, {"fr", L"Choisir ce dossier"}, {"es", L"Elegir esta carpeta"}, {"pt", L"Escolher esta pasta"}, {"ru", L"Выбрать эту папку"}, {"it", L"Scegli questa cartella"}};
    auto speaks = languages();
    const std::string tag = speaks.empty() ? "" : lower(speaks.front());
    for (auto &[start, words] : ALL) if (tag.rfind(start, 0) == 0) return words;
    return L"Choose this folder";
}

namespace {
/// What a dialog for files is asked with.
struct Look { std::wstring start, message, button; };
struct Pick { bool files, folders, many, keep; Look look; std::wstring types; };
struct Save { std::wstring name; Look look; bool keep; };
}
static void dress(IFileDialog *d, const Look &l) {
    Com<IShellItem> folder;
    if (!l.start.empty() && SUCCEEDED(SHCreateItemFromParsingName(l.start.c_str(), nullptr, IID_PPV_ARGS(&folder)))) d->SetFolder(folder.Get());
    if (!l.message.empty()) d->SetTitle(l.message.c_str());
    if (!l.button.empty()) d->SetOkButtonLabel(l.button.c_str());
}
static Look takeLook(Reader &r) {
    Look l;
    if (auto start = r.str(); !start.empty()) l.start = fileOf(start);
    l.message = wide(r.str());
    l.button = wide(r.str());
    return l;
}
/// The paths, or why there are none.
static HRESULT pickPaths(HWND over, const Pick &p, const std::wstring &folderButton, std::vector<std::wstring> &paths) {
    Com<IFileOpenDialog> d;
    FILEOPENDIALOGOPTIONS how = 0;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d));
    if (FAILED(hr) || FAILED(hr = d->GetOptions(&how))) return hr;
    how |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR;
    if (!p.files) how |= FOS_PICKFOLDERS;
    if (p.many) how |= FOS_ALLOWMULTISELECT;
    if (FAILED(hr = d->SetOptions(how))) return hr;
    dress(d.Get(), p.look);
    if (p.files && !p.types.empty()) {
        std::wstring name = nameFor(p.types);
        COMDLG_FILTERSPEC one{name.c_str(), p.types.c_str()};
        d->SetFileTypes(1, &one);
    }
    Com<TakesFolder> takes;
    DWORD cookie = 0;
    if (Com<IFileDialogCustomize> c; p.files && p.folders && SUCCEEDED(d.As(&c)) && SUCCEEDED(c->AddPushButton(1, folderButton.c_str()))) {
        c->MakeProminent(1);
        takes = Microsoft::WRL::Make<TakesFolder>();
        d->Advise(takes.Get(), &cookie);
    }
    hr = d->Show(over);
    if (cookie) d->Unadvise(cookie);
    if (FAILED(hr)) return hr;
    if (takes && !takes->taken.empty()) { paths.push_back(takes->taken); return S_OK; }
    Com<IShellItemArray> all;
    DWORD count = 0;
    if (FAILED(hr = d->GetResults(&all)) || FAILED(hr = all->GetCount(&count))) return hr;
    for (DWORD i = 0; i < count; i++) {
        Com<IShellItem> item;
        if (SUCCEEDED(all->GetItemAt(i, &item))) if (auto path = pathOf(item.Get()); !path.empty()) paths.push_back(path);
    }
    return paths.empty() ? HRESULT_FROM_WIN32(ERROR_NOT_FOUND) : S_OK;
}
static void refuse(uint32_t request, HRESULT hr) {
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) answer(request, CANCELLED); else answer(request, failure(DWORD(hr)));
}

// ---- Saving

static HRESULT pickPlace(HWND over, const Save &s, std::wstring &path) {
    Com<IFileSaveDialog> d;
    FILEOPENDIALOGOPTIONS how = 0;
    HRESULT hr = CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d));
    if (FAILED(hr) || FAILED(hr = d->GetOptions(&how)) || FAILED(hr = d->SetOptions(how | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR))) return hr;
    dress(d.Get(), s.look);
    std::wstring name = s.name;
    for (wchar_t &c : name) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'-';
    if (size_t dot = name.rfind(L'.'); dot != name.npos && dot && dot + 1 < name.size()) {
        // So that a name typed without it gets the extension.
        std::wstring pattern = L"*" + name.substr(dot), called = nameFor(pattern);
        COMDLG_FILTERSPEC one{called.c_str(), pattern.c_str()};
        d->SetFileTypes(1, &one);
        d->SetDefaultExtension(name.c_str() + dot + 1);
    }
    if (!name.empty()) d->SetFileName(name.c_str());
    Com<IShellItem> item;
    if (FAILED(hr = d->Show(over)) || FAILED(hr = d->GetResult(&item))) return hr;
    path = pathOf(item.Get());
    return path.empty() ? HRESULT_FROM_WIN32(ERROR_NOT_FOUND) : S_OK;
}

// ---- What a share sheet belongs to: dialogs_share.blood opens it

static std::map<std::string, Ref> anchors;

VEIN_LOAD {
    onCall("pick", [](uint32_t request, Reader r) {
        Pick p{};
        p.files = r.flag(); p.folders = r.flag(); p.many = r.flag(); p.keep = r.flag();
        p.look = takeLook(r);
        auto types = takeList(r);
        if (std::find(types.begin(), types.end(), "public.folder") != types.end()) { p.folders = true; if (types.size() == 1) p.files = false; }
        p.types = patterns(types);
        if (!p.files && !p.folders) p.files = true;
        if (scripted()) { reply(request, CANCELLED); return; }
        ask([request, p, button = folderWords()](HWND over) {
            std::vector<std::wstring> paths;
            if (HRESULT hr = pickPaths(over, p, button, paths); FAILED(hr)) refuse(request, hr); else give(request, paths, p.keep);
        });
    });
    hooks().pickFolder = [](uint32_t request) {
        if (scripted()) { reply(request, 1); return; }
        ask([request](HWND over) {
            std::vector<std::wstring> paths;
            if (FAILED(pickPaths(over, Pick{false, true, false, false, {}, {}}, {}, paths))) answer(request, 1); else answer(request, 0, narrow(paths.front()));
        });
    };
    onCall("pick.save", [](uint32_t request, Reader r) {
        Save s{};
        s.name = wide(r.str());
        s.look = takeLook(r);
        s.keep = r.flag();
        std::string from(r.str());
        std::wstring source;
        if (!from.empty() && (source = fileOf(from)).empty()) { reply(request, DENIED, "outside the app's folders: " + from); return; }
        if (scripted()) { reply(request, CANCELLED); return; }
        ask([request, s, source, bytes = std::string(r.data())](HWND over) {
            std::wstring to;
            if (HRESULT hr = pickPlace(over, s, to); FAILED(hr)) { refuse(request, hr); return; }
            disk().run([request, keep = s.keep, source, to, bytes] {
                DWORD e = 0;
                if (source.empty()) e = writeFile(to, bytes) ? 0 : GetLastError();
                else if (_wcsicmp(realPath(source).c_str(), realPath(to).c_str())) e = placeFile(source, to, true);
                if (e) answer(request, failure(e)); else give(request, {to}, keep);
            });
        });
    });
    onCall("pick.reopen", [](uint32_t request, Reader r) {
        const std::string path(r.str());
        const Kept *found = nullptr;
        for (auto &k : kept()) if (samePath(k.path, path)) found = &k;
        if (!found) { reply(request, NOTHING); return; }
        disk().run([request, path, k = *found] {
            std::wstring now = whereNow(k);
            if (now.empty()) { answer(request, NOTHING); return; }
            Kept fresh = marked(now);
            post([=] {
                if ((fresh.path != path || fresh.disk != k.disk || fresh.id != k.id) && forget(path)) { forget(fresh.path); kept().push_back(fresh); storeKept(); }
                reply(request, DONE, list({fresh.path}));
            });
        });
    });
    onCall("pick.release", [](uint32_t, Reader r) { if (forget(std::string(r.str()))) storeKept(); });

    onFacet(220, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        for (auto i = anchors.begin(); i != anchors.end();) if (!i->second || i->second.id == n->id) i = anchors.erase(i); else ++i;
        if (r.has()) anchors[std::string(r.str())] = Ref(n);
    });
    onCall("share", [](uint32_t request, Reader r) {
        Bytes s;
        for (int i = 0; i < 3; i++) s.str(r.str()); // the text, the link and the title
        const std::string at(r.str());
        std::vector<std::string> files;
        for (auto &f : takeList(r)) if (auto path = fileOf(f); !path.empty()) files.push_back(narrow(path));
        s.b += list(files).b;
        HWND over = nullptr;
        if (auto i = anchors.find(at); i != anchors.end()) if (Node *n = i->second.get()) if (Window *w = hostOf(n->window())) over = w->hwnd();
        VeinShareSheet(over, request, reinterpret_cast<const uint8_t *>(s.b.data()), s.b.size());
    });
}
}
