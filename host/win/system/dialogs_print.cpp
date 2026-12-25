// Printing: what a window shows, PDFs, pictures and texts through Direct2D, as lines and words where they are some; other
// files through the program that Explorer prints them with.
#include "dialogs.h"
#include <commdlg.h>
#include <d2d1_3.h>
#include <d2d1_1helper.h>
#include <documenttarget.h>
#include <prntvpt.h>
#include <shlwapi.h>
#include <windows.data.pdf.interop.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <cmath>
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winspool.lib")
#pragma comment(lib, "prntvpt.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "windows.data.pdf.lib")
#pragma comment(lib, "windowsapp.lib")

namespace vein::sys {
namespace {

// ---- Asking how

/// The printer and the paper, in points of 1/96 inch, as Direct2D counts.
struct Paper {
    std::wstring printer;
    std::string ticket; // the settings, as the XML a print job takes
    float w = 0, h = 0;
    Rect in;            // inside the margins
};
std::string ticketOf(const std::wstring &printer, const DEVMODEW *mode) {
    HPTPROVIDER by = nullptr;
    Com<IStream> s;
    std::string all;
    if (!mode || FAILED(PTOpenProvider(printer.c_str(), 1, &by))) return all;
    STATSTG is{};
    if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &s)) && SUCCEEDED(PTConvertDevModeToPrintTicket(by, mode->dmSize + mode->dmDriverExtra, const_cast<DEVMODEW *>(mode), kPTJobScope, s.Get())) && SUCCEEDED(s->Stat(&is, STATFLAG_NONAME))) {
        all.resize(size_t(is.cbSize.QuadPart));
        ULONG n = 0;
        s->Seek({}, STREAM_SEEK_SET, nullptr);
        s->Read(all.data(), ULONG(all.size()), &n);
        all.resize(n);
    }
    PTCloseProvider(by);
    return all;
}
/// The system's dialog. False when the user thought better of it, or there is no printer.
bool choose(HWND over, HWND spare, Paper &p) {
    PRINTDLGEXW d{};
    d.lStructSize = sizeof d;
    d.hwndOwner = over ? over : spare; // it does not open without one
    d.Flags = PD_RETURNIC | PD_USEDEVMODECOPIESANDCOLLATE | PD_NOPAGENUMS | PD_NOSELECTION | PD_NOCURRENTPAGE;
    d.nStartPage = START_PAGE_GENERAL;
    d.nCopies = 1;
    const HRESULT hr = PrintDlgExW(&d);
    if (FAILED(hr)) log("the print dialog did not open: 0x%08lx", hr);
    bool chosen = SUCCEEDED(hr) && d.dwResultAction == PD_RESULT_PRINT && d.hDC && d.hDevNames;
    if (chosen) {
        if (auto *names = static_cast<const DEVNAMES *>(GlobalLock(d.hDevNames))) { p.printer = reinterpret_cast<const wchar_t *>(names) + names->wDeviceOffset; GlobalUnlock(d.hDevNames); }
        if (d.hDevMode) if (auto *mode = static_cast<const DEVMODEW *>(GlobalLock(d.hDevMode))) { p.ticket = ticketOf(p.printer, mode); GlobalUnlock(d.hDevMode); }
        const float x = 96.f / float(std::max(GetDeviceCaps(d.hDC, LOGPIXELSX), 1)), y = 96.f / float(std::max(GetDeviceCaps(d.hDC, LOGPIXELSY), 1));
        p.w = float(GetDeviceCaps(d.hDC, PHYSICALWIDTH)) * x;
        p.h = float(GetDeviceCaps(d.hDC, PHYSICALHEIGHT)) * y;
        // Half an inch around, or what the printer cannot reach where that is more.
        const float left = float(GetDeviceCaps(d.hDC, PHYSICALOFFSETX)) * x, top = float(GetDeviceCaps(d.hDC, PHYSICALOFFSETY)) * y;
        const float right = p.w - left - float(GetDeviceCaps(d.hDC, HORZRES)) * x, bottom = p.h - top - float(GetDeviceCaps(d.hDC, VERTRES)) * y;
        const float l = std::max(left, 48.f), t = std::max(top, 48.f);
        p.in = {l, t, p.w - l - std::max(right, 48.f), p.h - t - std::max(bottom, 48.f)};
        chosen = !p.printer.empty() && p.in.w > 0 && p.in.h > 0;
    }
    if (d.hDC) DeleteDC(d.hDC);
    if (d.hDevMode) GlobalFree(d.hDevMode);
    if (d.hDevNames) GlobalFree(d.hDevNames);
    return chosen;
}

// ---- Pages

using Page = Com<ID2D1CommandList>;
/// What a print job needs of the devices, held for as long as it takes.
struct Tools {
    Com<ID2D1Device> d2d;
    Com<IDXGIDevice> dxgi;
    Com<IDWriteFactory> dwrite;
    Com<IWICImagingFactory> wic;
};
Tools tools() { const Gfx &g = gfx(); return {g.d2d, g.dxgi, g.dwrite, g.wic}; }
/// Pages made one at a time: a document may have thousands.
struct Pages { uint32_t count = 0; std::function<HRESULT(uint32_t, Page &)> make; };

HRESULT record(ID2D1Device *d2d, Page &page, const std::function<HRESULT(ID2D1DeviceContext *)> &draw) {
    Com<ID2D1DeviceContext> dc;
    HRESULT hr = d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc);
    if (FAILED(hr) || FAILED(hr = dc->CreateCommandList(&page))) return hr;
    dc->SetTarget(page.Get());
    dc->BeginDraw();
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    HRESULT drawn = draw(dc.Get());
    hr = dc->EndDraw();
    dc->SetTarget(nullptr);
    if (SUCCEEDED(hr)) hr = page->Close();
    return FAILED(drawn) ? drawn : hr;
}
HRESULT send(const Tools &t, const Paper &p, const std::wstring &title, const Pages &pages) {
    Com<IPrintDocumentPackageTargetFactory> factory;
    Com<IPrintDocumentPackageTarget> target;
    Com<ID2D1PrintControl> control;
    Com<IStream> ticket;
    if (!p.ticket.empty()) ticket.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(p.ticket.data()), UINT(p.ticket.size())));
    HRESULT hr = CoCreateInstance(__uuidof(PrintDocumentPackageTargetFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr) || FAILED(hr = factory->CreateDocumentPackageTargetForPrintJob(p.printer.c_str(), title.c_str(), nullptr, ticket.Get(), &target))) return hr;
    D2D1_PRINT_CONTROL_PROPERTIES how{D2D1_PRINT_FONT_SUBSET_MODE_DEFAULT, 300, D2D1_COLOR_SPACE_SRGB};
    hr = t.d2d->CreatePrintControl(t.wic.Get(), target.Get(), &how, &control);
    for (uint32_t i = 0; SUCCEEDED(hr) && i < pages.count; i++) {
        Page page;
        if (SUCCEEDED(hr = pages.make(i, page))) hr = control->AddPage(page.Get(), {p.w, p.h}, nullptr);
    }
    // It answers once all of it is with the printer.
    if (SUCCEEDED(hr)) hr = control->Close();
    if (FAILED(hr)) target->Cancel();
    return hr;
}
void finish(uint32_t request, HRESULT hr) { if (FAILED(hr)) answer(request, 1, failure(DWORD(hr)).words); else answer(request, 0); }

/// A size put in the middle of the page, made smaller when it must.
D2D1::Matrix3x2F fitted(const Paper &p, float w, float h, bool turn) {
    const float across = turn ? h : w, down = turn ? w : h, k = std::min({1.f, p.in.w / std::max(across, 1.f), p.in.h / std::max(down, 1.f)});
    const auto own = turn ? D2D1::Matrix3x2F(0, 1, -1, 0, h, 0) : D2D1::Matrix3x2F::Identity();
    return own * D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(p.in.x + (p.in.w - across * k) / 2, p.in.y + (p.in.h - down * k) / 2);
}

// ---- A window

/// As wide as the page at most, on as many pages as it is long. On the UI thread, where its nodes live.
HRESULT windowPages(Window &w, const Tools &t, const Paper &p, std::vector<Page> &all) {
    const Size s = w.size();
    if (s.w <= 0 || s.h <= 0) return E_FAIL;
    const float k = std::min(1.f, p.in.w / s.w), each = p.in.h / k;
    const int count = std::max(int(std::ceil(s.h / each - 0.01f)), 1);
    for (int i = 0; i < count; i++) {
        Page page;
        HRESULT hr = record(t.d2d.Get(), page, [&](ID2D1DeviceContext *dc) {
            dc->PushAxisAlignedClip(p.in.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            dc->SetTransform(D2D1::Matrix3x2F::Translation(0, -each * float(i)) * D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(p.in.x, p.in.y));
            drawForPaper(dc, w);
            dc->SetTransform(D2D1::Matrix3x2F::Identity());
            dc->PopAxisAlignedClip();
            return S_OK;
        });
        if (FAILED(hr)) return hr;
        all.push_back(page);
    }
    return S_OK;
}
void printWindow(uint32_t request, HWND which, const Paper &p) {
    Window *w = Window::of(which);
    if (!w) { reply(request, 1, "the window is gone"); return; }
    const Tools t = tools();
    std::wstring title(size_t(GetWindowTextLengthW(which)) + 1, 0);
    title.resize(size_t(GetWindowTextW(which, title.data(), int(title.size()))));
    std::vector<Page> all;
    if (HRESULT hr = windowPages(*w, t, p, all); FAILED(hr)) { finish(request, hr); return; }
    aside([=] { finish(request, send(t, p, title, {uint32_t(all.size()), [&](uint32_t i, Page &page) { page = all[i]; return S_OK; }})); });
}

// ---- Files

enum class Kind { Pdf, Picture, Text, Other };
Kind kindOf(const std::wstring &path, IWICImagingFactory *wic) {
    Handle f(CreateFileW(longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    std::string head(4096, 0);
    DWORD n = 0;
    if (f.get() == INVALID_HANDLE_VALUE || !ReadFile(f.get(), head.data(), DWORD(head.size()), &n, nullptr)) return Kind::Other;
    head.resize(n);
    if (head.substr(0, 1024).find("%PDF-") != head.npos) return Kind::Pdf;
    Com<IWICBitmapDecoder> d;
    if (SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d))) return Kind::Picture;
    // Written as text, but to be read as what it describes.
    const std::wstring ending = PathFindExtensionW(path.c_str());
    for (const wchar_t *one : {L".rtf", L".html", L".htm", L".mht", L".svg", L".ps"}) if (!_wcsicmp(ending.c_str(), one)) return Kind::Other;
    const bool wideText = head.size() > 1 && ((uint8_t(head[0]) == 0xFF && uint8_t(head[1]) == 0xFE) || (uint8_t(head[0]) == 0xFE && uint8_t(head[1]) == 0xFF));
    return wideText || head.find('\0') == head.npos ? Kind::Text : Kind::Other;
}

HRESULT pdfPages(const std::wstring &path, const Tools &t, const Paper &p, Pages &all) {
    namespace pdf = winrt::Windows::Data::Pdf;
    auto file = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(path).get();
    auto document = pdf::PdfDocument::LoadFromFileAsync(file).get();
    Com<IPdfRendererNative> by;
    HRESULT hr = PdfCreateRenderer(t.dxgi.Get(), &by);
    if (FAILED(hr)) return hr;
    all.count = document.PageCount();
    all.make = [=](uint32_t i, Page &page) -> HRESULT {
        auto one = document.GetPage(i);
        const auto size = one.Size();
        Page drawn;
        // By itself first: it draws from the corner, whatever the transform is.
        HRESULT hr = record(t.d2d.Get(), drawn, [&](ID2D1DeviceContext *dc) {
            PDF_RENDER_PARAMS how = PdfRenderParams();
            return by->RenderPageToDeviceContext(reinterpret_cast<IUnknown *>(winrt::get_abi(one)), dc, &how);
        });
        if (FAILED(hr)) return hr;
        return record(t.d2d.Get(), page, [&](ID2D1DeviceContext *dc) {
            dc->SetTransform(fitted(p, size.Width, size.Height, (size.Width > size.Height) != (p.w > p.h)));
            dc->DrawImage(drawn.Get());
            return S_OK;
        });
    };
    return S_OK;
}

HRESULT picturePages(const std::wstring &path, const Tools &t, const Paper &p, Pages &all) {
    Com<IWICBitmapDecoder> decoder;
    Com<IWICBitmapFrameDecode> frame;
    Com<IWICFormatConverter> plain;
    HRESULT hr = t.wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || FAILED(hr = decoder->GetFrame(0, &frame)) || FAILED(hr = t.wic->CreateFormatConverter(&plain))) return hr;
    if (FAILED(hr = plain->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return hr;
    // As the camera was held.
    WICBitmapTransformOptions turn = WICBitmapTransformRotate0;
    if (Com<IWICMetadataQueryReader> about; SUCCEEDED(frame->GetMetadataQueryReader(&about))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(about->GetMetadataByName(L"/app1/ifd/{ushort=274}", &v)) && v.vt == VT_UI2) {
            static const int TURNS[] = {0, 0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical, WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal,
                                        WICBitmapTransformRotate90, WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270};
            if (v.uiVal < std::size(TURNS)) turn = WICBitmapTransformOptions(TURNS[v.uiVal]);
        }
        PropVariantClear(&v);
    }
    Com<IWICBitmap> whole;
    Com<IWICBitmapFlipRotator> turned;
    if (FAILED(hr = t.wic->CreateBitmapFromSource(plain.Get(), WICBitmapCacheOnLoad, &whole)) || FAILED(hr = t.wic->CreateBitmapFlipRotator(&turned)) || FAILED(hr = turned->Initialize(whole.Get(), turn))) return hr;
    double x = 96, y = 96;
    UINT w = 0, h = 0;
    frame->GetResolution(&x, &y);
    if (FAILED(hr = turned->GetSize(&w, &h)) || !w || !h) return FAILED(hr) ? hr : E_FAIL;
    if (x < 10 || y < 10) x = y = 96;
    if (turn & WICBitmapTransformRotate90) std::swap(x, y);
    const float across = float(w * 96 / x), down = float(h * 96 / y);
    all.count = 1;
    all.make = [=](uint32_t, Page &page) {
        return record(t.d2d.Get(), page, [&](ID2D1DeviceContext *dc) {
            // One larger than the card can hold is drawn from where it lies.
            Com<ID2D1ImageSourceFromWic> source;
            Com<ID2D1DeviceContext2> two;
            Com<ID2D1Bitmap1> bitmap;
            dc->SetTransform(fitted(p, across, down, false));
            HRESULT hr = dc->CreateBitmapFromWicBitmap(turned.Get(), nullptr, &bitmap);
            if (SUCCEEDED(hr)) { dc->DrawBitmap(bitmap.Get(), D2D1::RectF(0, 0, across, down), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR); return hr; }
            if (FAILED(dc->QueryInterface(IID_PPV_ARGS(&two))) || FAILED(hr = two->CreateImageSourceFromWic(turned.Get(), &source))) return hr;
            dc->SetTransform(D2D1::Matrix3x2F::Scale(across / float(w), down / float(h)) * fitted(p, across, down, false));
            dc->DrawImage(source.Get());
            return S_OK;
        });
    };
    return S_OK;
}

std::wstring decoded(std::string_view s) {
    auto is = [&](size_t i, uint8_t b) { return i < s.size() && uint8_t(s[i]) == b; };
    if (is(0, 0xEF) && is(1, 0xBB) && is(2, 0xBF)) return wide(s.substr(3));
    if ((is(0, 0xFF) && is(1, 0xFE)) || (is(0, 0xFE) && is(1, 0xFF))) {
        const bool big = is(0, 0xFE);
        std::wstring w;
        for (size_t i = 2; i + 1 < s.size(); i += 2) w += wchar_t(big ? uint8_t(s[i]) << 8 | uint8_t(s[i + 1]) : uint8_t(s[i + 1]) << 8 | uint8_t(s[i]));
        return w;
    }
    if (s.empty()) return {};
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0)) return wide(s);
    // From before: in what the user's language was written in.
    DWORD page = 1252;
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&page), sizeof page / sizeof(wchar_t));
    std::wstring w(size_t(std::max(MultiByteToWideChar(page, 0, s.data(), int(s.size()), nullptr, 0), 0)), 0);
    MultiByteToWideChar(page, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
HRESULT textPages(const std::wstring &path, const Tools &t, const Paper &p, Pages &all) {
    auto bytes = readFile(path);
    if (!bytes) return HRESULT_FROM_WIN32(GetLastError());
    if (bytes->size() > 64 << 20) return E_OUTOFMEMORY;
    const std::wstring text = decoded(*bytes);
    Com<IDWriteTextFormat> format;
    Com<IDWriteTextLayout> layout;
    HRESULT hr = t.dwrite->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13, L"", &format);
    if (FAILED(hr) || FAILED(hr = t.dwrite->CreateTextLayout(text.c_str(), UINT32(text.size()), format.Get(), p.in.w, 1e7f, &layout))) return hr;
    UINT32 n = 0;
    layout->GetLineMetrics(nullptr, 0, &n);
    std::vector<DWRITE_LINE_METRICS> lines(n);
    if (FAILED(hr = layout->GetLineMetrics(lines.data(), n, &n))) return hr;
    // Where each page begins and ends: between two lines.
    std::vector<std::pair<float, float>> parts;
    float from = 0, y = 0;
    for (auto &l : lines) {
        if (y + l.height - from > p.in.h && y > from) { parts.emplace_back(from, y); from = y; }
        y += l.height;
    }
    parts.emplace_back(from, y);
    all.count = uint32_t(parts.size());
    all.make = [=](uint32_t i, Page &page) {
        return record(t.d2d.Get(), page, [&](ID2D1DeviceContext *dc) {
            Com<ID2D1SolidColorBrush> black;
            HRESULT hr = dc->CreateSolidColorBrush(D2D1::ColorF(0), &black);
            if (FAILED(hr)) return hr;
            const auto [top, bottom] = parts[i];
            dc->PushAxisAlignedClip({p.in.x, p.in.y, p.in.x + p.in.w, p.in.y + std::min(bottom - top, p.in.h)}, D2D1_ANTIALIAS_MODE_ALIASED);
            dc->DrawTextLayout({p.in.x, p.in.y - top}, layout.Get(), black.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            dc->PopAxisAlignedClip();
            return S_OK;
        });
    };
    return S_OK;
}
/// The program that opens such files prints them as it is set up to.
void printElsewhere(uint32_t request, HWND over, const std::wstring &path) {
    SHELLEXECUTEINFOW e{};
    e.cbSize = sizeof e;
    e.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    e.hwnd = over;
    e.lpVerb = L"print";
    e.lpFile = path.c_str();
    e.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&e)) answer(request, 0); else answer(request, 1, failureNow().words);
}
}

void print(uint32_t request, const std::string &named) {
    if (scripted()) { reply(request, 1); return; }
    const HWND spare = ear();
    if (named.empty()) {
        Window *w = front();
        if (!w) { reply(request, 1); return; }
        ask([request, spare, which = w->hwnd()](HWND over) {
            Paper p;
            if (!choose(over, spare, p)) { answer(request, 1); return; }
            post([=] { printWindow(request, which, p); });
        });
        return;
    }
    const std::wstring path = fileOf(named);
    if (!path.empty() && GetFileAttributesW(longPath(path).c_str()) == INVALID_FILE_ATTRIBUTES) { reply(request, 1, "no such file: " + named); return; }
    if (path.empty()) { reply(request, 1, "outside the app's folders: " + named); return; }
    ask([request, spare, path, t = tools()](HWND over) {
        const Kind kind = kindOf(path, t.wic.Get());
        if (kind == Kind::Other) { printElsewhere(request, over, path); return; }
        Paper p;
        if (!choose(over, spare, p)) { answer(request, 1); return; }
        // On another thread: this one's dialog is done, and the next may open.
        aside([=] {
            Pages all;
            HRESULT hr;
            try {
                hr = kind == Kind::Pdf ? pdfPages(path, t, p, all) : kind == Kind::Picture ? picturePages(path, t, p, all) : textPages(path, t, p, all);
                if (SUCCEEDED(hr)) hr = all.count ? send(t, p, nameOf(path), all) : E_FAIL;
            } catch (winrt::hresult_error const &e) { hr = e.code(); } catch (const std::exception &) { hr = E_OUTOFMEMORY; }
            finish(request, hr);
        });
    });
}

VEIN_LOAD { onCall("print", [](uint32_t request, Reader r) { print(request, std::string(r.str())); }); }
}
