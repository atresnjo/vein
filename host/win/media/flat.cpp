// The C++ side of blood.h.
#include "blood.h"
#include "../access/access.h"
#include "../overlay/menu.h"
#include "../overlay/words.h"
#include "../system/http.h"
#include <xaudio2.h>

namespace vein {
namespace {
struct Got { std::shared_ptr<sys::Fetch> web; void (*end)(int32_t, plain::Reader, IUnknown *); Com<IUnknown> data; };
std::map<uint64_t, Got> &gets() { static auto &all = *new std::map<uint64_t, Got>; return all; }

void ended(uint64_t id, int32_t status, const std::string &body) {
    const auto at = gets().find(id);
    if (at == gets().end()) return;
    const Got g = std::move(at->second); // `body` may be its own
    gets().erase(at);
    const auto *from = reinterpret_cast<const uint8_t *>(body.data());
    g.end(status, {from, from + body.size()}, g.data.Get());
}
}

extern "C" plain::Reader VeinMediaRead(const char *path, uint64_t n, bool *there) {
    auto bytes = sys::readFile(wide({path, n}));
    *there = bytes.has_value();
    return lend(bytes ? std::move(*bytes) : std::string());
}
extern "C" bool VeinMediaWrite(const char *path, uint64_t n, const uint8_t *bytes, uint64_t size) {
    return sys::writeFile(wide({path, n}), {reinterpret_cast<const char *>(bytes), size});
}
extern "C" void VeinMediaDisk(void (*f)(uint64_t), uint64_t data) { sys::disk().run([=] { f(data); }); }

extern "C" uint64_t VeinMediaFetch(const char *address, uint64_t n, const char *accept, uint64_t size, void (*end)(int32_t, plain::Reader, IUnknown *), IUnknown *data) {
    static uint64_t last = 0;
    const uint64_t id = ++last;
    gets()[id] = {nullptr, end, data};
    const auto to = sys::address({address, n});
    sys::Failure why{sys::FAILED, "no address of the web"};
    if (to) {
        sys::Ask a;
        a.to = *to;
        a.headers = {{"Accept", std::string(accept, size)}};
        a.whole = true;
        sys::Fetch::Ear ear;
        ear.end = [id](const sys::Failure *f) {
            const auto at = gets().find(id);
            if (at == gets().end()) return;
            if (f) ended(id, -1, f->words); else ended(id, int32_t(at->second.web->answer().status), at->second.web->body());
        };
        if (auto web = sys::fetch(std::move(a), std::move(ear), why)) { gets()[id].web = std::move(web); return id; }
    }
    post([id, words = why.words] { ended(id, -1, words); });
    return id;
}
extern "C" void VeinMediaDrop(uint64_t id) {
    const auto at = gets().find(id);
    if (at == gets().end()) return;
    const Got g = std::move(at->second);
    gets().erase(at);
    if (g.web) g.web->drop();
}
extern "C" uint64_t VeinMediaVoice(IUnknown *engine, uint64_t format, uint64_t told, int32_t *hr) {
    IXAudio2SourceVoice *voice = nullptr;
    *hr = static_cast<IXAudio2 *>(engine)->CreateSourceVoice(&voice, reinterpret_cast<const WAVEFORMATEX *>(format), 0, 2.0f, reinterpret_cast<IXAudio2VoiceCallback *>(told));
    return reinterpret_cast<uint64_t>(voice);
}

extern "C" bool VeinMenuIsOpen() { return menu::isOpen(); }
extern "C" plain::Reader VeinNameOf(Node *n) { return lend(access::nameOf(n)); }
// As host/win/media/use/video_screen.blood has them.
static_assert(words::FullScreen == 29 && words::Close == 30);
extern "C" plain::Reader VeinMediaRealPath(const char *path, uint64_t n) { return lend(narrow(sys::realPath(wide({path, n})))); }
extern "C" bool VeinMediaMoveOver(const char *from, uint64_t n, const char *to, uint64_t size) { return sys::moveOver(wide({from, n}), wide({to, size})); }
extern "C" IDataObject *VeinMediaCarried(board::Held *what) {
    board::Clip all;
    all.files = what->files();
    all.text = what->text().value_or("");
    all.html = what->html().value_or("");
    Com<IDataObject> to;
    if (FAILED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&to)))) return nullptr;
    for (const auto &[format, bytes] : board::written(all)) {
        FORMATETC f{CLIPFORMAT(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM m{};
        m.tymed = TYMED_HGLOBAL;
        m.hGlobal = board::memory(bytes);
        if (m.hGlobal && FAILED(to->SetData(&f, &m, TRUE))) GlobalFree(m.hGlobal);
    }
    return to.Detach();
}
}
