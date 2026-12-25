// The app's look, languages and life are app.blood. This is what it uses in blood.h, and host.h's functions for languages and
// Reduce Motion, a line each.
#include "blood.h"
#include "core.h"

namespace vein {
extern "C" {
// Exports of app.blood that only these call. VeinReduceMotion and VeinSpeaksIn are in ../blood.h.
void VeinAppLanguage(OutText *out);
void VeinAppLocale(OutText *out);
void VeinAppLanguages(OutText *out);
}
}

using namespace vein;

extern "C" {
void VeinRedrawAll() { redrawAll(); }
void VeinTitleBarsFollow() { titleBarsFollow(); }
}

namespace vein {
bool reduceMotion() { return VeinReduceMotion(); }
uint32_t speaks() { return VeinSpeaksIn(); }
/// Read from Blood at each call, into a copy for each thread, which the reference refers to until the next call there.
const std::string &language() { thread_local std::string now; VeinAppLanguage(out(now)); return now; }
std::string localeTag() { std::string s; VeinAppLocale(out(s)); return s; }
std::vector<std::string> languages() {
    std::string b;
    VeinAppLanguages(out(b));
    Reader r{reinterpret_cast<const uint8_t *>(b.data()), reinterpret_cast<const uint8_t *>(b.data()) + b.size()};
    std::vector<std::string> all;
    for (uint32_t n = r.u32(); n; n--) all.emplace_back(r.str());
    return all;
}
}
