// Adapted from other work and changed; see THIRD_PARTY.md.
//
// The share sheet. Windows does not always say how one ended, so what it says is taken when it comes, and else the share is
// over once the user is back in the window.
#include "dialogs.h"
#include <shobjidl_core.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#pragma comment(lib, "windowsapp.lib")

namespace vein::sys {
namespace {

namespace give = winrt::Windows::ApplicationModel::DataTransfer;
using winrt::Windows::Storage::IStorageItem;

static const uint32_t LOOK = 250;    // milliseconds from one look at the windows to the next
static const uint32_t ASKED = 12;    // looks until the sheet has to have asked what is shared
static const uint32_t BACK = 4;      // looks back in the window after the user left it
static const uint32_t STAYED = 8;    // looks when the user never left it
static const uint32_t MOST = 2400;   // ten minutes away

class ShareSheet : public std::enable_shared_from_this<ShareSheet> {
public:
    ShareSheet(Sharing what, std::function<void(int32_t, const std::string &)> end) : what(std::move(what)), tell(std::move(end)) {}

    void open(HWND over, std::vector<IStorageItem> items) {
        if (over_) return;
        window = over && IsWindowVisible(over) ? over : owner();
        if (!window) { end(FAILED, "no window to share from"); return; }
        try {
            auto interop = winrt::get_activation_factory<give::DataTransferManager, IDataTransferManagerInterop>();
            winrt::check_hresult(interop->GetForWindow(window, winrt::guid_of<give::DataTransferManager>(), winrt::put_abi(manager)));
            onAsked = manager.DataRequested([me = weak_from_this(), items = std::move(items)](auto &&, give::DataRequestedEventArgs const &e) { if (auto s = me.lock()) s->fill(e.Request(), items); });
            onChosen = manager.TargetApplicationChosen([me = weak_from_this()](auto &&, give::TargetApplicationChosenEventArgs const &e) {
                post([me, name = winrt::to_string(e.ApplicationName())] { if (auto s = me.lock(); s && !name.empty()) s->with = name; });
            });
            timer = every(LOOK, [me = weak_from_this()] { if (auto s = me.lock()) s->look(); });
            winrt::check_hresult(interop->ShowShareUIForWindow(window));
        } catch (winrt::hresult_error const &e) { end(failure(DWORD(int32_t(e.code()))).outcome == UNSUPPORTED ? UNSUPPORTED : FAILED, winrt::to_string(e.message())); }
    }
    /// Once; what comes later is nothing.
    void end(int32_t status, const std::string &words) {
        if (std::exchange(over_, true)) return;
        cancel(timer);
        tell(status, words);
        // The system may still be calling its handlers.
        post([me = shared_from_this()] { me->letGo(); });
    }

private:
    Sharing what;
    std::function<void(int32_t, const std::string &)> tell;
    HWND window = nullptr;
    bool over_ = false, asked = false, left = false, destroyed = false;
    std::string with; // the app that was chosen
    uint32_t looks = 0, back = 0;
    Timer timer = 0;
    give::DataTransferManager manager{nullptr};
    give::DataPackage package{nullptr};
    winrt::event_token onAsked{}, onChosen{}, onDone{}, onCancelled{}, onDestroyed{};

    void letGo() {
        try {
            if (manager) { if (onAsked) manager.DataRequested(onAsked); if (onChosen) manager.TargetApplicationChosen(onChosen); }
            if (package) { if (onDone) package.ShareCompleted(onDone); if (onCancelled) package.ShareCanceled(onCancelled); if (onDestroyed) package.Destroyed(onDestroyed); }
        } catch (winrt::hresult_error const &) {}
        manager = nullptr;
        package = nullptr;
    }
    std::wstring title() const {
        // The sheet does not open without one.
        if (what.title.find_first_not_of(" \t\r\n") != std::string::npos) return wide(what.title);
        std::wstring s(size_t(GetWindowTextLengthW(window)) + 1, 0);
        s.resize(size_t(GetWindowTextW(window, s.data(), int(s.size()))));
        return s.empty() ? wide(app().name) : s;
    }
    void fill(give::DataRequest const &request, std::vector<IStorageItem> const &items) {
        try {
            give::DataPackage d = request.Data();
            d.Properties().Title(title());
            std::string text = what.text;
            if (!what.link.empty()) try {
                winrt::Windows::Foundation::Uri link(wide(what.link));
                if (link.SchemeName() == L"http" || link.SchemeName() == L"https") d.SetWebLink(link); else d.SetApplicationLink(link);
            } catch (winrt::hresult_error const &) { text += (text.empty() ? "" : "\n") + what.link; }
            if (!text.empty()) d.SetText(wide(text));
            if (!items.empty()) d.SetStorageItems(winrt::single_threaded_vector(std::vector<IStorageItem>(items)), true);
            // These come on threads of the system's.
            auto later = [me = weak_from_this()](auto fn) { post([me, fn] { if (auto s = me.lock()) fn(*s); }); };
            onDone = d.ShareCompleted([later](auto &&, give::ShareCompletedEventArgs const &e) {
                std::string id;
                try { if (auto target = e.ShareTarget()) id = winrt::to_string(target.AppUserModelId()); } catch (winrt::hresult_error const &) {}
                later([id](ShareSheet &s) { s.end(DONE, s.with.empty() ? id : s.with); });
            });
            onCancelled = d.ShareCanceled([later](auto &&, auto &&) { later([](ShareSheet &s) { s.end(CANCELLED, {}); }); });
            onDestroyed = d.Destroyed([later](auto &&, auto &&) { later([](ShareSheet &s) { s.destroyed = true; }); });
            package = d;
            asked = true;
        } catch (winrt::hresult_error const &e) {
            request.FailWithDisplayText(e.message());
            post([me = weak_from_this(), words = winrt::to_string(e.message())] { if (auto s = me.lock()) s->end(FAILED, words); });
        }
    }
    void settle() { end(with.empty() ? CANCELLED : DONE, with); }
    void look() {
        // Set after the last look, so that a word on how it ended had its time to come first.
        if (destroyed || !IsWindow(window)) { settle(); return; }
        looks++;
        if (!asked && looks >= ASKED) { end(FAILED, "the share sheet did not open"); return; }
        if (GetForegroundWindow() == window) {
            back++;
            if (left ? back >= BACK : asked && looks >= STAYED) { settle(); return; }
        } else { left = true; back = 0; }
        if (looks >= MOST) settle();
    }
};
/// The one that is open.
std::shared_ptr<ShareSheet> sharing;
}

void share(HWND over, Sharing what, std::function<void(int32_t, const std::string &)> end) {
    if (auto before = std::exchange(sharing, nullptr)) before->end(CANCELLED, {});
    if (what.text.empty() && what.link.empty() && what.files.empty()) { end(FAILED, "nothing to share"); return; }
    if (scripted()) { end(CANCELLED, {}); return; }
    auto files = what.files;
    auto sheet = std::make_shared<ShareSheet>(std::move(what), [end = std::move(end)](int32_t status, const std::string &words) { sharing = nullptr; end(status, words); });
    sharing = sheet;
    if (files.empty()) { post([sheet, over] { sheet->open(over, {}); }); return; }
    // Finding files waits for the system, which a thread with windows may not.
    aside([sheet, over, files] {
        std::vector<IStorageItem> items;
        std::string wrong;
        try {
            for (auto &f : files) {
                if (isFolder(f)) items.push_back(winrt::Windows::Storage::StorageFolder::GetFolderFromPathAsync(f).get());
                else items.push_back(winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(f).get());
            }
        } catch (winrt::hresult_error const &e) { wrong = winrt::to_string(e.message()); if (wrong.empty()) wrong = "a file could not be shared"; }
        post([sheet, over, items = std::move(items), wrong] { if (wrong.empty()) sheet->open(over, items); else sheet->end(FAILED, wrong); });
    });
}
}
