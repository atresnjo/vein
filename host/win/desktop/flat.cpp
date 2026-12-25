// The C++ side of blood.h.
#include "blood.h"
#include "desktop.h"

namespace vein {

// taskbar
extern "C" HICON VeinIconDrawn(int32_t side, void (*draw)(Draw *, IUnknown *), IUnknown *data) {
    return desk::iconDrawn(side, [&](Draw &d) { draw(&d, data); });
}
extern "C" void VeinLettersIn(Draw *d, const char *text, uint64_t n, const Rect *box, float size, const D2D1_COLOR_F *ink) {
    desk::lettersIn(*d, wide({text, n}), *box, size, *ink);
}

// updates and the installation
extern "C" bool VeinPackaged() { return desk::packaged(); }
extern "C" bool VeinStartNext() { return desk::startNext(); }
extern "C" void VeinRegOpens() { desk::regOpens(); }
extern "C" HICON VeinIconOfApp(int32_t side) { return desk::iconOfApp(side); }

// notices
extern "C" void VeinToFront() { desk::toFront(); }
extern "C" bool VeinShows() { return desk::shows(); }
extern "C" void VeinOpenedAgain() { desk::openedAgain(); }
extern "C" bool VeinIconToFile(int32_t side, const char *path, uint64_t n) { return desk::iconToFile(side, wide({path, n})); }

}
