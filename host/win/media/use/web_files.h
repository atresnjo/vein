// Adapted from other work and changed; see THIRD_PARTY.md.
//
// Files a web page brings: their names, and their way to where the app wants them. For web.cpp alone.
#pragma once
#include "../media.h"
#include <WebView2.h>
#include <wrl/event.h>

namespace vein::media {
namespace {

/// What a getter of WebView2 gives as text.
template <class T, class B> std::string wordsOf(T *from, HRESULT (STDMETHODCALLTYPE B::*get)(LPWSTR *)) {
    LPWSTR s = nullptr;
    if (!from || FAILED((from->*get)(&s)) || !s) return {};
    return narrow(sys::CoString(s).get());
}

// ---- Names

/// A device of Windows, which no file may be called, whatever its ending: `con`, `COM1.txt`.
bool isDevice(const std::wstring &name) {
    std::wstring stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    for (const wchar_t *one : {L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"}) if (!_wcsicmp(stem.c_str(), one)) return true;
    return stem.size() == 4 && (!_wcsnicmp(stem.c_str(), L"COM", 3) || !_wcsnicmp(stem.c_str(), L"LPT", 3)) && wcschr(L"0123456789\u00b9\u00b2\u00b3", stem[3]);
}
/// The last part of a name a server gave, without what could lead elsewhere, hide it or turn its letters around.
std::wstring safeName(std::wstring_view from) {
    if (const size_t cut = from.find_last_of(L"/\\"); cut != from.npos) from.remove_prefix(cut + 1);
    std::wstring s;
    for (wchar_t c : from) {
        const bool turns = c == 0x061c || c == 0x200e || c == 0x200f || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x206f);
        if (c >= L' ' && !(c >= 0x7f && c < 0xa0) && !turns && !wcschr(L"<>:\"|?*", c)) s += c;
    }
    const auto trim = [&] {
        while (!s.empty() && (s.back() == L'.' || iswspace(s.back()))) s.pop_back();
        size_t n = 0;
        while (n < s.size() && (s[n] == L'.' || iswspace(s[n]))) n++;
        s.erase(0, n);
    };
    trim();
    if (narrow(s).size() > 200) {
        const size_t dot = s.rfind(L'.');
        std::wstring end = dot != s.npos ? s.substr(dot) : L"";
        if (narrow(end).size() > 100) end.clear();
        s.resize(s.size() - end.size());
        while (!s.empty() && narrow(s).size() + narrow(end).size() > 200) { if (IS_LOW_SURROGATE(s.back())) s.pop_back(); if (!s.empty()) s.pop_back(); }
        trim();
        s += end;
    }
    if (isDevice(s)) s.insert(0, L"_");
    return s.empty() ? L"download" : s;
}

std::string whyStopped(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason) {
    static const char *const ALL[] = {
        "the download was interrupted", "the file could not be written", "access to the file was denied", "the disk is full", "the file's name is too long",
        "the file is too large", "the file was found to be harmful", "the file is in use", "a rule of this computer blocks the file", "the file failed a security check",
        "the file was too short", "the file is not what the server promised", "the network failed", "the server took too long", "the internet connection was lost",
        "the server is down", "the request was not valid", "the server failed", "the server cannot go on with the file", "the server sent something else",
        "the server wants to know who asks", "the server's certificate is not good", "the server refused", "the server gave an answer nobody expected", "the file has another length than the server said",
        "the server led to another one", "the download was cancelled", "the app is ending", "the download was paused", "the browser process ended",
    };
    return size_t(reason) < std::size(ALL) ? ALL[reason] : ALL[0];
}

// ---- One file on its way

/// WebView2 writes it into a folder of its own beside its place, and it takes that place when it is whole.
class Download : public std::enable_shared_from_this<Download> {
public:
    enum What : uint32_t { OFFERED, STARTED, FINISHED, FAILED, CANCELLED, LATE, OFF }; // as media.blood reads them
    using All = std::map<std::string, std::shared_ptr<Download>>;

    Ref owner;
    std::shared_ptr<All> all;       // the view's, which keeps it
    std::shared_ptr<void> page;     // it has to stay open until WebView2 has stopped writing
    bool ask = false;               // the app says where it goes
    std::string id;

    void begin(ICoreWebView2DownloadStartingEventArgs *a) {
        args = a;
        args->GetDeferral(&deferral);
        args->get_DownloadOperation(&operation);
        LPWSTR to = nullptr;
        args->get_ResultFilePath(&to);
        name = narrow(safeName(sys::nameOf(to ? to : L"")));
        CoTaskMemFree(to);
        url = wordsOf(operation.Get(), &ICoreWebView2DownloadOperation::get_Uri);
        mime = wordsOf(operation.Get(), &ICoreWebView2DownloadOperation::get_MimeType);
        INT64 n = 0;
        if (operation && SUCCEEDED(operation->get_TotalBytesToReceive(&n)) && n > 0) bytes = uint64_t(n);
        if (ask) { wait(); tell(OFFERED); return; }
        if (const std::string why = save("downloads/" + id + "/" + name, false); !why.empty()) end(FAILED, why);
    }
    bool waits() const { return deferral != nullptr; }
    /// An offer nobody answers ends after a minute.
    void wait() { late = sys::Later(60000, [me = weak_from_this()] { if (const auto d = me.lock(); d && d->waits()) d->cancel(LATE); }); }
    /// Starts writing for `to`, or says why not; then it still waits.
    std::string save(const std::string &to, bool over) {
        const std::wstring file = sys::fileOf(to);
        if (file.empty()) return "outside the app's folders: " + to;
        const DWORD there = GetFileAttributesW(sys::longPath(file).c_str());
        if (there != INVALID_FILE_ATTRIBUTES && (!over || there & FILE_ATTRIBUTE_DIRECTORY)) return "there already: " + to;
        const std::wstring beside = sys::folderOf(file) + L"\\.vein-" + wide(id);
        if (!sys::makeFolder(beside)) return sys::failureNow().words;
        SetFileAttributesW(sys::longPath(beside).c_str(), FILE_ATTRIBUTE_HIDDEN);
        const std::wstring into = beside + L"\\" + sys::nameOf(file);
        if (const HRESULT hr = args->put_ResultFilePath(into.c_str()); FAILED(hr)) { RemoveDirectoryW(sys::longPath(beside).c_str()); return said(hr); }
        path = to;
        place = file;
        folder = beside;
        part = into;
        replace = over;
        late.stop();
        EventRegistrationToken token;
        operation->add_StateChanged(Microsoft::WRL::Callback<ICoreWebView2StateChangedEventHandler>([me = weak_from_this()](ICoreWebView2DownloadOperation *, IUnknown *) {
            // What follows may close the page this comes from.
            post([me] { if (const auto d = me.lock()) d->looked(); });
            return S_OK;
        }).Get(), &token);
        args = nullptr;
        std::exchange(deferral, nullptr)->Complete();
        tell(STARTED);
        return {};
    }
    void cancel(What why) {
        const auto keep = shared_from_this();
        if (waits()) {
            args->put_Cancel(TRUE);
            args = nullptr;
            std::exchange(deferral, nullptr)->Complete();
            end(why);
            return;
        }
        if (over || leaves != STARTED) return;
        // What it wrote goes once WebView2 has stopped writing.
        leaves = why;
        all->erase(id);
        kept().push_back(keep);
        operation->Cancel();
        late = sys::Later(10000, [me = weak_from_this()] { if (const auto d = me.lock()) d->end(d->leaves); });
    }

private:
    /// Those whose view is gone, until they are quiet.
    static std::vector<std::shared_ptr<Download>> &kept() { static auto &them = *new std::vector<std::shared_ptr<Download>>; return them; }

    void looked() {
        if (over) return;
        COREWEBVIEW2_DOWNLOAD_STATE state;
        COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
        if (FAILED(operation->get_State(&state)) || state == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS) return;
        if (state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED) { if (leaves == STARTED) finished(); else end(leaves); return; }
        operation->get_InterruptReason(&reason);
        if (leaves != STARTED) { end(leaves); return; }
        // WebView2 goes on by itself after some of them, so nobody could tell when it is over.
        if (reason == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_SERVER_NO_RANGE || reason == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_HASH_MISMATCH
            || reason == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_TOO_SHORT || reason == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_PAUSED) {
            broke = whyStopped(reason);
            cancel(FAILED);
            return;
        }
        end(FAILED, whyStopped(reason));
    }
    void finished() {
        WIN32_FILE_ATTRIBUTE_DATA d;
        std::string why;
        if (!GetFileAttributesExW(sys::longPath(part).c_str(), GetFileExInfoStandard, &d) || d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) why = "the file is gone";
        // The size a server says may be that of the packed file; WebView2 has checked that all of it came.
        else if (replace ? sys::moveOver(part, place) : MoveFileExW(sys::longPath(part).c_str(), sys::longPath(place).c_str(), MOVEFILE_WRITE_THROUGH)) bytes = uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow;
        else why = sys::failureNow().words;
        end(why.empty() ? FINISHED : FAILED, why);
    }
    void end(What how, const std::string &why = {}) {
        const auto keep = shared_from_this();
        if (std::exchange(over, true)) return;
        late.stop();
        if (waits()) {
            if (args) args->put_Cancel(TRUE);
            args = nullptr;
            std::exchange(deferral, nullptr)->Complete();
        }
        if (!folder.empty()) {
            const std::wstring in = sys::longPath(folder);
            WIN32_FIND_DATAW f;
            if (const HANDLE h = FindFirstFileW((in + L"\\*").c_str(), &f); h != INVALID_HANDLE_VALUE) {
                do if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((in + L"\\" + f.cFileName).c_str()); while (FindNextFileW(h, &f));
                FindClose(h);
            }
            RemoveDirectoryW(in.c_str());
            // The folder that was made for it alone.
            if (how != FINISHED && !ask) RemoveDirectoryW(sys::longPath(sys::folderOf(place)).c_str());
        }
        tell(how, how == FAILED && why.empty() ? broke : why);
        all->erase(id);
        std::erase(kept(), keep);
        operation = nullptr;
        post([p = std::move(page)] {});
    }
    void tell(What what, const std::string &why = {}) {
        Bytes b;
        for (const std::string *s : {&id, &url, &name, &path, &mime}) b.str(*s);
        sys::put64(b, bytes);
        b.str(why);
        media::tell(owner, ON_WEB_DOWNLOAD, float(what), std::move(b.b));
    }

    Com<ICoreWebView2DownloadStartingEventArgs> args; // while it is offered
    Com<ICoreWebView2Deferral> deferral;
    Com<ICoreWebView2DownloadOperation> operation;
    std::string url, name, path, mime, broke;
    uint64_t bytes = 0;
    std::wstring place, folder, part;
    bool replace = false, over = false;
    What leaves = STARTED; // why it is being cancelled
    sys::Later late;
};

}
}
