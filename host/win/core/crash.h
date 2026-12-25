// What the rest of the host asks of crash.cpp, in C++ and in Blood. Nothing else of the host is in here, for crash.cpp includes it.
#pragma once
#include <cstdint>

extern "C" {
/// From here on a crash leaves a report in `folder`. `name` is the app's, `about` what a report says of the app in its first line.
void VeinCrashReports(const char *folder, uint64_t folderLength, const char *name, uint64_t nameLength, const char *about, uint64_t aboutLength);
/// Ends the app after saying why, with a report.
[[noreturn]] void VeinHalt(const uint8_t *text, uint64_t length);
/// Where a trap in the host's Blood ends; tools/windows/host.pl leads it here.
[[noreturn]] void VeinTrapped(const char *message);
}
