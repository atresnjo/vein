// Adapted from other work and changed; see THIRD_PARTY.md.
// Icons for the taskbar and the notification area, from drawings and pictures.
#include "desktop.h"
#include "../picture/picture.h"
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace vein::desk {

/// `p` in the middle, which is no larger than `side`; its shape in `ink` when there is one. Null when all of it is clear.
static HICON iconOf(const pics::PixelsRef &p, int side, const D2D1_COLOR_F *ink) {
    if (!p || !p->bits || int(p->w) > side || int(p->h) > side) return nullptr;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), side, -side, 1, 32, BI_RGB};
    void *bits = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    // The mask counts only where there is no alpha at all, but there has to be one.
    std::vector<uint8_t> none(size_t((side + 15) / 16 * 2) * side);
    HBITMAP mask = CreateBitmap(side, side, 1, 1, none.data());
    HICON icon = nullptr;
    bool any = false;
    if (color && mask && bits) {
        const size_t left = (size_t(side) - p->w) / 2, top = (size_t(side) - p->h) / 2;
        for (size_t y = 0; y < p->h; y++) {
            const uint8_t *from = p->bits.get() + y * p->row();
            auto *to = static_cast<uint8_t *>(bits) + ((top + y) * side + left) * 4;
            for (size_t x = 0; x < p->w; x++, from += 4, to += 4) {
                const uint32_t a = from[3];
                if (!a) continue;
                any = true;
                // An icon's are not premultiplied.
                for (int c = 0; c < 3; c++) to[c] = ink ? uint8_t(std::lround(255 * (c == 0 ? ink->b : c == 1 ? ink->g : ink->r))) : uint8_t(std::min(255u, (from[c] * 255u + a / 2) / a));
                to[3] = ink ? uint8_t(std::lround(a * ink->a)) : uint8_t(a);
            }
        }
        GdiFlush();
        ICONINFO i{TRUE, 0, 0, mask, color};
        if (any) icon = CreateIconIndirect(&i);
    }
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

HICON iconDrawn(int side, const std::function<void(Draw &)> &draw) { return side > 0 ? iconOf(pics::drawn({float(side), float(side)}, 1, draw), side, nullptr) : nullptr; }
HICON iconOfFile(const std::wstring &path, int side, const D2D1_COLOR_F *ink) {
    if (side <= 0) return nullptr;
    // An .ico has a drawing of its own for each size.
    if (!ink) if (HANDLE own = LoadImageW(nullptr, path.c_str(), IMAGE_ICON, side, side, LR_LOADFROMFILE)) return static_cast<HICON>(own);
    const auto bytes = sys::readFile(path);
    std::string why = "there is no such file";
    HICON icon = bytes ? iconOf(pics::decoded(*bytes, uint32_t(side), &why), side, ink) : nullptr;
    if (!icon) log("no icon from %s: %s", narrow(path).c_str(), why.c_str());
    return icon;
}

HICON iconOfApp(int side) {
    if (HANDLE own = LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, side, side, 0)) return static_cast<HICON>(own);
    return CopyIcon(LoadIconW(nullptr, IDI_APPLICATION));
}
bool iconToFile(int side, const std::wstring &path) {
    Com<IWICImagingFactory> wic; // the shared one is the main thread's
    Com<IWICBitmap> bitmap;
    Com<IWICStream> to;
    Com<IWICBitmapEncoder> png;
    Com<IWICBitmapFrameEncode> frame;
    HICON icon = iconOfApp(side);
    const bool ok = icon && SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && SUCCEEDED(wic->CreateBitmapFromHICON(icon, &bitmap))
        && SUCCEEDED(wic->CreateStream(&to)) && SUCCEEDED(to->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &png))
        && SUCCEEDED(png->Initialize(to.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(png->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr))
        && SUCCEEDED(frame->WriteSource(bitmap.Get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(png->Commit());
    if (icon) DestroyIcon(icon);
    return ok;
}

void lettersIn(Draw &d, const std::wstring &text, Rect box, float size, D2D1_COLOR_F ink) {
    Com<IDWriteTextFormat> format;
    Com<IDWriteTextLayout> layout;
    if (text.empty() || FAILED(gfx().dwrite->CreateTextFormat(L"Segoe UI Variable Small", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &format))) return;
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    if (FAILED(gfx().dwrite->CreateTextLayout(text.c_str(), UINT32(text.size()), format.Get(), 4096, 4096, &layout))) return;
    DWRITE_TEXT_METRICS m;
    DWRITE_OVERHANG_METRICS out;
    DWRITE_LINE_METRICS line;
    UINT32 lines = 0;
    if (FAILED(layout->GetMetrics(&m)) || m.width <= 0) return;
    if (m.width > box.w) { layout->SetFontSize(size * box.w / m.width, {0, UINT32(text.size())}); layout->GetMetrics(&m); }
    if (FAILED(layout->GetOverhangMetrics(&out)) || FAILED(layout->GetLineMetrics(&line, 1, &lines))) return;
    // By what is inked, not by the line: digits have nothing below them.
    const float top = -out.top, bottom = 4096 + out.bottom;
    d.dc->DrawTextLayout({box.x + (box.w - m.width) / 2, box.y + box.h / 2 - (top + bottom) / 2}, layout.Get(), brush(ink), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
}
