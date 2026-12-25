// What the core's Blood uses of the core's C++, which ../blood.h does not have. The functions are in flat_*.cpp beside it.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

/// Of the environment, UTF-8; empty when there is none.
plain::Reader VeinVariable(const char *name, uint64_t length);
/// How many nodes there are.
uint64_t VeinNodeCount();
/// For the performance monitor: what the Task Manager shows as the app's memory, and the screen's refreshes a second, 0
/// unknown. C++ until Blood can have the structs: DWM_TIMING_INFO is packed, and PROCESS_MEMORY_COUNTERS_EX2 goes where the
/// smaller PROCESS_MEMORY_COUNTERS is declared.
uint64_t VeinFootprint();
double VeinRefreshes();

}
}
