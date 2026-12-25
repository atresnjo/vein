// Where the computer is, with Windows' location service: mobile's `locate`, `follow_location` and `allow.location*`.
#include "../media.h"
#include <winrt/Windows.Devices.Geolocation.h>
#include <winrt/Windows.Foundation.h>

#pragma comment(lib, "windowsapp.lib")

namespace vein::media {
namespace {
namespace geo = winrt::Windows::Devices::Geolocation;
using winrt::Windows::Foundation::AsyncStatus;

constexpr const char *REFUSED = "location is not allowed";

uint32_t allowedNow() { return privacy(L"location"); }

/// Has Windows ask the user when it does so for programs, and answers on the main thread.
void askUser(std::function<void(uint32_t)> then) {
    try {
        geo::Geolocator::RequestAccessAsync().Completed([then](auto &&operation, AsyncStatus status) {
            uint32_t a = ALLOW_DENIED;
            if (status == AsyncStatus::Completed) {
                const auto got = operation.GetResults();
                a = got == geo::GeolocationAccessStatus::Allowed ? uint32_t(ALLOW_GRANTED) : got == geo::GeolocationAccessStatus::Denied ? uint32_t(ALLOW_DENIED) : allowedNow();
            }
            post([=] { then(a); });
        });
    } catch (const winrt::hresult_error &) { then(allowedNow()); }
}

float number(const winrt::Windows::Foundation::IReference<double> &n) {
    if (!n) return -1;
    const double v = n.Value();
    return v == v ? float(v) : -1;
}
std::string bytesOf(const geo::Geocoordinate &c) {
    const auto at = c.Point().Position();
    // Without a reference for the height, 0 is all that comes.
    const bool high = c.Point().AltitudeReferenceSystem() != geo::AltitudeReferenceSystem::Unspecified && c.AltitudeAccuracy();
    Bytes b;
    putDouble(b, at.Latitude);
    putDouble(b, at.Longitude);
    b.f32(float(c.Accuracy()));
    b.f32(high ? float(at.Altitude) : -1);
    b.f32(high ? number(c.AltitudeAccuracy()) : -1);
    b.f32(number(c.Heading()));
    b.f32(number(c.Speed()));
    // Counted in tenths of a microsecond since 1601.
    putDouble(b, double(c.Timestamp().time_since_epoch().count()) / 10000 - 11644473600000.0);
    return b.b;
}
geo::Geolocator locator(uint32_t accuracy) {
    geo::Geolocator l;
    if (accuracy == 0) l.DesiredAccuracy(geo::PositionAccuracy::High);
    else l.DesiredAccuracyInMeters(accuracy == 1 ? 10u : accuracy == 2 ? 100u : 1000u);
    return l;
}
std::string words(const winrt::hresult_error &e) { const std::string s = narrow(e.message()); return s.empty() ? said(e.code()) : s; }

void locate(uint32_t request, uint32_t accuracy) {
    askUser([=](uint32_t a) {
        if (a == ALLOW_DENIED || a == ALLOW_RESTRICTED) { reply(request, sys::DENIED, REFUSED); return; }
        try {
            const auto l = locator(accuracy);
            l.GetGeopositionAsync(std::chrono::minutes(1), std::chrono::seconds(30)).Completed([l, request](auto &&operation, AsyncStatus status) {
                try {
                    if (status == AsyncStatus::Canceled) sys::answer(request, sys::CANCELLED);
                    else sys::answer(request, sys::DONE, bytesOf(operation.GetResults().Coordinate()));
                } catch (const winrt::hresult_error &e) {
                    sys::answer(request, e.code() == E_ACCESSDENIED ? sys::DENIED : e.code() == HRESULT_FROM_WIN32(WAIT_TIMEOUT) || e.code() == HRESULT_FROM_WIN32(ERROR_TIMEOUT) ? sys::TIMED_OUT : sys::FAILED, words(e));
                }
            });
        } catch (const winrt::hresult_error &e) { reply(request, sys::FAILED, words(e)); }
    });
}

/// Follows the place for one listener, for as long as there is a hold on it.
struct Follow : std::enable_shared_from_this<Follow> {
    uint32_t slot = 0; // 0 once nobody listens
    geo::Geolocator from{nullptr};
    winrt::event_token moved{}, changed{};
    bool failed = false;

    void send(uint32_t code, std::string body) {
        post([me = weak_from_this(), code, body = std::move(body)] {
            const auto f = me.lock();
            if (!f || !f->slot) return;
            if (code == ON_LOCATED) f->failed = false; else if (std::exchange(f->failed, true)) return;
            emit(f->slot, code, 0, body);
        });
    }
    void begin(uint32_t accuracy, float meters) {
        try {
            from = locator(accuracy);
            // One of the two has to be said, or Windows tells of nothing.
            if (meters > 0) from.MovementThreshold(meters); else from.ReportInterval(1000);
            // Neither holds this one: they come on threads of Windows', also while it is let go.
            changed = from.StatusChanged([me = weak_from_this()](auto &&, const geo::StatusChangedEventArgs &e) {
                const auto f = me.lock();
                if (!f) return;
                if (e.Status() == geo::PositionStatus::Disabled) f->send(ON_LOCATE_FAIL, REFUSED);
                else if (e.Status() == geo::PositionStatus::NotAvailable) f->send(ON_LOCATE_FAIL, "this computer cannot tell where it is");
            });
            moved = from.PositionChanged([me = weak_from_this()](auto &&, const geo::PositionChangedEventArgs &e) {
                if (const auto f = me.lock()) f->send(ON_LOCATED, bytesOf(e.Position().Coordinate()));
            });
        } catch (const winrt::hresult_error &e) { send(ON_LOCATE_FAIL, words(e)); }
    }
    void end() {
        slot = 0;
        if (!from) return;
        try {
            if (moved) from.PositionChanged(moved);
            if (changed) from.StatusChanged(changed);
        } catch (const winrt::hresult_error &) {}
        from = nullptr;
    }
};

VEIN_LOAD {
    for (const char *name : {"allow.location", "allow.location_always"})
        onCall(name, [](uint32_t request, Reader a) {
            const uint32_t is = allowedNow();
            // Only Windows knows what it would ask; what it has written down may say "granted" before that.
            if (a.flag() && is != ALLOW_DENIED && is != ALLOW_RESTRICTED) askUser([request](uint32_t now) { allowed(request, now); });
            else allowed(request, is);
        });
    onCall("mobile.locate", [](uint32_t request, Reader a) { locate(request, a.u32()); });
    onSource("mobile.location", [](uint32_t slot, Reader a) -> Stop {
        auto f = std::make_shared<Follow>();
        f->slot = slot;
        const uint32_t accuracy = a.u32();
        const float meters = a.f32();
        askUser([f, accuracy, meters](uint32_t is) {
            if (!f->slot) return;
            if (is == ALLOW_DENIED || is == ALLOW_RESTRICTED) f->send(ON_LOCATE_FAIL, REFUSED);
            else f->begin(accuracy, meters);
        });
        return [f] { f->end(); };
    });
}

}
}
