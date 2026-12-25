// What the Blood of access/ uses of the C++ besides what ../blood.h has. flat.cpp beside has the bodies.
#pragma once
#include "../blood.h"

namespace vein {

// ---- access

/// What the elements and the ranges of text that access/*.blood makes answer to, and nothing else: one that UI Automation
/// hands back is known by it as ours.
MIDL_INTERFACE("7d1c5e52-3b0e-4d0a-9c41-52e60fa37b18") AccessElementCalls : public IUnknown {};
MIDL_INTERFACE("2f6a9d0b-81c4-4e7f-b05d-1e94c8266a3d") AccessRangeCalls : public IUnknown {};

extern "C" {
/// What `axPieces` of `s`, a node's own, answers of it or its part, 16 bytes each: the part, 4 bytes of nothing, the node. While
/// what it answers into is a C++ vector (`OutPieces`, `VeinPutPiece`).
plain::Reader VeinAccessPieces(SpeaksCalls *s, Node *n, uint32_t part);
/// An `About` of its own to ask a node with, for as long as what it says may ask another one: `VeinAboutNew` has one for
/// all. `VeinAccessAboutFree` lets it go.
access::About *VeinAccessAboutMake();
void VeinAccessAboutFree(access::About *a);
}
}
