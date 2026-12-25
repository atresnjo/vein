// Files another app only promises, such as a picture in a mail: they are written once they were dropped.
#include "drag.h"
#include "../system/system.h"
#include <objbase.h>
#include <shldisp.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace vein::drag {

/// A part of a name another app gave, as one Windows takes; empty for one that leads elsewhere.
static std::wstring cleaned(std::wstring s) {
    for (wchar_t &c : s) if (c < L' ' || wcschr(L"<>:\"/\\|?*", c)) c = L'_';
    while (!s.empty() && (s.back() == L'.' || s.back() == L' ')) s.pop_back();
    if (s.empty()) return s;
    // Names of devices, also with an ending.
    const std::string stem = sys::lower(narrow(s.substr(0, s.find(L'.'))));
    static const std::set<std::string> DEVICES{"con", "prn", "aux", "nul"};
    const bool port = stem.size() == 4 && (stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) && isdigit(static_cast<unsigned char>(stem[3]));
    return port || DEVICES.count(stem) ? L"_" + s : s;
}

std::vector<Promised> promised(IDataObject *data) {
    static const UINT group = RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    std::vector<Promised> all;
    FORMATETC f{CLIPFORMAT(group), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    if (FAILED(data->GetData(&f, &m))) return all;
    if (auto b = m.tymed == TYMED_HGLOBAL ? board::bytesOf(m.hGlobal) : std::nullopt) {
        const size_t head = offsetof(FILEGROUPDESCRIPTORW, fgd);
        UINT count = 0;
        if (b->size() >= head) memcpy(&count, b->data(), sizeof count);
        for (UINT i = 0; i < count && head + (size_t(i) + 1) * sizeof(FILEDESCRIPTORW) <= b->size(); i++) {
            FILEDESCRIPTORW d;
            memcpy(&d, b->data() + head + i * sizeof d, sizeof d);
            Promised p;
            p.index = LONG(i);
            p.folder = d.dwFlags & FD_ATTRIBUTES && d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
            if (d.dwFlags & FD_FILESIZE) p.size = uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow;
            const std::wstring name(d.cFileName, wcsnlen(d.cFileName, std::size(d.cFileName)));
            // What is in a folder says so in its name.
            for (size_t from = 0; from <= name.size();) {
                const size_t to = std::min(name.find_first_of(L"\\/", from), name.size());
                if (auto part = cleaned(name.substr(from, to - from)); !part.empty()) p.path.push_back(std::move(part));
                from = to + 1;
            }
            if (!p.path.empty()) all.push_back(std::move(p));
        }
    }
    ReleaseStgMedium(&m);
    return all;
}

static bool store(HANDLE f, const void *bytes, size_t size) {
    for (auto *at = static_cast<const char *>(bytes); size;) {
        DWORD n = 0;
        if (!WriteFile(f, at, DWORD(std::min<size_t>(size, 1 << 26)), &n, nullptr) || !n) return false;
        at += n;
        size -= n;
    }
    return true;
}
static bool store(HANDLE f, IStream *s) {
    // Some hand it over read to its end.
    s->Seek({}, STREAM_SEEK_SET, nullptr);
    std::vector<char> room(1 << 18);
    for (;;) {
        ULONG n = 0;
        const HRESULT hr = s->Read(room.data(), ULONG(room.size()), &n);
        if (FAILED(hr) || !store(f, room.data(), n)) return false;
        if (!n || hr == S_FALSE) return true;
    }
}
static bool make(IDataObject *data, const Promised &p, const std::wstring &path) {
    static const UINT contents = RegisterClipboardFormatW(CFSTR_FILECONTENTS);
    FORMATETC f{CLIPFORMAT(contents), nullptr, DVASPECT_CONTENT, p.index, TYMED_ISTREAM | TYMED_HGLOBAL | TYMED_ISTORAGE};
    STGMEDIUM m{};
    if (FAILED(data->GetData(&f, &m))) return false;
    bool ok = false;
    if (m.tymed == TYMED_ISTORAGE && m.pstg) {
        // A whole mail.
        Com<IStorage> to;
        ok = SUCCEEDED(StgCreateDocfile(sys::longPath(path).c_str(), STGM_READWRITE | STGM_SHARE_EXCLUSIVE | STGM_CREATE, 0, &to)) && SUCCEEDED(m.pstg->CopyTo(0, nullptr, nullptr, to.Get()))
            && SUCCEEDED(to->Commit(STGC_DEFAULT));
    } else {
        sys::Handle to(CreateFileW(sys::longPath(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (to.get() != INVALID_HANDLE_VALUE) {
            if (m.tymed == TYMED_ISTREAM && m.pstm) ok = store(to.get(), m.pstm);
            else if (m.tymed == TYMED_HGLOBAL) if (auto b = board::bytesOf(m.hGlobal)) ok = store(to.get(), b->data(), size_t(std::min<uint64_t>(b->size(), p.size.value_or(b->size()))));
        }
    }
    ReleaseStgMedium(&m);
    if (!ok) DeleteFileW(sys::longPath(path).c_str());
    return ok;
}
/// `name` with a number, when there is one of that name.
static std::wstring freePlace(const std::wstring &folder, const std::wstring &name) {
    const size_t dot = name.rfind(L'.');
    const std::wstring stem = name.substr(0, dot), end = dot == name.npos ? L"" : name.substr(dot);
    std::wstring path = folder + L"\\" + name;
    for (int n = 2; GetFileAttributesW(sys::longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES; n++) path = folder + L"\\" + stem + L" (" + std::to_wstring(n) + L")" + end;
    return path;
}
/// On any thread with COM. Answers the outermost of what was made.
static std::vector<std::string> make(IDataObject *data, const std::vector<Promised> &all, const std::wstring &folder) {
    std::vector<std::string> made;
    if (!sys::makeFolder(folder)) return made;
    for (auto &p : all) {
        std::wstring in = folder;
        for (size_t i = 0; i + 1 < p.path.size(); i++) in += L"\\" + p.path[i];
        std::wstring path = p.folder ? in + L"\\" + p.path.back() : freePlace(in, p.path.back());
        if (p.folder ? !sys::makeFolder(path) : !(sys::makeFolder(in) && make(data, p, path))) { log("a dropped file did not come: %s", narrow(p.path.back()).c_str()); continue; }
        std::string top = narrow(p.path.size() > 1 ? folder + L"\\" + p.path.front() : path);
        if (std::find(made.begin(), made.end(), top) == made.end()) made.push_back(std::move(top));
    }
    return made;
}
void receive(IDataObject *data, std::vector<Promised> all, std::function<void(std::vector<std::string>)> then) {
    const std::wstring folder = sys::fileOf("temp:" + narrow(sys::uniqueName()));
    // One that can goes on in the background, so that neither app stands still meanwhile.
    Com<IDataObjectAsyncCapability> later;
    BOOL can = FALSE;
    IStream *passed = nullptr;
    if (SUCCEEDED(data->QueryInterface(IID_PPV_ARGS(&later))) && SUCCEEDED(later->GetAsyncMode(&can)) && can
        && SUCCEEDED(CoMarshalInterThreadInterfaceInStream(__uuidof(IDataObject), data, &passed))) {
        if (SUCCEEDED(later->StartOperation(nullptr))) {
            sys::apart([=, all = std::move(all), then = std::move(then)] {
                std::vector<std::string> made;
                Com<IDataObject> data;
                HRESULT hr = CoGetInterfaceAndReleaseStream(passed, IID_PPV_ARGS(&data));
                if (SUCCEEDED(hr)) {
                    made = make(data.Get(), all, folder);
                    Com<IDataObjectAsyncCapability> later;
                    if (SUCCEEDED(data.As(&later))) later->EndOperation(made.empty() ? E_FAIL : S_OK, nullptr, made.empty() ? DROPEFFECT_NONE : DROPEFFECT_COPY);
                }
                post([=] { then(made); });
            });
            return;
        }
        CoReleaseMarshalData(passed);
        passed->Release();
    }
    // What it holds is gone once this drop is over.
    auto made = make(data, all, folder);
    post([=, then = std::move(then)] { then(made); });
}
}
