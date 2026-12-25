// What the terminal uses of parts that are C++ still, where host/win/blood.h and host/win/code/blood.h have nothing for it.
#pragma once
#include "../blood.h"

namespace vein {

// ---- The terminal and assistive technology

/// How a stretch of a text looks: what `access::Type` has of it.
struct LooksGiven {
    float size;      // in points as Blood has them
    uint32_t weight; // 400 is regular
    bool italic, underlined, struck;
    VeinColor fg, bg;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// For `WordsCalls::type`: fills what it is given.
void VeinTypeLooks(access::Type *type, const char *family, uint64_t length, const LooksGiven *looks);
/// As `VeinPutWide`, of a text that is UTF-16 already.
void VeinPutUnits(OutWide *o, const wchar_t *text, uint64_t units);
}
#pragma clang diagnostic pop
}
