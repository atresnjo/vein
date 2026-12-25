// What the rich editor uses of parts that are C++ still, where host/win/blood.h and host/win/code/blood.h have nothing for it.
#pragma once
#include "../blood.h"
#include "../drop/clipboard.h"

namespace vein {

// ---- The editor's node

/// How a stretch of the text looks, for `WordsCalls::type`: what `access::Type` has besides texts. `size` is in points as Blood has
/// them, `heading` the level of one.
struct RichType { float size; uint32_t weight, heading; bool mono, italic, underlined, struck, bullet, misspelled; VeinColor fg, bg; };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// The font is the first of `families` there is.
void VeinRichType(access::Type *type, const RichType *how, const char *families, uint64_t familiesLength, const char *link, uint64_t linkLength);
/// What the node says of itself is something else now.
void VeinSaysChanged(Node *n);
/// Shows where a link goes after a moment, a title after a line break; "" and no node for none.
void VeinShowLink(Node *n, const char *link, uint64_t length);

/// Looks through a text on another thread. `found` gets it again, with how many words are misspelled, and the place and the length of
/// each.
void VeinSpell(const wchar_t *text, uint64_t units, void (*found)(IUnknown *data, const wchar_t *text, uint64_t units, plain::Reader words), IUnknown *data);
/// A list, the likeliest first.
plain::Reader VeinCorrections(const wchar_t *word, uint64_t units);
void VeinLearn(const wchar_t *word, uint64_t units);

/// The code page of a font's charset in RTF, 0 for none.
uint32_t VeinCodePage(uint32_t charset);
/// Copies a text, HTML, and `own` under the name `kind`, and answers a request with how that went, if there is one.
void VeinRichCopy(uint32_t request, const char *text, uint64_t length, const char *html, uint64_t htmlLength, const char *kind, uint64_t kindLength,
                  const char *own, uint64_t ownLength);
/// Whether the clipboard has something of a type. That can be asked without opening it.
bool VeinBoardHas(const char *kind, uint64_t length);
bool VeinHeldHasPicture(board::Held *what);
/// The picture there is, or null. The caller releases it, and may keep it when `what` is gone.
IUnknown *VeinHeldPicture(board::Held *what);
/// Writes such a picture on another thread into a file with that name, in a folder of its own. `then` hears its path, "" when that
/// failed.
void VeinKeepPicture(IUnknown *picture, const char *name, uint64_t length, void (*then)(IUnknown *data, plain::Reader path), IUnknown *data);
}
#pragma clang diagnostic pop
}
