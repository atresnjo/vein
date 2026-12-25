// Updates of an app, and what makes it an installed one. update.cpp fetches and installs them, trust.cpp looks at signatures,
// setup.cpp is what the installer and Windows' settings start the program for.
#pragma once
#include "../system/system.h"

namespace vein::update {

/// Who signed a program, as Windows sees it. `UNSIGNED` has no signature; `REFUSED` has one that does not hold.
enum Trust { UNSIGNED, REFUSED, TRUSTED };
struct Signer {
    Trust trust = UNSIGNED;
    std::wstring name, firm, country;
    bool operator==(const Signer &) const = default;
};
Signer signerOf(const std::wstring &program);
/// Whether the program at `path` may take the place of this one: it is signed by the same maker. When this one has no
/// signature it may have none either; the signature of the feed is what counts then.
bool byOurMaker(const std::wstring &path);

/// Has Windows show the version of an app that was installed and then updated itself. Off the main thread.
void refreshSetup();

}
