// What the Blood of access/ uses of the C++ besides what ../blood.h has. flat.cpp beside has the bodies.
#pragma once
#include "../blood.h"

namespace vein {

// ---- access

/// What the elements and the ranges of text that access/*.blood makes answer to, and nothing else: one that UI Automation
/// hands back is known by it as ours.
MIDL_INTERFACE("7d1c5e52-3b0e-4d0a-9c41-52e60fa37b18") AccessElementCalls : public IUnknown {};
MIDL_INTERFACE("2f6a9d0b-81c4-4e7f-b05d-1e94c8266a3d") AccessRangeCalls : public IUnknown {};

/// What `access::Words::type` says of a place but its family, and the range it holds for.
struct AccessType { uint32_t at, length; float size; uint32_t weight, heading; VeinColor fg, bg; bool italic, underlined, struck, bullet, misspelled; };

/// What `access::Type` has besides texts: how a stretch of words looks, for `WordsCalls::type`. `size` is in points as Blood has them.
struct LetterLooks { float size; uint32_t weight, heading; bool italic, underlined, struck, bullet, misspelled; VeinColor fg, bg; };

extern "C" {
/// Fills what `WordsCalls::type` is given, with the name of the font and where a link goes.
void VeinAccessLooks(access::Type *type, const LetterLooks *how, const char *family, uint64_t length, const char *link, uint64_t linkLength);
/// For `WordsCalls::slice`: as `VeinPutWide`, of a text that is UTF-16 already.
void VeinPutUnits(OutWide *o, const wchar_t *text, uint64_t units);
/// What `axPieces` of a node or its part answers, 16 bytes each: the part, 4 bytes of nothing, the node.
plain::Reader VeinAccessPieces(Node *n, uint32_t part);
/// The UTF-16 units of a range of words, and the rectangles of its lines, four floats each.
plain::Reader VeinAccessSlice(access::Words *w, uint32_t at, uint32_t length);
plain::Reader VeinAccessRects(access::Words *w, uint32_t at, uint32_t length);
/// How words look at a place and how far that goes. The family comes back, in UTF-16 units.
plain::Reader VeinAccessType(access::Words *w, uint32_t at, AccessType *seen);
/// An `About` of its own to ask a node with, for as long as what it says may ask another one: `VeinAboutNew` has one for
/// all. `VeinAccessAboutFree` lets it go.
access::About *VeinAccessAboutMake();
void VeinAccessAboutFree(access::About *a);
/// The values of `s` into `a`, whose texts `VeinAboutSay` gives.
void VeinAccessTake(access::About *a, const Says *s);
/// `f` runs on the UI thread when the user's settings or the system's colors change, as `sys::onMessage` hears it.
void VeinAccessHearSettings(void (*f)());
}
}
