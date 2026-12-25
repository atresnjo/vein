// What camera.blood needs of WinRT, for which Blood has no bridge yet, and nothing else: which way each camera looks, and the
// scanner that Windows has in software, which reads codes through a camera. ../blood.h declares these functions and says what
// they do; only camera.blood calls them. They wait, so none is for the main thread, and each needs COM.
#include "../blood.h"
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.PointOfService.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>

#pragma comment(lib, "windowsapp.lib")

namespace vein {
namespace {
namespace found = winrt::Windows::Devices::Enumeration;
namespace pos = winrt::Windows::Devices::PointOfService;

struct Scanner { pos::BarcodeScanner from{nullptr}; pos::ClaimedBarcodeScanner claim{nullptr}; };
Scanner &at(uint64_t scanner) { return *reinterpret_cast<Scanner *>(scanner); }

/// Runs `f`; what it throws becomes an HRESULT.
template <class F> int32_t tried(F &&f) { try { return f(); } catch (...) { return winrt::to_hresult(); } }
}

extern "C" plain::Reader VeinCameras(int32_t *hr) {
    Bytes b;
    *hr = tried([&] {
        for (const auto &d : found::DeviceInformation::FindAllAsync(found::DeviceClass::VideoCapture).get()) {
            if (!d.IsEnabled()) continue;
            const auto where = d.EnclosureLocation();
            b.str(narrow(d.Id()));
            b.u32(uint32_t(where ? where.Panel() : found::Panel::Unknown));
            b.u32(d.IsDefault());
        }
        return S_OK;
    });
    return lend(std::move(b.b));
}

extern "C" uint64_t VeinScannerFind(const char *camera, uint64_t length, int32_t *hr) {
    uint64_t scanner = 0;
    *hr = tried([&] {
        const std::wstring id = wide({camera, length});
        for (const auto &d : found::DeviceInformation::FindAllAsync(pos::BarcodeScanner::GetDeviceSelector(pos::PosConnectionTypes::Local)).get()) {
            const auto one = pos::BarcodeScanner::FromIdAsync(d.Id()).get();
            if (one && !_wcsicmp(one.VideoDeviceId().c_str(), id.c_str())) { scanner = reinterpret_cast<uint64_t>(new Scanner{one}); break; }
        }
        return S_OK;
    });
    return scanner;
}
extern "C" plain::Reader VeinScannerKinds(uint64_t scanner, int32_t *hr) {
    using S = pos::BarcodeSymbologies;
    Bytes b;
    *hr = tried([&] {
        for (uint32_t one : {S::Qr(), S::Ean13(), S::Ean8(), S::Upce(), S::Code128(), S::Code39(), S::Code93(), S::Pdf417(), S::Aztec(), S::DataMatrix(), S::TfInd(), S::Upca()}) b.u32(one);
        for (uint32_t one : at(scanner).from.GetSupportedSymbologiesAsync().get()) b.u32(one);
        return S_OK;
    });
    return lend(std::move(b.b));
}
extern "C" int32_t VeinScannerStart(uint64_t scanner, const uint32_t *kinds, uint64_t count, void (*read)(uint32_t, plain::Reader, IUnknown *), IUnknown *data) {
    return tried([&]() -> int32_t {
        Scanner &s = at(scanner);
        const std::vector<uint32_t> wanted(kinds, kinds + count);
        s.claim = s.from.ClaimScannerAsync().get();
        if (!s.claim) return S_FALSE;
        s.claim.IsDecodeDataEnabled(true);
        s.claim.IsDisabledOnDataReceived(false);
        s.claim.SetActiveSymbologiesAsync(winrt::single_threaded_vector(std::vector(wanted))).get();
        // The last digit is a part of the number, as it is printed.
        for (uint32_t one : wanted) tried([&] {
            const auto how = s.claim.GetSymbologyAttributesAsync(one).get();
            if (!how || !how.IsCheckDigitTransmissionSupported() || how.IsCheckDigitTransmissionEnabled()) return S_OK;
            how.IsCheckDigitTransmissionEnabled(true);
            s.claim.SetSymbologyAttributesAsync(one, how).get();
            return S_OK;
        });
        s.claim.DataReceived([read, data = Com<IUnknown>(data)](auto &&, const pos::BarcodeScannerDataReceivedEventArgs &a) {
            tried([&] {
                const auto label = a.Report().ScanDataLabel();
                const uint8_t *from = label ? label.data() : nullptr;
                read(a.Report().ScanDataType(), {from, from + (label ? label.Length() : 0)}, data.Get());
                return S_OK;
            });
        });
        // Another app may ask for it; this one is still looking.
        s.claim.ReleaseDeviceRequested([](auto &&, const pos::ClaimedBarcodeScanner &c) { tried([&] { c.RetainDevice(); return S_OK; }); });
        s.claim.EnableAsync().get();
        s.claim.StartSoftwareTriggerAsync().get();
        return S_OK;
    });
}
extern "C" void VeinScannerClose(uint64_t scanner) {
    const std::unique_ptr<Scanner> s(&at(scanner));
    tried([&] { if (s->claim) { s->claim.StopSoftwareTriggerAsync().get(); s->claim.Close(); } return S_OK; });
    tried([&] { s->from.Close(); return S_OK; });
}
}
