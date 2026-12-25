// What the Blood of access/ declares for C++ besides what ../blood.h has.
#pragma once
#include "../blood.h"

namespace vein {

// ---- access

/// What the elements and the ranges of text that access/*.blood makes answer to, and nothing else: one that UI Automation
/// hands back is known by it as ours.
MIDL_INTERFACE("7d1c5e52-3b0e-4d0a-9c41-52e60fa37b18") AccessElementCalls : public IUnknown {};
MIDL_INTERFACE("2f6a9d0b-81c4-4e7f-b05d-1e94c8266a3d") AccessRangeCalls : public IUnknown {};

extern "C" {
/// What `axPieces` of `s`, a node's own, answers of it or its part, 16 bytes each: the part, 4 bytes of nothing, the node.
/// speakers.blood's, until it asks again.
plain::Reader VeinAccessPieces(SpeaksCalls *s, Node *n, uint32_t part);
}
}
