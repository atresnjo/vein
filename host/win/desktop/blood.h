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

// status
/// Opens the entries of a menu as desktop/menu.blood writes them, at `anchor` in pixels of the screen, on `side` of it (0 below,
/// 1 above). `chosen` hears the number of an item of the app's, `closed` that the menu is gone, with `data`, which is held until
/// the menu is gone. False when there is nothing in it. overlay/menu.h
bool VeinMenuShow(const uint8_t *entries, uint64_t length, const RECT *anchor, uint32_t side, bool byKey, void (*chosen)(IUnknown *data, uint32_t n),
                  void (*closed)(IUnknown *data), IUnknown *data);
/// Other entries in the menu that is open, as `VeinMenuShow` takes them.
void VeinMenuChange(const uint8_t *entries, uint64_t length, void (*chosen)(IUnknown *data, uint32_t n), IUnknown *data);
/// Whether one is open is `VeinMenuOpen` of touch/blood.h.
void VeinMenuClose();
/// The pointer, as an anchor.
RECT VeinMenuAtPointer();
/// A symbol by the Mac's name, in the middle of `box`. picture/picture.h
void VeinDrawSymbol(Draw *d, const char *name, uint64_t length, const Rect *box, float size, uint32_t weight, const D2D1_COLOR_F *ink, bool mirrored);

// registry
/// It was installed as a package (MSIX). app.cpp
bool VeinPackaged();

}
}
