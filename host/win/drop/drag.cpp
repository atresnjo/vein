// `View.drag_files`, and what parts carry: things dragged out of the app's windows.
#include "drag.h"
#include "../picture/picture.h"
#include "../system/system.h"
#include <cmath>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "uuid.lib")

namespace vein::drag {

/// Facet 230: the files of a node.
struct Offers : Extra { std::vector<std::string> paths; };

// ---- What it carries

static bool give(IDataObject *d, UINT format, std::string_view bytes) {
    FORMATETC f{CLIPFORMAT(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    m.tymed = TYMED_HGLOBAL;
    m.hGlobal = board::memory(bytes);
    if (!m.hGlobal) return false;
    if (SUCCEEDED(d->SetData(&f, &m, TRUE))) return true;
    ReleaseStgMedium(&m);
    return false;
}
static Com<IDataObject> dataOf(const board::Clip &c) {
    // The shell's own, which keeps the picture that is carried too, and with files all the shell knows of them.
    Com<IDataObject> d;
    std::vector<PCUITEMID_CHILD> ids; // whole ones, which count from the desktop
    for (auto &f : c.files) {
        PIDLIST_ABSOLUTE id = nullptr;
        if (SUCCEEDED(SHParseDisplayName(f.c_str(), nullptr, &id, 0, nullptr))) ids.push_back(reinterpret_cast<PCUITEMID_CHILD>(id));
    }
    if (!ids.empty()) SHCreateDataObject(nullptr, UINT(ids.size()), ids.data(), nullptr, IID_PPV_ARGS(&d));
    for (auto id : ids) CoTaskMemFree(const_cast<ITEMIDLIST *>(static_cast<const ITEMIDLIST *>(id)));
    if (!d && FAILED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&d)))) return nullptr;
    // How files are dropped is for the user to say, so no wish is sent along.
    static const UINT wish = RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
    for (auto &[format, bytes] : board::written(c)) if (format != wish) give(d.Get(), format, bytes);
    return d;
}

static void show(IDataObject *d, const Carry &c, float dots) {
    SHDRAGIMAGE i{};
    Com<IDragSourceHelper> helper;
    const auto p = c.image ? pics::drawn(c.image.Get(), c.size, dots) : nullptr;
    if (!p || !(i.hbmpDragImage = pics::bitmapOf(*p))) return;
    i.sizeDragImage = {LONG(p->w), LONG(p->h)};
    i.ptOffset = {LONG(std::lround(c.hold.x * dots)), LONG(std::lround(c.hold.y * dots))};
    i.crColorKey = CLR_NONE;
    if (FAILED(CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper))) || FAILED(helper->InitializeFromBitmap(&i, d))) DeleteObject(i.hbmpDragImage);
}

// ---- The drag

static Ref source;
static bool under_way;
const Node *carrying() { return under_way ? source.get() : nullptr; }

/// What the target did. One that moves files itself says so beside, for else who carried them would delete them.
static uint32_t outcome(IDataObject *d, DWORD effect) {
    static const UINT said = RegisterClipboardFormatW(CFSTR_LOGICALPERFORMEDDROPEFFECT);
    FORMATETC f{CLIPFORMAT(said), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM m{};
    if (SUCCEEDED(d->GetData(&f, &m))) {
        auto b = m.tymed == TYMED_HGLOBAL ? board::bytesOf(m.hGlobal) : std::nullopt;
        ReleaseStgMedium(&m);
        DWORD own = 0;
        if (b && b->size() >= sizeof own) memcpy(&own, b->data(), sizeof own);
        if (own) effect = own;
    }
    return effect & MOVE ? MOVE : effect & COPY ? COPY : effect & LINK;
}
static uint32_t run(Node &n, const Carry &c) {
    Window *w = n.window();
    // Let go before it began.
    if (!w || under_way || !(GetKeyState(VK_LBUTTON) & 0x8000)) return NONE;
    auto d = dataOf(c.what);
    if (!d) return NONE;
    show(d.Get(), c, w->scale());
    const HWND h = w->hwnd();
    source = Ref(&n);
    under_way = true;
    DWORD effect = DROPEFFECT_NONE;
    const HRESULT hr = SHDoDragDrop(h, d.Get(), nullptr, c.allowed, &effect);
    under_way = false;
    source = {};
    // It ended wherever it did: what the pointer was over before hears that it went.
    TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
    if (IsWindow(h)) TrackMouseEvent(&t);
    if (FAILED(hr)) log("could not drag: 0x%08lx", hr);
    return hr == DRAGDROP_S_DROP ? outcome(d.Get(), effect) : uint32_t(NONE);
}
static void begin(Ref from, Carry c) {
    post([from, c = std::move(c)] {
        Node *n = from.get();
        const uint32_t did = n ? run(*n, c) : uint32_t(NONE);
        if (c.done) c.done(did);
    });
}

// Windows drags with the mouse alone: it does not begin one from a finger's messages. So the mouse goes where the finger is,
// presses there, and the drag begins with that press; it follows the finger and lets go with it.
static const ULONG_PTR OURS = 0x5645494E;
static struct {
    Window *window = nullptr;      // a finger is down in it
    POINT at{};
    bool presses = false;          // the mouse is held down for it
    std::optional<std::pair<Ref, Carry>> waits;
    Timer late = 0;
} hand;
bool standsIn() { return ULONG_PTR(GetMessageExtraInfo()) == OURS; }
static void button(bool down) {
    INPUT i{};
    i.type = INPUT_MOUSE;
    // The buttons are those of the device, before the user's choice to swap them.
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON);
    i.mi.dwFlags = down ? (swapped ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN) : swapped ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    i.mi.dwExtraInfo = OURS;
    SendInput(1, &i, sizeof i);
    hand.presses = down;
}
static void missed() {
    cancel(hand.late);
    hand.late = 0;
    if (hand.presses) button(false);
    if (auto c = std::exchange(hand.waits, std::nullopt); c && c->second.done) c->second.done(NONE);
}
void finger(Window &w, Point p, bool down, bool lost) {
    hand.window = down ? &w : nullptr;
    hand.at = w.screen(p);
    if (!hand.presses) return;
    SetCursorPos(hand.at.x, hand.at.y);
    if (lost && under_way) {
        INPUT keys[2]{};
        for (INPUT &k : keys) { k.type = INPUT_KEYBOARD; k.ki.wVk = VK_ESCAPE; }
        keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, keys, sizeof keys[0]);
    }
    if (!down) button(false);
}
void carry(Node *from, Carry c) {
    if (!from) return;
    letGo();
    if (!hand.window || GetKeyState(VK_LBUTTON) & 0x8000) {
        ReleaseCapture(); // which cancels the press
        begin(Ref(from), std::move(c));
        return;
    }
    cancelPress();
    missed();
    hand.waits.emplace(Ref(from), std::move(c));
    SetCursorPos(hand.at.x, hand.at.y);
    button(true);
    // Something kept the press from this window.
    hand.late = after(1000, missed);
}

// ---- Files of views

static struct { Ref node; Point from; Window *window = nullptr; } press;
void letGo() { press = {}; }
void pressed(Window &w, Point p) {
    letGo();
    // What is typed in keeps its own drags.
    Node *n = under(w, p, [](Node &n) { return n.focusable() || n.get<Offers>(); });
    if (n && n->get<Offers>()) { press.node = Ref(n); press.from = p; press.window = &w; }
}
static bool carryFiles(Node *n) {
    const Point from = press.from;
    letGo();
    Offers *o = n->get<Offers>();
    if (!o) return false;
    Carry c;
    c.allowed = COPY | MOVE | LINK;
    for (auto &path : o->paths) {
        std::wstring f = sys::fileOf(path);
        if (!f.empty() && GetFileAttributesW(sys::longPath(f).c_str()) != INVALID_FILE_ATTRIBUTES) c.what.files.push_back(std::move(f));
    }
    if (c.what.files.empty()) { log("no file to drag"); return false; }
    // With one, the view itself is what the pointer carries.
    if (c.what.files.size() == 1) { c.image = picture(*n); c.size = {n->drawn.w, n->drawn.h}; c.hold = n->local(from); }
    c.done = [r = Ref(n)](uint32_t did) { if (Node *n = r.get()) emit(n->slot, 3300, did == NONE ? 0.f : did == MOVE ? 2.f : 1.f); };
    carry(n, std::move(c));
    return true;
}
bool stepped(Window &w, Point p) {
    Node *n = press.window == &w ? press.node.get() : nullptr;
    return n && std::hypot(p.x - press.from.x, p.y - press.from.y) > 4 && carryFiles(n);
}
bool lifted(Window &w, Point p) {
    pressed(w, p);
    Node *n = press.node.get();
    return n && carryFiles(n);
}

VEIN_LOAD {
    hooks().message = [](Window &, UINT msg, WPARAM, LPARAM, LRESULT &result) {
        if ((msg != WM_LBUTTONDOWN && msg != WM_LBUTTONUP) || !standsIn()) return false;
        result = 0;
        if (auto c = msg == WM_LBUTTONDOWN ? std::exchange(hand.waits, std::nullopt) : std::nullopt) {
            cancel(hand.late);
            hand.late = 0;
            begin(c->first, std::move(c->second));
        }
        return true;
    };
    onFacet(230, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        n->carries = r.has();
        if (!r.has()) { n->drop<Offers>(); return; }
        n->ensure<Offers>().paths = sys::takeList(r);
        watch(n);
    });
}
}
