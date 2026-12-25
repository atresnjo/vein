// What the Blood here uses of texts, pictures and symbols, which are C++ still.
#pragma once
#include "../blood.h"

namespace vein {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// One line of words, set as the texts around it are, with an ellipsis where it is wider than `most`. Without `families` it is the app's
/// own font. `base` hears how far down it stands. Null where it cannot be set; the caller releases it.
IDWriteTextLayout *VeinArtWords(const char *words, uint64_t length, const char *families, uint64_t familiesLength, float size, uint32_t weight, bool mono, float most, float *base);
/// How large a symbol is with letters of `size` points around it. Drawing goes through `dc`, with the transform it has.
plain::Size VeinArtSymbolSize(const char *name, uint64_t length, float size);
void VeinArtSymbol(Draw *d, ID2D1DeviceContext *dc, const char *name, uint64_t length, plain::Rect box, float size, const D2D1_COLOR_F *ink);
/// The pictures of one drawing, loaded while others are drawn: the node is drawn again when one has come. The caller releases it.
IUnknown *VeinArtPictures(Node *n);
/// Draws a picture stretched into `to`. `source` is what `put_src` of vein/image.blood writes. Without `pictures` it waits for it.
void VeinArtPicture(Draw *d, ID2D1DeviceContext *dc, const char *source, uint64_t length, plain::Rect to, IUnknown *pictures);
}
#pragma clang diagnostic pop
}
