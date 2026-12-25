// What the Blood of this folder uses of its C++.
#pragma once
#include "../blood.h"

namespace vein {
extern "C" {

// icon
/// The pixels of what `draw` paints into `side` points each way, a pixel a point, on nothing: their width and height, then their
/// rows, premultiplied blue, green, red and alpha. A width of 0 when nothing was painted. `data` is lent for the call. Until the
/// next call.
plain::Reader VeinPixelsDrawn(int32_t side, void (*draw)(Draw *d, IUnknown *data), IUnknown *data);
/// The same of a picture in a file, at most `longest` pixels each way; with a width and height of 0 the reason follows.
plain::Reader VeinPixelsOfFile(const char *path, uint64_t length, uint32_t longest);

// registry
/// It was installed as a package (MSIX). app.cpp
bool VeinPackaged();

// notices: system/notices_win.blood
/// `desk::toFront`, `shows` and `openedAgain` of desktop.h.
void VeinToFront();
bool VeinShows();
void VeinOpenedAgain();

// updates
/// Starts this program again, to go on when this one ended. app.cpp
bool VeinStartNext();

}
}
