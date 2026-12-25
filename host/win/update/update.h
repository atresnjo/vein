// Updates of an app, and what makes it an installed one. update.cpp fetches and installs them, trust.blood looks at signatures,
// setup.cpp is what the installer and Windows' settings start the program for.
#pragma once
#include "../system/system.h"
#include "../blood.h"

extern "C" {
uint32_t VeinUpdateSigner(const wchar_t *path, uint64_t units, vein::OutWide *name, vein::OutWide *firm, vein::OutWide *country);
bool VeinUpdateByOurMaker(const wchar_t *path, uint64_t units);
}

namespace vein::update {

/// Who signed a program, as Windows sees it. `UNSIGNED` has no signature; `REFUSED` has one that does not hold.
enum Trust { UNSIGNED, REFUSED, TRUSTED };
struct Signer {
    Trust trust = UNSIGNED;
    std::wstring name, firm, country;
    bool operator==(const Signer &) const = default;
};
inline Signer signerOf(const std::wstring &program) {
    Signer s;
    s.trust = Trust(VeinUpdateSigner(program.data(), program.size(), out(s.name), out(s.firm), out(s.country)));
    return s;
}
/// Whether the program at `path` may take the place of this one: it is signed by the same maker. When this one has no
/// signature it may have none either; the signature of the feed is what counts then.
inline bool byOurMaker(const std::wstring &path) { return VeinUpdateByOurMaker(path.data(), path.size()); }

/// Has Windows show the version of an app that was installed and then updated itself. Off the main thread.
void refreshSetup();

}
