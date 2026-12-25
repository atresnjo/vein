// The C++ side of blood.h: calling one who hears the ear in C's way.
#include "blood.h"

namespace vein {
extern "C" bool VeinEarCall(uint64_t f, WPARAM wp, LPARAM lp, LRESULT *result) { return reinterpret_cast<bool (*)(WPARAM, LPARAM, LRESULT *)>(f)(wp, lp, result); }
}
