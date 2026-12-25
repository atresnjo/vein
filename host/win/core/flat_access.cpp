// What C++ makes of a node made in Blood. What it says, its Edit menu and its words are access/speakers.blood's, about.blood's and
// words.blood's. ../blood.h declares it.
#include "../blood.h"

using namespace vein;

static_assert(uint32_t(text::Act::Undo) == 0 && uint32_t(text::Act::SelectAll) == 6);

namespace vein {
extern "C" {

// A node's `SpeaksCalls` and `ActsCalls` are asked of its object: access/speakers.blood has `VeinPlainSpeaks`, `VeinAnySpeaks`,
// `VeinSpeaks`, `VeinActs` and `VeinAnyActs`.
Node *VeinNodeMake(NodeCalls *calls) { return new BloodNode(calls); }

}
}
