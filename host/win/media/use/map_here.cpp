// Where the user is, for map_view.blood: what the map needs of WinRT, which Blood cannot call yet. Once it can, this file goes, with its
// two functions in ../blood.h.
#include "../blood.h"
#include <winrt/Windows.Devices.Geolocation.h>
#include <winrt/Windows.Foundation.h>
#include <map>

#pragma comment(lib, "windowsapp.lib")

namespace vein {
namespace {
namespace geo = winrt::Windows::Devices::Geolocation;

struct Watch {
    void (*f)(double, double, double, IUnknown *);
    Com<IUnknown> data;
    geo::Geolocator from{nullptr};
    winrt::event_token moved{};
};
std::map<uint64_t, std::shared_ptr<Watch>> &watches() { static auto &all = *new std::map<uint64_t, std::shared_ptr<Watch>>; return all; }
}

extern "C" uint64_t VeinMapHere(void (*f)(double, double, double, IUnknown *), IUnknown *data) {
    static uint64_t last = 0;
    const auto w = std::make_shared<Watch>();
    w->f = f;
    w->data = data;
    try {
        w->from = geo::Geolocator();
        w->from.DesiredAccuracy(geo::PositionAccuracy::High);
        w->from.ReportInterval(1000);
        // It comes on a thread of WinRT's, which must not be the one to end the watch: it holds it weakly.
        w->moved = w->from.PositionChanged([me = std::weak_ptr(w)](auto &&, const geo::PositionChangedEventArgs &e) {
            try {
                const auto c = e.Position().Coordinate();
                const auto at = c.Point().Position();
                post([me, lat = at.Latitude, lon = at.Longitude, unsure = c.Accuracy()] { if (const auto w = me.lock()) w->f(lat, lon, unsure, w->data.Get()); });
            } catch (const winrt::hresult_error &) {}
        });
    } catch (const winrt::hresult_error &) { return 0; }
    watches()[++last] = w;
    return last;
}
extern "C" void VeinMapHereEnd(uint64_t id) {
    const auto at = watches().find(id);
    if (at == watches().end()) return;
    const auto w = std::move(at->second);
    watches().erase(at);
    try { w->from.PositionChanged(w->moved); } catch (const winrt::hresult_error &) {}
}
}
