// The C++ side of what monitor.blood uses in blood.h.
#include "blood.h"
#include "core.h"
#include <dwmapi.h>
#include <psapi.h>
#pragma comment(lib, "dwmapi.lib")

using namespace vein;

extern "C" {
plain::Reader VeinVariable(const char *name, uint64_t length) { return lend(variable(std::string(name, length).c_str())); }
uint64_t VeinNodeCount() { return nodeCount(); }
uint64_t VeinFootprint() {
    PROCESS_MEMORY_COUNTERS_EX2 m{};
    m.cb = sizeof m;
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&m), sizeof m)) return m.PrivateWorkingSetSize;
    PROCESS_MEMORY_COUNTERS_EX old{};
    old.cb = sizeof old;
    return GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&old), sizeof old) ? old.PrivateUsage : 0;
}
double VeinRefreshes() {
    DWM_TIMING_INFO t{};
    t.cbSize = sizeof t;
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &t)) && t.rateRefresh.uiNumerator && t.rateRefresh.uiDenominator) return double(t.rateRefresh.uiNumerator) / t.rateRefresh.uiDenominator;
    return 0;
}
}
