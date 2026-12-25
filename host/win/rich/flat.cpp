// The C++ side of blood.h. Each goes when the part it calls is Blood.
#include "blood.h"
#include "../access/access.h"
#include "../overlay/words.h"
#include "../picture/picture.h"
#include "../system/system.h"
#include "../text/layout.h"
#include "../text/select.h"
#include "../text/spell.h"

using namespace vein;

// ---- The editor's node

namespace {
static_assert(words::PastePlain == 24); // node_hands.blood has it for `VeinOwnWord`
static_assert(uint32_t(text::Act::Undo) == 0 && uint32_t(text::Act::Redo) == 1 && uint32_t(text::Act::Cut) == 2 && uint32_t(text::Act::Copy) == 3 &&
              uint32_t(text::Act::Paste) == 4 && uint32_t(text::Act::Delete) == 5 && uint32_t(text::Act::SelectAll) == 6);

/// Who makes the picture of a clipboard or a drop into a file, for a state to hold.
struct Pictured final : IUnknown {
    explicit Pictured(std::function<std::optional<board::Picture>()> m) : make(std::move(m)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) ? this : nullptr;
        if (*o) AddRef();
        return *o ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&held)); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&held); if (!n) delete this; return ULONG(n); }
    const std::function<std::optional<board::Picture>()> make;
    LONG held = 1;
};
std::string_view view(const char *s, uint64_t n) { return {s, size_t(n)}; }
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

void VeinRichType(access::Type *t, const RichType *how, const char *families, uint64_t familiesLength, const char *link, uint64_t linkLength) {
    t->family = text::family(view(families, familiesLength), how->mono, how->size).first;
    t->size = how->size; t->weight = how->weight; t->heading = how->heading;
    t->italic = how->italic; t->underlined = how->underlined; t->struck = how->struck; t->bullet = how->bullet; t->misspelled = how->misspelled;
    t->fg = how->fg; t->bg = how->bg;
    t->link = view(link, linkLength);
}
void VeinSaysChanged(Node *n) { access::changed(n); }
void VeinShowLink(Node *n, const char *link, uint64_t length) { text::showLink(n, std::string(view(link, length))); }

void VeinSpell(const wchar_t *text, uint64_t units, void (*found)(IUnknown *, const wchar_t *, uint64_t, plain::Reader), IUnknown *data) {
    const std::wstring words(text, size_t(units));
    text::spell(words, [found, words, data = Com<IUnknown>(data)](const std::vector<std::pair<uint32_t, uint32_t>> &all) {
        Bytes b;
        b.u32(uint32_t(all.size()));
        for (const auto &[at, length] : all) { b.u32(at); b.u32(length); }
        found(data.Get(), words.data(), words.size(), lend(std::move(b.b)));
    });
}
plain::Reader VeinCorrections(const wchar_t *word, uint64_t units) {
    std::vector<std::string> all;
    for (const std::wstring &one : text::corrections({word, size_t(units)})) all.push_back(narrow(one));
    return lend(all);
}
void VeinLearn(const wchar_t *word, uint64_t units) { text::learn({word, size_t(units)}); }

uint32_t VeinCodePage(uint32_t charset) {
    CHARSETINFO info{};
    return TranslateCharsetInfo(reinterpret_cast<DWORD *>(size_t(charset)), &info, TCI_SRCCHARSET) ? info.ciACP : 0;
}
void VeinRichCopy(uint32_t request, const char *text, uint64_t length, const char *html, uint64_t htmlLength, const char *kind, uint64_t kindLength,
                  const char *own, uint64_t ownLength) {
    board::Clip c;
    c.text = view(text, length);
    c.html = view(html, htmlLength);
    c.data.emplace_back(view(kind, kindLength), view(own, ownLength));
    const bool ok = board::copy(c);
    const auto why = sys::failureNow();
    if (!ok) log("could not copy: %s", why.words.c_str());
    if (!request) return;
    if (ok) reply(request, sys::DONE); else sys::answer(request, why);
}
bool VeinBoardHas(const char *kind, uint64_t length) { return IsClipboardFormatAvailable(board::formatOf(view(kind, length))); }
bool VeinHeldHasPicture(board::Held *what) { return what->hasPicture(); }
IUnknown *VeinHeldPicture(board::Held *what) { auto make = what->picture(); return make ? new Pictured(std::move(make)) : nullptr; }
void VeinKeepPicture(IUnknown *picture, const char *name, uint64_t length, void (*then)(IUnknown *, plain::Reader), IUnknown *data) {
    // A large one takes a while.
    sys::aside([made = Com<Pictured>(static_cast<Pictured *>(picture)), name = wide(view(name, length)), then, data = Com<IUnknown>(data)]() mutable {
        std::string path;
        if (auto p = made->make()) {
            std::string file = std::move(p->bytes);
            if (p->kind != "public.png") { auto pixels = pics::decoded(file); file = pixels ? pics::png(*pixels) : std::string(); }
            wchar_t temp[MAX_PATH + 1];
            // In a folder of its own, so that the file has a name to show.
            if (!file.empty() && GetTempPathW(MAX_PATH + 1, temp)) {
                const std::wstring folder = sys::under(temp, sys::uniqueName()), to = sys::under(folder, name);
                if (sys::makeFolder(folder) && sys::writeFile(to, file)) path = narrow(to); else log("a pasted picture could not be written: %lu", GetLastError());
            }
        }
        // The state is let go of on the main thread, where it was made.
        post([then, path, data = std::move(data)] { then(data.Get(), lend(path)); });
    });
}
}
#pragma clang diagnostic pop
