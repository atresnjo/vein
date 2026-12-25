// The camera's picture, photos from it and codes it sees: native/media.blood's `camera`, and `allow.camera`. Media Foundation
// reads the camera on a thread of its own; codes are read by the scanner that Windows has in software, which looks through the
// same camera.
#include "../media.h"
#include "../../access/access.h"
#include <initguid.h>
#include <ks.h>
#include <ksmedia.h>
#include <ksproxy.h>
#include <mfapi.h>
#include <mfcaptureengine.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlwapi.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.PointOfService.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace vein::media {
namespace {
namespace found = winrt::Windows::Devices::Enumeration;
namespace pos = winrt::Windows::Devices::PointOfService;

constexpr const char *REFUSED = "the camera is not allowed";

struct Shot { UINT w = 0, h = 0; std::vector<uint8_t> pixels; }; // BGR and a byte nobody needs

/// Which way a camera looks. One that says nothing stands on the screen, and looks at who sits there.
struct Lens { std::wstring id; bool back = false, built = false; };

Lens choose(bool front) {
    Lens best;
    int most = -1;
    for (const auto &d : found::DeviceInformation::FindAllAsync(found::DeviceClass::VideoCapture).get()) {
        if (!d.IsEnabled()) continue;
        const auto at = d.EnclosureLocation();
        const auto panel = at ? at.Panel() : found::Panel::Unknown;
        const bool back = panel == found::Panel::Back;
        const int fits = (panel == (front ? found::Panel::Front : found::Panel::Back) ? 2 : panel == found::Panel::Unknown ? 1 : 0) * 2 + (d.IsDefault() ? 1 : 0);
        if (fits > most) { most = fits; best = {std::wstring(d.Id()), back, back || panel == found::Panel::Front}; }
    }
    return best;
}

/// How far the screen of a tablet is turned, in quarters clockwise. Its cameras do not turn with the picture.
int turned() {
    UINT32 paths = 0, modes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes)) return 0;
    std::vector<DISPLAYCONFIG_PATH_INFO> path(paths);
    std::vector<DISPLAYCONFIG_MODE_INFO> mode(modes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, path.data(), &modes, mode.data(), nullptr)) return 0;
    for (UINT32 i = 0; i < paths; i++) switch (path[i].targetInfo.outputTechnology) {
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL: case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS:
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED: case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED:
            return std::max(int(path[i].targetInfo.rotation) - 1, 0) % 4;
        default: break;
    }
    return 0;
}

// ---- Codes

constexpr const char *NAMES[] = {"qr", "ean13", "ean8", "upce", "code128", "code39", "code93", "pdf417", "aztec", "datamatrix", "itf14"};
uint32_t symbology(size_t i) {
    using S = pos::BarcodeSymbologies;
    switch (i) {
        case 0: return S::Qr();
        case 1: return S::Ean13();
        case 2: return S::Ean8();
        case 3: return S::Upce();
        case 4: return S::Code128();
        case 5: return S::Code39();
        case 6: return S::Code93();
        case 7: return S::Pdf417();
        case 8: return S::Aztec();
        case 9: return S::DataMatrix();
        default: return S::TfInd();
    }
}
/// What a code says: UTF-8, or the older letters most readers take the rest for.
std::string textOf(const winrt::Windows::Storage::Streams::IBuffer &b) {
    if (!b || !b.Length()) return {};
    const std::string s(reinterpret_cast<const char *>(b.data()), b.Length());
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0)) return s;
    std::wstring w;
    for (char c : s) w += wchar_t(static_cast<unsigned char>(c));
    return narrow(w);
}

/// Reads codes for as long as it lives. Made and destroyed on a thread that may wait.
class Scanner {
public:
    /// Null when Windows has no scanner for this camera.
    static std::unique_ptr<Scanner> open(const std::wstring &camera, uint32_t codes, Ref view) {
        auto s = std::make_unique<Scanner>();
        for (const auto &d : found::DeviceInformation::FindAllAsync(pos::BarcodeScanner::GetDeviceSelector(pos::PosConnectionTypes::Local)).get()) {
            const auto one = pos::BarcodeScanner::FromIdAsync(d.Id()).get();
            if (one && !_wcsicmp(std::wstring(one.VideoDeviceId()).c_str(), camera.c_str())) { s->from = one; break; }
        }
        if (!s->from) return nullptr;
        std::vector<uint32_t> known, wanted;
        for (uint32_t one : s->from.GetSupportedSymbologiesAsync().get()) known.push_back(one);
        const auto want = [&](uint32_t one) {
            if (std::find(known.begin(), known.end(), one) == known.end()) return false;
            wanted.push_back(one);
            return true;
        };
        for (size_t i = 0; i < std::size(NAMES); i++) if (codes >> i & 1) {
            if (!want(symbology(i))) notYet(std::string("camera codes of the kind ") + NAMES[i]);
            // A UPC-A is an EAN-13 that begins with 0.
            if (i == 1) want(pos::BarcodeSymbologies::Upca());
        }
        if (wanted.empty()) return nullptr;
        s->claim = s->from.ClaimScannerAsync().get();
        if (!s->claim) return nullptr;
        s->claim.IsDecodeDataEnabled(true);
        s->claim.IsDisabledOnDataReceived(false);
        s->claim.SetActiveSymbologiesAsync(winrt::single_threaded_vector(std::vector(wanted))).get();
        // The last digit is a part of the number, as it is printed.
        for (uint32_t one : wanted) try {
            const auto how = s->claim.GetSymbologyAttributesAsync(one).get();
            if (!how || !how.IsCheckDigitTransmissionSupported() || how.IsCheckDigitTransmissionEnabled()) continue;
            how.IsCheckDigitTransmissionEnabled(true);
            s->claim.SetSymbologyAttributesAsync(one, how).get();
        } catch (const winrt::hresult_error &) {}
        auto seen = std::make_shared<Seen>();
        seen->view = view;
        s->claim.DataReceived([seen](auto &&, const pos::BarcodeScannerDataReceivedEventArgs &a) {
            try { seen->heard(a.Report().ScanDataType(), textOf(a.Report().ScanDataLabel())); } catch (const winrt::hresult_error &) {}
        });
        // Another app may ask for it; this one is still looking.
        s->claim.ReleaseDeviceRequested([](auto &&, const pos::ClaimedBarcodeScanner &c) { try { c.RetainDevice(); } catch (const winrt::hresult_error &) {} });
        s->claim.EnableAsync().get();
        s->claim.StartSoftwareTriggerAsync().get();
        return s;
    }
    ~Scanner() {
        try { if (claim) { claim.StopSoftwareTriggerAsync().get(); claim.Close(); } } catch (const winrt::hresult_error &) {}
        try { if (from) from.Close(); } catch (const winrt::hresult_error &) {}
    }
private:
    /// A code counts once for as long as it is in sight: until it was not read for two seconds.
    struct Seen {
        Ref view;
        std::mutex one;
        std::map<std::string, double> last;
        void heard(uint32_t type, std::string text) {
            size_t i = 0;
            while (i < std::size(NAMES) && symbology(i) != type) i++;
            if (type == pos::BarcodeSymbologies::Upca()) { i = 1; text = "0" + text; }
            if (i == std::size(NAMES) || text.empty()) return;
            Bytes b;
            b.str(NAMES[i]);
            b.str(text);
            {
                const std::lock_guard hold(one);
                const double ms = now();
                std::erase_if(last, [&](auto &l) { return ms - l.second > 2000; });
                if (!last.insert_or_assign(b.b, ms).second) return;
            }
            tell(view, ON_CAMERA_CODE, 0, b.b);
        }
    };
    pos::BarcodeScanner from{nullptr};
    pos::ClaimedBarcodeScanner claim{nullptr};
};

// ---- The picture

/// A camera that is on, with its thread.
struct Eye : std::enable_shared_from_this<Eye> {
    Ref view;
    bool front = false;
    uint32_t codes = 0;
    std::atomic<bool> stop{false}, torch{false}, waits{false}; // `waits`: a picture is on its way to the view
    std::atomic<bool> back{false}, built{false};
    std::mutex one;
    std::shared_ptr<Shot> latest;
    sys::Handle ended{CreateEventW(nullptr, TRUE, FALSE, nullptr)};

    void fail(std::string why);
    void give(std::shared_ptr<Shot> s);
    void run(const std::shared_ptr<Eye> &before);
private:
    void look(IMFMediaSource *source, bool shared);
};
auto &eyes() { static auto &all = *new std::vector<std::weak_ptr<Eye>>; return all; }

/// The largest picture of up to 1920 by 1080 that moves well.
void format(IMFSourceReader *reader, DWORD stream) {
    Com<IMFMediaType> best;
    double most = -1;
    for (DWORD i = 0; ; i++) {
        Com<IMFMediaType> t;
        UINT32 w = 0, h = 0, n = 0, d = 0;
        if (FAILED(reader->GetNativeMediaType(stream, i, &t))) break;
        if (FAILED(MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &w, &h)) || std::max(w, h) > 1920 || std::min(w, h) > 1200) continue;
        MFGetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, &n, &d);
        const double rate = d ? double(n) / d : 0, worth = double(w) * h * (rate >= 24 ? 1 : 0.1) + std::min(rate, 30.0);
        if (worth > most) { most = worth; best = t; }
    }
    if (best) reader->SetCurrentMediaType(stream, nullptr, best.Get());
}
std::shared_ptr<Shot> copied(IMFSample *s, UINT w, UINT h, LONG stride) {
    Com<IMFMediaBuffer> b;
    Com<IMF2DBuffer> flat;
    BYTE *at = nullptr;
    LONG pitch = 0;
    DWORD n = 0;
    if (!w || !h || FAILED(s->ConvertToContiguousBuffer(&b))) return nullptr;
    const bool two = SUCCEEDED(b.As(&flat)) && SUCCEEDED(flat->Lock2D(&at, &pitch));
    if (!two) {
        if (FAILED(b->Lock(&at, nullptr, &n))) return nullptr;
        pitch = stride;
        if (size_t(std::abs(pitch)) < size_t(w) * 4 || n < size_t(std::abs(pitch)) * h) { b->Unlock(); return nullptr; }
        if (pitch < 0) at += size_t(-pitch) * (h - 1); // the last line comes first
    }
    auto out = std::make_shared<Shot>();
    out->w = w;
    out->h = h;
    out->pixels.resize(size_t(w) * h * 4);
    for (UINT y = 0; y < h; y++) memcpy(out->pixels.data() + size_t(y) * w * 4, at + ptrdiff_t(pitch) * ptrdiff_t(y), size_t(w) * 4);
    if (two) flat->Unlock2D(); else b->Unlock();
    return out;
}
void light(IMFMediaSource *source, bool on) {
    Com<IMFGetService> has;
    Com<IMFExtendedCameraController> all;
    Com<IMFExtendedCameraControl> torch;
    if (FAILED(source->QueryInterface(IID_PPV_ARGS(&has))) || FAILED(has->GetService(GUID_NULL, IID_PPV_ARGS(&all)))
        || FAILED(all->GetExtendedCameraControl(DWORD(MF_CAPTURE_ENGINE_MEDIASOURCE), KSPROPERTY_CAMERACONTROL_EXTENDED_TORCHMODE, &torch))) return; // it has none
    if (on && !(torch->GetCapabilities() & KSCAMERA_EXTENDEDPROP_VIDEOTORCH_ON)) return;
    if (SUCCEEDED(torch->SetFlags(on ? KSCAMERA_EXTENDEDPROP_VIDEOTORCH_ON : KSCAMERA_EXTENDEDPROP_VIDEOTORCH_OFF))) torch->CommitSettings();
}
std::string whyNot(HRESULT hr) {
    switch (hr) {
        case E_ACCESSDENIED: return REFUSED;
        case MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED: return "the camera went away";
        case MF_E_VIDEO_DEVICE_LOCKED: case MF_E_VIDEO_RECORDING_DEVICE_PREEMPTED: return "another app has the camera";
    }
    return said(hr);
}

void Eye::look(IMFMediaSource *source, bool shared) {
    const DWORD stream = DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    Com<IMFAttributes> how;
    Com<IMFSourceReader> reader;
    Com<IMFMediaType> rgb;
    HRESULT hr;
    if (FAILED(hr = MFCreateAttributes(&how, 1)) || FAILED(hr = how->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE))
        || FAILED(hr = MFCreateSourceReaderFromMediaSource(source, how.Get(), &reader))) { fail(whyNot(hr)); return; }
    // Who shares a camera takes the picture it has.
    if (!shared) format(reader.Get(), stream);
    if (FAILED(hr = MFCreateMediaType(&rgb))) { fail(said(hr)); return; }
    rgb->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    rgb->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(hr = reader->SetCurrentMediaType(stream, nullptr, rgb.Get()))) { fail(whyNot(hr)); return; }
    UINT32 w = 0, h = 0;
    LONG stride = 0;
    const auto measure = [&] {
        Com<IMFMediaType> t;
        UINT32 across = 0;
        if (FAILED(reader->GetCurrentMediaType(stream, &t))) return;
        MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &w, &h);
        if (SUCCEEDED(t->GetUINT32(MF_MT_DEFAULT_STRIDE, &across))) stride = LONG(across);
        else if (FAILED(MFGetStrideForBitmapInfoHeader(MFVideoFormat_RGB32.Data1, w, &stride))) stride = LONG(w) * 4;
    };
    measure();
    bool lit = false;
    while (!stop) {
        if (const bool wanted = torch; wanted != lit) { lit = wanted; light(source, lit); }
        DWORD flags = 0;
        Com<IMFSample> s;
        if (FAILED(hr = reader->ReadSample(stream, 0, nullptr, &flags, nullptr, &s))) { if (!stop) fail(whyNot(hr)); break; }
        if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)) { fail("the camera went away"); break; }
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) measure();
        // One the view did not come to yet is enough.
        if (s && !waits) if (auto shot = copied(s.Get(), w, h, stride)) give(std::move(shot));
    }
    if (lit) light(source, false);
}
void Eye::run(const std::shared_ptr<Eye> &before) {
    // Two of ours would fight for the same camera.
    if (before) WaitForSingleObject(before->ended.get(), 5000);
    if (stop) return;
    const sys::Apartment com(COINIT_MULTITHREADED);
    Lens lens;
    try { lens = choose(front); } catch (const winrt::hresult_error &e) { fail(whyNot(e.code())); return; }
    if (lens.id.empty()) { fail("there is no camera"); return; }
    back = lens.back;
    built = lens.built;
    std::unique_ptr<Scanner> scanner;
    if (codes) try {
        scanner = Scanner::open(lens.id, codes, view);
        if (!scanner) notYet("camera codes where Windows has no scanner for the camera");
    } catch (const winrt::hresult_error &e) { log("no codes from the camera: %s", said(e.code()).c_str()); }
    Com<IMFAttributes> which;
    Com<IMFMediaSource> source;
    HRESULT hr;
    if (stop) return;
    if (SUCCEEDED(hr = MFCreateAttributes(&which, 3))) {
        which->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
        which->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, lens.id.c_str());
        if (scanner) which->SetUINT32(MF_DEVSOURCE_ATTRIBUTE_FRAMESERVER_SHARE_MODE, TRUE);
        hr = MFCreateDeviceSource(which.Get(), &source);
    }
    if (FAILED(hr)) { fail(whyNot(hr)); return; }
    look(source.Get(), scanner != nullptr);
    source->Shutdown();
}

/// Writes a photo: what of the picture shows with this zoom, the right way up.
std::string develop(const Shot &s, float zoom, int quarters, const std::wstring &to) {
    const sys::Apartment com(COINIT_MULTITHREADED);
    static const WICBitmapTransformOptions TURNS[] = {WICBitmapTransformRotate0, WICBitmapTransformRotate90, WICBitmapTransformRotate180, WICBitmapTransformRotate270};
    Com<IWICImagingFactory> wic;
    Com<IWICBitmap> all;
    Com<IWICBitmapClipper> part;
    Com<IWICBitmapFlipRotator> up;
    Com<IWICStream> file;
    Com<IWICBitmapEncoder> encoder;
    Com<IWICBitmapFrameEncode> frame;
    Com<IPropertyBag2> how;
    Com<IWICBitmapSource> plain;
    const UINT w = std::max(1u, UINT(float(s.w) / zoom)), h = std::max(1u, UINT(float(s.h) / zoom));
    const WICRect r{INT((s.w - w) / 2), INT((s.h - h) / 2), INT(w), INT(h)};
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    wchar_t name[] = L"ImageQuality";
    PROPBAG2 quality{};
    quality.pstrName = name;
    VARIANT much{};
    much.vt = VT_R4;
    much.fltVal = 0.92f;
    HRESULT hr;
    if (FAILED(hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))
        || FAILED(hr = wic->CreateBitmapFromMemory(s.w, s.h, GUID_WICPixelFormat32bppBGR, s.w * 4, UINT(s.pixels.size()), const_cast<BYTE *>(s.pixels.data()), &all))
        || FAILED(hr = wic->CreateBitmapClipper(&part)) || FAILED(hr = part->Initialize(all.Get(), &r))
        || FAILED(hr = wic->CreateBitmapFlipRotator(&up)) || FAILED(hr = up->Initialize(part.Get(), TURNS[quarters & 3]))
        || FAILED(hr = WICConvertBitmapSource(format, up.Get(), &plain))
        || FAILED(hr = wic->CreateStream(&file)) || FAILED(hr = file->InitializeFromFilename(to.c_str(), GENERIC_WRITE))
        || FAILED(hr = wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) || FAILED(hr = encoder->Initialize(file.Get(), WICBitmapEncoderNoCache))
        || FAILED(hr = encoder->CreateNewFrame(&frame, &how))) return said(hr);
    how->Write(1, &quality, &much);
    if (FAILED(hr = frame->Initialize(how.Get())) || FAILED(hr = frame->SetSize(quarters & 1 ? h : w, quarters & 1 ? w : h)) || FAILED(hr = frame->SetPixelFormat(&format))
        || FAILED(hr = frame->WriteSource(plain.Get(), nullptr)) || FAILED(hr = frame->Commit()) || FAILED(hr = encoder->Commit())) return said(hr);
    return {};
}

// ---- The view

class Camera final : public Doer, public access::Speaks {
public:
    ~Camera() override { std::erase(all(), this); if (eye) eye->stop = true; if (thread.joinable()) thread.detach(); }
    static std::vector<Camera *> &all() { static auto &them = *new std::vector<Camera *>; return them; }
    Camera() { all().push_back(this); }

    void args(Reader a) override {
        keep(a.str());
        const bool on = a.flag(), front = a.flag(), torch = a.flag();
        const float z = a.f32();
        const uint32_t codes = a.u32(), f = a.flag() ? 1 : 0;
        const float closer = std::isfinite(z) ? std::clamp(z, 1.f, 16.f) : 1;
        if (closer != zoom || f != fit) { zoom = closer; fit = f; redraw(); }
        light = torch;
        const bool other = !told || on != wants || (on && (front != wasFront || codes != wasCodes));
        told = true;
        wants = on;
        wasFront = front;
        wasCodes = codes;
        if (other) { end(); if (on) begin(); }
        if (eye) eye->torch = torch;
    }
    void act(uint32_t op, Reader, uint32_t request) override {
        if (op != 11) { reply(request, sys::DONE); return; }
        if (!eye) { reply(request, sys::FAILED, "the camera is not on"); return; }
        if (shown) photo(request); else waiting.push_back(request);
    }
    void gone() override { end(); }
    float reach() override { return 0; }
    void axAbout(uint32_t part, access::About &a) override { if (!part) a.role = access::R_IMAGE; }

    void draw(Draw &d) override {
        if (!shown) return;
        if (!bitmap || made != gfx().generation || fresh) {
            const D2D1_SIZE_U is{shown->w, shown->h};
            if (!bitmap || made != gfx().generation || bitmap->GetPixelSize().width != is.width || bitmap->GetPixelSize().height != is.height) {
                bitmap = nullptr;
                made = gfx().generation;
                const auto how = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
                if (FAILED(d.dc->CreateBitmap(is, shown->pixels.data(), is.width * 4, how, &bitmap))) return;
            } else bitmap->CopyFromMemory(nullptr, shown->pixels.data(), is.width * 4);
            fresh = false;
        }
        const Size box{drawn.w, drawn.h};
        const float w = float(shown->w), h = float(shown->h);
        const int q = quarters(true);
        const Rect to = fitted(q & 1 ? h : w, q & 1 ? w : h, box, fit);
        const float k = to.w / (q & 1 ? h : w) * zoom;
        const Rect seen = fit ? Rect{0, 0, box.w, box.h} : to;
        D2D1_MATRIX_3X2_F was;
        d.dc->GetTransform(&was);
        d.dc->PushAxisAlignedClip(seen.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        // Who looks into a camera at the screen expects a mirror.
        d.dc->SetTransform(D2D1::Matrix3x2F::Translation(-w / 2, -h / 2) * D2D1::Matrix3x2F::Scale(eye && eye->back ? k : -k, k) * D2D1::Matrix3x2F::Rotation(float(q) * 90)
            * D2D1::Matrix3x2F::Translation(box.w / 2, box.h / 2) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
        d.dc->DrawBitmap(bitmap.Get(), D2D1::RectF(0, 0, w, h), 1, D2D1_INTERPOLATION_MODE_LINEAR);
        d.dc->SetTransform(was);
        d.dc->PopAxisAlignedClip();
    }

    /// A picture came from `from`.
    void see(const Eye *from) {
        if (eye.get() != from) return;
        std::shared_ptr<Shot> s;
        { const std::lock_guard hold(eye->one); s = std::exchange(eye->latest, nullptr); }
        eye->waits = false;
        if (!s) return;
        shown = std::move(s);
        fresh = true;
        for (uint32_t request : std::exchange(waiting, {})) photo(request);
        redraw();
    }
    void failed(const Eye *from, const std::string &why) {
        if (eye.get() != from) return;
        refuse(why);
        // The last picture would look as if it went on.
        shown = nullptr;
        bitmap = nullptr;
        eye = nullptr;
        redraw();
        emit(slot, ON_MEDIA_FAIL, 0, why);
    }
    void screenTurned() { screen = -1; if (shown) redraw(); }

private:
    void begin() {
        const uint32_t a = privacy(L"webcam");
        const char *why = a == ALLOW_DENIED || a == ALLOW_RESTRICTED ? REFUSED : ready() ? nullptr : NO_MEDIA;
        if (why) { afterCommit([me = Ref(this), why] { tell(me, ON_MEDIA_FAIL, 0, why); }); return; }
        eye = std::make_shared<Eye>();
        eye->view = Ref(this);
        eye->front = wasFront;
        eye->codes = wasCodes;
        eye->torch = light;
        std::erase_if(eyes(), [](auto &e) { return e.expired(); });
        // Another view may be letting go of the camera, too.
        std::shared_ptr<Eye> before;
        for (auto &e : eyes()) if (auto one = e.lock(); one && one->stop) before = one;
        eyes().push_back(eye);
        if (thread.joinable()) thread.detach();
        thread = std::thread([e = eye, before] {
            e->run(before);
            SetEvent(e->ended.get());
        });
    }
    void end() {
        if (eye) eye->stop = true;
        refuse("the camera is not on");
        eye = nullptr;
        bitmap = nullptr;
        if (std::exchange(shown, nullptr)) redraw();
    }
    void refuse(const std::string &why) { for (uint32_t request : std::exchange(waiting, {})) reply(request, sys::FAILED, why); }
    /// How often the picture has to be turned clockwise to stand upright. A mirror turns the other way round.
    int quarters(bool mirrored) {
        if (!eye || !eye->built) return 0;
        if (screen < 0) screen = turned();
        return eye->back || mirrored ? (4 - screen) % 4 : screen;
    }
    void photo(uint32_t request) {
        sys::aside([request, s = shown, z = zoom, q = quarters(false), to = temp(L"jpg")] {
            const std::string why = develop(*s, z, q, to);
            if (why.empty()) { sys::answer(request, sys::DONE, sys::list({narrow(to)}).b); return; }
            DeleteFileW(to.c_str());
            sys::answer(request, sys::FAILED, "the photo could not be written: " + why);
        });
    }

    bool told = false, wants = false, wasFront = false, light = false, fresh = false;
    uint32_t wasCodes = 0, fit = 1, made = 0;
    float zoom = 1;
    int screen = -1;
    std::shared_ptr<Eye> eye;
    std::shared_ptr<Shot> shown;
    Com<ID2D1Bitmap1> bitmap;
    std::vector<uint32_t> waiting;
    std::thread thread;
};

void Eye::give(std::shared_ptr<Shot> s) {
    { const std::lock_guard hold(one); latest = std::move(s); }
    waits = true;
    post([me = shared_from_this()] { if (Node *n = me->view.get()) static_cast<Camera *>(n)->see(me.get()); });
}
void Eye::fail(std::string why) {
    post([me = shared_from_this(), why = std::move(why)] { if (Node *n = me->view.get()) static_cast<Camera *>(n)->failed(me.get(), why); });
}

VEIN_LOAD {
    onNative("camera", [] { return new Camera; }, [](Reader, float w) { return Size{w, std::round(w * 4 / 3)}; });
    onCall("allow.camera", [](uint32_t request, Reader a) { askPrivacy(request, a.flag(), L"privacy-webcam", [] { return privacy(L"webcam"); }); });
    hooks().message = [](Window &, UINT msg, WPARAM, LPARAM, LRESULT &) {
        if (msg == WM_DISPLAYCHANGE) for (Camera *c : Camera::all()) c->screenTurned();
        return false;
    };
    // The light of the camera goes out with the app.
    atEnd([] {
        for (auto &e : eyes()) if (auto one = e.lock()) one->stop = true;
        for (auto &e : eyes()) if (auto one = e.lock()) WaitForSingleObject(one->ended.get(), 1000);
    });
}

}
}
