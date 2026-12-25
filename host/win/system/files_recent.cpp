// The documents opened last: kept in a file of the app's, since Windows remembers only those of file types that are
// registered for the app, and told to Windows for its jump list.
#include "system.h"
#include <shobjidl.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace vein::sys {

static const size_t MOST = 10;
static std::wstring keptAt() { return under(dataFolder(), L"recents.txt"); }
static std::vector<std::string> &recent() {
    static auto &all = *[] {
        auto *all = new std::vector<std::string>;
        std::string text = readFile(keptAt()).value_or("");
        for (size_t at = 0; at < text.size();) {
            size_t end = std::min(text.find('\n', at), text.size());
            if (end > at) all->push_back(text.substr(at, end - at));
            at = end + 1;
        }
        return all;
    }();
    return all;
}
static void keep() {
    std::string text;
    for (auto &one : recent()) text += one + "\n";
    disk().run([text] { makeFolder(dataFolder()); if (!writeFile(keptAt(), text)) log("could not keep the recent files: %s", failureNow().words.c_str()); });
}

const std::vector<std::string> &recentFiles() { return recent(); }
void forgetRecentFiles() {
    recent().clear();
    keep();
    if (scripted()) return;
    disk().run([] {
        Com<IApplicationDestinations> all;
        if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationDestinations, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all))) && SUCCEEDED(all->SetAppID(wide(app().id).c_str()))) all->RemoveAllDestinations();
    });
}

VEIN_LOAD {
    onCall("recents note", [](uint32_t, Reader r) {
        std::wstring path = fileOf(r.str());
        if (path.empty()) return;
        auto &all = recent();
        all.erase(std::remove_if(all.begin(), all.end(), [&](const std::string &one) { return !_wcsicmp(wide(one).c_str(), path.c_str()); }), all.end());
        all.insert(all.begin(), narrow(path));
        if (all.size() > MOST) all.resize(MOST);
        keep();
        if (scripted()) return;
        disk().run([path] {
            Com<IShellItem> item;
            std::wstring id = wide(app().id);
            if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)))) return;
            SHARDAPPIDINFO of{item.Get(), id.c_str()};
            SHAddToRecentDocs(SHARD_APPIDINFO, &of);
        });
    });
    onCall("recents clear", [](uint32_t, Reader) { forgetRecentFiles(); });
    onCall("recents get", [](uint32_t request, Reader) {
        // Looking for them may wait for a drive or a server.
        disk().run([request, all = recent()] {
            std::vector<std::string> there;
            for (auto &one : all) if (GetFileAttributesW(longPath(wide(one)).c_str()) != INVALID_FILE_ATTRIBUTES) there.push_back(one);
            answer(request, DONE, list(there).b);
        });
    });
}
}
