// What script.blood asks of C++, a line each.
#include "core.h"
#include "blood.h"

namespace vein {

extern "C" {

bool VeinWindowShows(const Window *w) { Win *one = w ? winOf(w->hwnd()) : nullptr; return one && one->visible; }

}
}
