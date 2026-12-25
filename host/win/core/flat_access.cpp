// What assistive technology asks of a node, between C++ and Blood: an `About` to fill. A node's `SpeaksCalls`, `ActsCalls` and
// `WordsCalls` are access/speakers.blood's and access/words.blood's. ../blood.h declares it.
#include "../blood.h"

using namespace vein;

static_assert(uint32_t(text::Act::Undo) == 0 && uint32_t(text::Act::SelectAll) == 6);

namespace {
}

namespace vein {
extern "C" {

// A node's `SpeaksCalls` and `ActsCalls` are asked of its object: access/speakers.blood has `VeinPlainSpeaks`, `VeinAnySpeaks`,
// `VeinSpeaks`, `VeinActs` and `VeinAnyActs`.
Node *VeinNodeMake(NodeCalls *calls) { return new BloodNode(calls); }

static std::string access::About::*const TEXTS[] = {&access::About::name, &access::About::value, &access::About::hint, &access::About::more, &access::About::test, &access::About::keys};
void VeinAboutSay(access::About *a, uint32_t what, const char *text, uint64_t length) { if (what < std::size(TEXTS)) (a->*TEXTS[what]).assign(text, length); }
plain::Reader VeinAboutText(const access::About *a, uint32_t what) { return what < std::size(TEXTS) ? lend(a->*TEXTS[what]) : plain::Reader{}; }
access::About *VeinAboutNew() { static access::About a; a = {}; return &a; }

}
}
