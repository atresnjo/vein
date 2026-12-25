// A look at files without opening them, as Finder's Quick Look: a window with what Explorer's preview pane shows of a
// file, else its picture, else its icon with a line about it. Space or Escape closes it, the arrow keys go through the files.
#include "dialogs.h"
#include <dwmapi.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <wrl/implements.h>
#include <atomic>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

namespace vein::sys {
namespace {

using Files = std::vector<std::wstring>;
/// Sent to the window: other files to show (a `Shown *`), and a key that the preview had but did not want.
enum { OTHERS = WM_APP + 1, PASSED };
struct Shown { Files files; size_t at; };

/// What a preview asks of the window around it: which keys are the window's.
class Frame final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IPreviewHandlerFrame> {
public:
    explicit Frame(HWND window) : window(window) {
        ACCEL all[] = {{FVIRTKEY, VK_ESCAPE, 1}, {FVIRTKEY, VK_SPACE, 2}, {FVIRTKEY, VK_LEFT, 3}, {FVIRTKEY, VK_RIGHT, 4}};
        keys = CreateAcceleratorTableW(all, count = UINT(std::size(all)));
    }
    ~Frame() { if (keys) DestroyAcceleratorTable(keys); }
    STDMETHODIMP GetWindowContext(PREVIEWHANDLERFRAMEINFO *i) override { i->haccel = keys; i->cAccelEntries = count; return S_OK; }
    STDMETHODIMP TranslateAccelerator(MSG *m) override {
        if (m->message != WM_KEYDOWN || (m->wParam != VK_ESCAPE && m->wParam != VK_SPACE && m->wParam != VK_LEFT && m->wParam != VK_RIGHT)) return S_FALSE;
        PostMessageW(window, PASSED, m->wParam, 0);
        return S_OK;
    }
private:
    HWND window;
    HACCEL keys = nullptr;
    UINT count = 0;
};

class LookWindow {
public:
    LookWindow(HWND over, bool dark, Shown shown, std::atomic<HWND> &told) : over(over), dark(dark), shown(std::move(shown)), told(told) {}
    void run() {
        static const ATOM kind = [] {
            WNDCLASSEXW c{sizeof c};
            c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"VeinLook";
            c.hCursor = LoadCursorW(nullptr, IDC_ARROW); c.hIcon = LoadIconW(c.hInstance, MAKEINTRESOURCEW(1));
            c.style = CS_HREDRAW | CS_VREDRAW;
            return RegisterClassExW(&c);
        }();
        (void)kind;
        back = CreateSolidBrush(dark ? RGB(32, 32, 32) : RGB(255, 255, 255));
        CreateWindowExW(0, L"VeinLook", L"", (WS_OVERLAPPEDWINDOW & ~WS_MINIMIZEBOX) | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 0, 0, over, nullptr, GetModuleHandleW(nullptr), this);
        if (window) {
            frame = Microsoft::WRL::Make<Frame>(window);
            BOOL on = dark;
            DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &on, sizeof on);
            show(true);
            told = window;
            ShowWindow(window, SW_SHOW);
            SetForegroundWindow(window);
            MSG m;
            while (window && GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
        }
        told = nullptr;
        frame.Reset();
        DeleteObject(back);
    }

private:
    HWND over, window = nullptr;
    bool dark;
    Shown shown;
    std::atomic<HWND> &told;
    HBRUSH back = nullptr;
    Com<Frame> frame;
    Com<IPreviewHandler> preview;
    HBITMAP picture = nullptr;
    SIZE size{};      // of the picture
    bool icon = false;
    std::wstring about;
    uint32_t turn = 0; // the file it shows; a preview that starts lets messages in, and with them another

    void clear() {
        if (preview) {
            preview->Unload();
            if (Com<IObjectWithSite> in; SUCCEEDED(preview.As(&in))) in->SetSite(nullptr);
            preview.Reset();
        }
        if (picture) DeleteObject(std::exchange(picture, nullptr));
        icon = false;
        about.clear();
    }
    RECT inside() const { RECT r; GetClientRect(window, &r); return r; }

    /// What Explorer shows in its preview pane, from a process of its own.
    bool startPreview(const std::wstring &path) {
        wchar_t id[64];
        DWORD n = DWORD(std::size(id));
        CLSID clsid;
        const wchar_t *dot = PathFindExtensionW(path.c_str());
        if (!*dot || FAILED(AssocQueryStringW(ASSOCF_INIT_DEFAULTTOSTAR | ASSOCF_NOTRUNCATE, ASSOCSTR_SHELLEXTENSION, dot, L"{8895b1c6-b41f-4c1c-a562-0d564250836f}", id, &n)) || FAILED(CLSIDFromString(id, &clsid))) return false;
        Com<IPreviewHandler> p;
        if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&p)))) return false;
        HRESULT hr = E_NOINTERFACE;
        if (Com<IInitializeWithStream> by; SUCCEEDED(p.As(&by))) {
            Com<IStream> s;
            if (SUCCEEDED(hr = SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &s))) hr = by->Initialize(s.Get(), STGM_READ);
        }
        if (Com<IInitializeWithItem> by; FAILED(hr) && SUCCEEDED(p.As(&by))) {
            Com<IShellItem> item;
            if (SUCCEEDED(hr = SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)))) hr = by->Initialize(item.Get(), STGM_READ);
        }
        if (Com<IInitializeWithFile> by; FAILED(hr) && SUCCEEDED(p.As(&by))) hr = by->Initialize(path.c_str(), STGM_READ);
        if (FAILED(hr)) return false;
        if (Com<IObjectWithSite> in; SUCCEEDED(p.As(&in))) in->SetSite(frame.Get());
        if (Com<IPreviewHandlerVisuals> looks; SUCCEEDED(p.As(&looks))) {
            looks->SetBackgroundColor(dark ? RGB(32, 32, 32) : RGB(255, 255, 255));
            looks->SetTextColor(dark ? RGB(255, 255, 255) : RGB(0, 0, 0));
        }
        const uint32_t now = turn;
        RECT r = inside();
        if (FAILED(p->SetWindow(window, &r)) || FAILED(p->DoPreview())) {
            if (Com<IObjectWithSite> in; SUCCEEDED(p.As(&in))) in->SetSite(nullptr);
            return false;
        }
        if (!window || now != turn) { p->Unload(); return true; }
        r = inside();
        p->SetRect(&r);
        preview = p;
        return true;
    }
    bool startPicture(const std::wstring &path, SIZE most) {
        Com<IShellItemImageFactory> f;
        if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&f)))) return false;
        if (FAILED(f->GetImage(most, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &picture))) {
            icon = true;
            const int side = MulDiv(128, int(GetDpiForWindow(window)), 96);
            if (FAILED(f->GetImage({side, side}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &picture))) return false;
        }
        BITMAP b;
        GetObjectW(picture, sizeof b, &b);
        size = {b.bmWidth, std::abs(b.bmHeight)};
        return true;
    }
    void show(bool first) {
        clear();
        const uint32_t mine = ++turn;
        const std::wstring path = shown.files[shown.at];
        SHFILEINFOW i{};
        SHGetFileInfoW(path.c_str(), 0, &i, sizeof i, SHGFI_DISPLAYNAME | SHGFI_TYPENAME);
        std::wstring name = *i.szDisplayName ? i.szDisplayName : nameOf(path), title = name;
        if (shown.files.size() > 1) title += L" (" + std::to_wstring(shown.at + 1) + L"/" + std::to_wstring(shown.files.size()) + L")";
        SetWindowTextW(window, title.c_str());

        MONITORINFO m{};
        m.cbSize = sizeof m;
        GetMonitorInfoW(MonitorFromWindow(first && over ? over : window, MONITOR_DEFAULTTONEAREST), &m);
        const RECT &all = m.rcWork;
        const SIZE most{(all.right - all.left) * 7 / 10, (all.bottom - all.top) * 7 / 10};
        if (first) {
            // On its screen first: the scale is that screen's.
            SetWindowPos(window, nullptr, all.left, all.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            const UINT dpi = GetDpiForWindow(window);
            place(all, {std::min(LONG(MulDiv(800, int(dpi), 96)), most.cx), std::min(LONG(MulDiv(600, int(dpi), 96)), most.cy)});
        }
        const bool previewed = startPreview(path);
        if (!window || mine != turn) return;
        if (!previewed && startPicture(path, most)) {
            if (icon) {
                about = name + L"\n" + i.szTypeName;
                WIN32_FILE_ATTRIBUTE_DATA d;
                wchar_t count[64];
                if (GetFileAttributesExW(longPath(path).c_str(), GetFileExInfoStandard, &d) && !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && StrFormatByteSizeW(LONGLONG(uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow), count, 64)) about += std::wstring(L"\n") + count;
            } else if (!IsZoomed(window)) {
                // As large as the picture, where there is room.
                const double k = std::min({1.0, double(most.cx) / std::max(size.cx, 1l), double(most.cy) / std::max(size.cy, 1l)});
                const LONG least = MulDiv(240, int(GetDpiForWindow(window)), 96);
                place(all, {std::max(LONG(size.cx * k), least), std::max(LONG(size.cy * k), least)});
            }
        }
        InvalidateRect(window, nullptr, TRUE);
        // A preview takes the keyboard; the keys are the window's until something in it is clicked.
        if (!first) SetFocus(window);
    }
    /// In the middle, with this much room inside.
    void place(const RECT &all, SIZE in) {
        RECT r{0, 0, in.cx, in.cy};
        AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongW(window, GWL_STYLE)), FALSE, DWORD(GetWindowLongW(window, GWL_EXSTYLE)), GetDpiForWindow(window));
        const LONG w = std::min(r.right - r.left, all.right - all.left), h = std::min(r.bottom - r.top, all.bottom - all.top);
        SetWindowPos(window, nullptr, all.left + (all.right - all.left - w) / 2, all.top + (all.bottom - all.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    void paint() {
        PAINTSTRUCT p;
        HDC dc = BeginPaint(window, &p);
        RECT r = inside();
        FillRect(dc, &p.rcPaint, back);
        if (picture && size.cx && size.cy) {
            const UINT dpi = GetDpiForWindow(window);
            HFONT font = nullptr;
            RECT words{r.left, 0, r.right, 0};
            HGDIOBJ was = nullptr;
            if (!about.empty()) {
                NONCLIENTMETRICSW m{};
                m.cbSize = sizeof m;
                SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0, dpi);
                font = CreateFontIndirectW(&m.lfMessageFont);
                was = SelectObject(dc, font);
                DrawTextW(dc, about.c_str(), -1, &words, DT_CALCRECT | DT_CENTER | DT_NOPREFIX | DT_WORDBREAK);
            }
            const LONG gap = font ? MulDiv(12, int(dpi), 96) : 0, room = r.bottom - words.bottom - gap;
            const double k = std::min({1.0, double(r.right) / size.cx, double(std::max(room, 1l)) / size.cy});
            const int w = int(size.cx * k), h = int(size.cy * k), top = int((room - h) / 2);
            HDC from = CreateCompatibleDC(dc);
            HGDIOBJ before = SelectObject(from, picture);
            SetStretchBltMode(dc, HALFTONE);
            BITMAP b;
            GetObjectW(picture, sizeof b, &b);
            // The shell's pictures have their opacity multiplied in.
            if (b.bmBitsPixel == 32) AlphaBlend(dc, (r.right - w) / 2, top, w, h, from, 0, 0, size.cx, size.cy, {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA});
            else StretchBlt(dc, (r.right - w) / 2, top, w, h, from, 0, 0, size.cx, size.cy, SRCCOPY);
            SelectObject(from, before);
            DeleteDC(from);
            if (font) {
                RECT at{r.left, top + h + gap, r.right, r.bottom};
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, dark ? RGB(255, 255, 255) : RGB(0, 0, 0));
                DrawTextW(dc, about.c_str(), -1, &at, DT_CENTER | DT_NOPREFIX | DT_WORDBREAK);
                SelectObject(dc, was);
                DeleteObject(font);
            }
        }
        EndPaint(window, &p);
    }
    void step(int by) {
        const size_t n = shown.files.size();
        if (n < 2) return;
        shown.at = (shown.at + n + size_t(by + int(n))) % n;
        show(false);
    }
    bool key(WPARAM k) {
        switch (k) {
            case VK_ESCAPE: case VK_SPACE: PostMessageW(window, WM_CLOSE, 0, 0); return true;
            case VK_LEFT: case VK_UP: step(-1); return true;
            case VK_RIGHT: case VK_DOWN: step(1); return true;
        }
        return false;
    }
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_NCCREATE) {
            auto *me = static_cast<LookWindow *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
            me->window = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(me));
        }
        auto *me = reinterpret_cast<LookWindow *>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (me && me->window == h) switch (msg) {
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: me->paint(); return 0;
            case WM_SIZE: if (me->preview) { RECT r = me->inside(); me->preview->SetRect(&r); } return 0;
            case WM_KEYDOWN: if (me->key(w)) return 0; break;
            case PASSED: me->key(w); return 0;
            case OTHERS: { std::unique_ptr<Shown> s(reinterpret_cast<Shown *>(l)); me->shown = std::move(*s); me->show(false); return 0; }
            case WM_DPICHANGED: {
                const RECT &r = *reinterpret_cast<const RECT *>(l);
                SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }
            case WM_CLOSE: me->told = nullptr; me->clear(); DestroyWindow(h); return 0;
            case WM_DESTROY: me->clear(); me->window = nullptr; PostMessageW(nullptr, WM_NULL, 0, 0); return 0;
        }
        return DefWindowProcW(h, msg, w, l);
    }
};

/// The one that is open, on the UI thread; its window belongs to its own.
struct Open { Files files; std::atomic<HWND> window = nullptr; };
std::shared_ptr<Open> look;
}

VEIN_LOAD {
    onCall("quick look", [](uint32_t, Reader r) {
        Files files;
        for (auto &one : takeList(r)) if (auto path = fileOf(one); GetFileAttributesW(longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES) files.push_back(path);
        size_t at = r.u32();
        if (scripted()) return;
        if (look && (files.empty() || files == look->files)) {
            if (HWND h = look->window) PostMessageW(h, WM_CLOSE, 0, 0);
            return;
        }
        if (files.empty()) return;
        at = std::min(at, files.size() - 1);
        if (look) {
            if (HWND h = look->window) {
                auto *s = new Shown{files, at};
                if (PostMessageW(h, OTHERS, 0, reinterpret_cast<LPARAM>(s))) look->files = files; else delete s;
            }
            return;
        }
        look = std::make_shared<Open>();
        look->files = files;
        // Not in the line of dialogs: it holds nothing up.
        apart([mine = look, shown = Shown{files, at}, over = owner(), night = dark()] {
            LookWindow(over, night, shown, mine->window).run();
            post([mine] { if (look == mine) look = nullptr; });
        });
    });
}
}
