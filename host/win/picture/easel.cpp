// Direct2D in software, for what is drawn off the main thread.
#include "inside.h"
#include <d2d1_1helper.h>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")

namespace vein::pics {

static struct {
    std::mutex turn;
    Com<ID2D1Factory1> factory;
    Com<ID2D1Device> device;
    Com<ID2D1DeviceContext> dc;
} held;

Easel::Easel() : turn(held.turn) {
    if (!held.dc) {
        Com<ID3D11Device> d3d;
        Com<IDXGIDevice> dxgi;
        Com<ID2D1Factory1> f;
        if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr)) && SUCCEEDED(d3d.As(&dxgi))
            && SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, f.GetAddressOf())) && SUCCEEDED(f->CreateDevice(dxgi.Get(), &held.device))
            && SUCCEEDED(held.device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &held.dc))) held.factory = f;
        else { held.device.Reset(); held.dc.Reset(); }
    }
    factory = held.factory.Get(); device = held.device.Get(); dc = held.dc.Get();
}
Easel::~Easel() {
    if (!dc) return;
    dc->SetTarget(nullptr);
    // What one picture needed (layers, effects) is not kept for the next.
    device->ClearResources(1000);
}
std::shared_ptr<Pixels> Easel::paint(uint32_t w, uint32_t h, const std::function<void()> &draw) {
    const D2D1_PIXEL_FORMAT format = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
    Com<ID2D1Bitmap1> target, copy;
    if (!dc || FAILED(dc->CreateBitmap({w, h}, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format, 96, 96), &target))
        || FAILED(dc->CreateBitmap({w, h}, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, 96, 96), &copy))) return nullptr;
    dc->SetTarget(target.Get());
    dc->SetDpi(96, 96);
    dc->SetTransform(D2D1::IdentityMatrix());
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0));
    draw();
    const HRESULT hr = dc->EndDraw();
    dc->SetTarget(nullptr);
    if (hr == D2DERR_RECREATE_TARGET) { held.device.Reset(); held.dc.Reset(); held.factory.Reset(); factory = nullptr; device = nullptr; dc = nullptr; return nullptr; }
    D2D1_MAPPED_RECT m{};
    if (FAILED(hr) || FAILED(copy->CopyFromBitmap(nullptr, target.Get(), nullptr)) || FAILED(copy->Map(D2D1_MAP_OPTIONS_READ, &m))) return nullptr;
    auto p = std::make_shared<Pixels>(w, h);
    if (p->bits) for (uint32_t y = 0; y < h; y++) memcpy(p->bits.get() + p->row() * y, m.bits + size_t(m.pitch) * y, p->row());
    copy->Unmap();
    return p->bits ? p : nullptr;
}
}
