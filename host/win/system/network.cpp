// How the computer reaches the network: the state `network`. Windows is asked off the main thread, as it may take its
// time to answer.
#include "network.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <atomic>
#pragma comment(lib, "windowsapp.lib")

namespace vein::sys {

namespace {
using namespace winrt::Windows::Networking::Connectivity;

/// As `Link` of system/socket.blood has them.
enum : uint32_t { UNKNOWN, NO_WAY, WIFI, CELLULAR, WIRED, OTHER };
struct Way { uint32_t link = UNKNOWN; bool expensive = false, constrained = false; };

bool begun, known;
Way way;
Followers &followers() { static auto &all = *new Followers; return all; }

bool reaches(const ConnectionProfile &p) { return p && p.GetNetworkConnectivityLevel() != NetworkConnectivityLevel::None; }
Way found() {
    ConnectionProfile p = NetworkInformation::GetInternetConnectionProfile();
    // A network without the internet is a way too: the server may be on it.
    if (!reaches(p)) {
        p = nullptr;
        for (auto &&one : NetworkInformation::GetConnectionProfiles()) if (reaches(one)) { p = one; break; }
    }
    if (!p) return {NO_WAY};
    Way w{OTHER};
    if (p.IsWwanConnectionProfile()) w.link = CELLULAR;
    else if (p.IsWlanConnectionProfile()) w.link = WIFI;
    else if (auto a = p.NetworkAdapter(); a && a.IanaInterfaceType() == 6) w.link = WIRED; // ethernet
    if (auto c = p.GetConnectionCost()) {
        const auto kind = c.NetworkCostType();
        w.expensive = kind == NetworkCostType::Fixed || kind == NetworkCostType::Variable || c.Roaming();
        w.constrained = c.BackgroundDataUsageRestricted() || c.ApproachingDataLimit() || c.OverDataLimit();
    }
    w.expensive |= w.link == CELLULAR;
    return w;
}
/// Off the main thread.
void look() {
    static std::atomic<uint64_t> looks;
    const uint64_t turn = ++looks;
    Way w;
    try { w = found(); } catch (const winrt::hresult_error &e) { log("the network cannot be asked: 0x%08x", unsigned(e.code())); }
    post([=] {
        // Two may look at once, and the one that began first end last.
        static uint64_t newest;
        if (turn < newest) return;
        newest = turn;
        known = true;
        way = w;
        followers().tell();
    });
}
void begin() {
    if (std::exchange(begun, true)) return;
    aside([] {
        // The threads of the pool come and go: what listens stays only while something holds their apartment.
        CO_MTA_USAGE_COOKIE held;
        CoIncrementMTAUsage(&held);
        try { NetworkInformation::NetworkStatusChanged([](auto &&) { look(); }); }
        catch (const winrt::hresult_error &e) { log("the network does not tell of changes: 0x%08x", unsigned(e.code())); }
        look();
    });
}
}

bool offline() { begin(); return known && way.link == NO_WAY; }

VEIN_LOAD {
    onState("network", []() -> std::optional<Bytes> {
        begin();
        if (!known) return std::nullopt;
        Bytes b;
        b.u32(way.link); b.u32(way.expensive); b.u32(way.constrained);
        b.u32(0); // what the user allows over the cellular network, which only an iPhone tells
        return b;
    }, [](std::function<void()> changed) { return followers().add(std::move(changed)); });
}
}
