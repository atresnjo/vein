// The C++ side of blood.h.
#include "blood.h"
#include "../motion/motion.h"
#include "menu.h"
#include "words.h"
#include "../system/system.h"
#include "../text/layout.h"
#include <algorithm>
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

using namespace vein;

namespace {
/// A line of a menu, that Blood holds.
struct Line final : IUnknown {
    text::Page page;
    ULONG count = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) ? this : nullptr;
        if (!*o) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
};
}

namespace vein {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {

IUnknown *VeinOverLine(const char *s, uint64_t n, float size, uint32_t weight, float width, int mark, plain::Size *takes) {
    text::Words w;
    w.text = wide({s, n});
    std::replace(w.text.begin(), w.text.end(), L'\n', L' ');
    w.size = size;
    w.weight = weight;
    w.lines = 1;
    if (mark >= 0) { text::Span under; under.at = uint32_t(mark); under.length = 1; under.under = 1; w.spans.push_back(under); }
    auto *line = new Line;
    line->page = text::set(w, width, -1);
    *takes = plain::of(line->page.used());
    return line;
}
void VeinOverLineDraw(IUnknown *line, Draw *d, plain::Point at, uint32_t argb) { static_cast<Line *>(line)->page.draw(*d, at, {argb, argb}); }
void VeinOverAbout(HWND over, const char *s, uint64_t n, const char *app, uint64_t appLength, const char *v, uint64_t vLength) {
    const std::wstring title = wide({s, n}), name = wide({app, appLength}), version = wide({v, vLength});
    TASKDIALOGCONFIG c{sizeof c};
    c.hwndParent = over;
    c.hInstance = GetModuleHandleW(nullptr);
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | (rightToLeft() ? TDF_RTL_LAYOUT : 0);
    c.dwCommonButtons = TDCBF_CLOSE_BUTTON;
    c.pszWindowTitle = title.c_str();
    c.pszMainIcon = MAKEINTRESOURCEW(1);
    c.pszMainInstruction = name.c_str();
    c.pszContent = version.c_str();
    TaskDialogIndirect(&c, nullptr, nullptr, nullptr);
}
plain::Reader VeinOverRecentFiles() { return lend(sys::recentFiles()); }
void VeinOverOpened(const char *path, uint64_t n) { sys::mail("opened", sys::list({std::string(path, n)}).b); }
void VeinOverForgetRecentFiles() { sys::forgetRecentFiles(); }

// ---- Overlays and sheets

void VeinOverPutBelow(Node *n, Node *above) {
    if (!n->parent || n->parent != above->parent) return;
    auto &all = n->parent->children;
    all.erase(std::remove(all.begin(), all.end(), n), all.end());
    all.insert(std::find(all.begin(), all.end(), above), n);
}
bool VeinOverLeaves(Node *n) { return motion::leaveWithin(*n, [n] { release(*n); }); }
double VeinOverExitLeft(Node *n) { return motion::exitLeft(*n); }
void VeinOverOnBackdrop(void (*f)(Node *, float)) { motion::onBackdrop([f](Node &n, float share) { f(&n, share); }); }

}
#pragma clang diagnostic pop
}

// ---- menu.h over menu.blood

namespace vein {
extern "C" {
void VeinMenuOpen(plain::Reader items, Window *over, const RECT *anchor, uint32_t side, int on, uint32_t flags, float width, MenuCalls *who);
void VeinMenuChange(plain::Reader items);
void VeinMenuClose();
bool VeinMenuIsOpen();
void VeinMenuAnchorOf(const Node *n, RECT *out);
/// The entries that desktop/menu.blood wrote as items; and what choosing one of them does that is not the app's to hear.
void VeinMenuRead(plain::Reader entries, OutText *items);
void VeinMenuRun(uint32_t kind, uint32_t a, uint32_t b, uint32_t c);
bool VeinMenuBarShows();
void VeinMenuAltUsed();
}
}

namespace vein::menu {
namespace {
/// The functions of a menu's items, by number from 1, and what waits for its end. Blood holds it until then.
struct Runs final : MenuCalls {
    static Runs *open; // the one that `change` is for
    std::vector<std::function<void()>> all;
    std::function<void()> end;
    ULONG count = 1;
    ~Runs() { if (open == this) open = nullptr; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override {
        *o = iid == __uuidof(IUnknown) || iid == __uuidof(MenuCalls) ? this : nullptr;
        if (!*o) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --count; if (!left) delete this; return left; }
    void STDMETHODCALLTYPE chose(uint32_t n) override { if (n && n <= all.size()) if (auto run = std::move(all[n - 1])) run(); }
    void STDMETHODCALLTYPE closed() override { if (open == this) open = nullptr; if (auto f = std::exchange(end, nullptr)) f(); }
};
Runs *Runs::open = nullptr;

enum { R_NOTHING, R_CALL, R_CHOSEN };
void write(Bytes &b, std::vector<Item> &items, Runs &runs) {
    b.u32(uint32_t(items.size()));
    for (Item &i : items) {
        b.u32(i.kind);
        b.u32(i.mark);
        b.u32(uint32_t(i.off) | uint32_t(i.danger) << 1 | uint32_t(i.opens) << 2 | uint32_t(i.windows) << 3);
        b.str(i.title);
        b.str(i.symbol);
        b.str(i.chord);
        const bool does = bool(i.run);
        if (does) runs.all.push_back(std::move(i.run));
        b.u32(does ? R_CALL : R_NOTHING);
        b.u32(uint32_t(runs.all.size()));
        b.u32(0);
        b.u32(0);
        write(b, i.items, runs);
    }
}
std::vector<Item> items(Reader &r, const std::function<void(int n)> &chosen) {
    std::vector<Item> all;
    for (uint32_t left = r.u32(); left-- && r.at < r.end;) {
        Item i;
        i.kind = r.u32();
        i.mark = r.u32();
        const uint32_t flags = r.u32();
        i.off = flags & 1;
        i.danger = flags & 2;
        i.opens = flags & 4;
        i.windows = flags & 8;
        i.title = r.str();
        i.symbol = r.str();
        i.chord = r.str();
        const uint32_t kind = r.u32(), a = r.u32(), b = r.u32(), c = r.u32();
        if (kind == R_CHOSEN) i.run = [chosen, a] { if (chosen) chosen(int(a)); };
        else if (kind != R_NOTHING) i.run = [=] { VeinMenuRun(kind, a, b, c); };
        i.items = items(r, chosen);
        all.push_back(std::move(i));
    }
    return all;
}
plain::Reader reader(const Bytes &b) { return {reinterpret_cast<const uint8_t *>(b.b.data()), reinterpret_cast<const uint8_t *>(b.b.data() + b.b.size())}; }
}

Item item(std::string_view title, std::string_view chord, std::function<void()> run) {
    if (title == "-") return line();
    Item i;
    const size_t cut = title.find('|');
    if (cut != title.npos) i.symbol = title.substr(0, cut);
    i.title = title.substr(cut == title.npos ? 0 : cut + 1);
    i.chord = chord;
    i.run = std::move(run);
    return i;
}
void tidy(std::vector<Item> &items) {
    std::vector<Item> kept;
    for (Item &i : items) {
        if (i.kind == LINE && (kept.empty() || kept.back().kind == LINE)) continue;
        // A header with nothing but a line or another header under it.
        if (i.kind != ITEM && !kept.empty() && kept.back().kind == HEADER) kept.pop_back();
        if (i.kind == LINE && (kept.empty() || kept.back().kind == LINE)) continue;
        kept.push_back(std::move(i));
    }
    while (!kept.empty() && kept.back().kind != ITEM) kept.pop_back();
    items = std::move(kept);
}
RECT anchorOf(const Node &n) { RECT r{}; VeinMenuAnchorOf(&n, &r); return r; }
RECT anchorAtPointer() { const POINT p = pointerAt(); return {p.x, p.y, p.x, p.y}; }

void open(std::vector<Item> items, Where at) {
    Com<Runs> runs;
    runs.Attach(new Runs);
    runs->end = std::move(at.closed);
    Bytes b;
    write(b, items, *runs.Get());
    Runs::open = runs.Get();
    VeinMenuOpen(reader(b), at.over, &at.anchor, at.side, at.on, uint32_t(at.end) | uint32_t(at.rtl) << 1 | uint32_t(at.byKey) << 2, at.width, runs.Get());
}
void close() { VeinMenuClose(); }
bool isOpen() { return VeinMenuIsOpen(); }
void change(std::vector<Item> items) {
    if (!Runs::open) return;
    Runs::open->all.clear();
    Bytes b;
    write(b, items, *Runs::open);
    VeinMenuChange(reader(b));
}
bool barShows() { return VeinMenuBarShows(); }
void altUsed() { VeinMenuAltUsed(); }
std::vector<Item> read(Reader &r, const std::function<void(int n)> &chosen) {
    std::string all;
    VeinMenuRead(plain::of(r), out(all));
    r.at = r.end;
    Reader in{reinterpret_cast<const uint8_t *>(all.data()), reinterpret_cast<const uint8_t *>(all.data() + all.size())};
    return items(in, chosen);
}
}

// ---- words.h over words.blood

namespace vein {
extern "C" void VeinWordsOwn(uint32_t word, uint32_t speaks, OutText *s);

namespace words {
const char *own(Own w) {
    struct All { std::string of[COUNT][11]; };
    static const All *const all = [] {
        auto *made = new All;
        for (uint32_t word = 0; word < COUNT; word++) for (uint32_t l = 0; l < 11; l++) VeinWordsOwn(word, l, out(made->of[word][l]));
        return made;
    }();
    const uint32_t l = speaks();
    return w < COUNT ? all->of[w][l < 11 ? l : 0].c_str() : "";
}
}
}
