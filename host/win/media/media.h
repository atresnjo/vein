// What use/speech.cpp and use/location.cpp need until Blood calls WinRT: what the user allows, and how answers and errors are told.
// media.blood has the same for all that is Blood. media.cpp
#pragma once
#include "../system/system.h"

namespace vein::media {

/// Events, as in the mobile package.
enum : uint32_t { ON_LOCATED = 3450, ON_LOCATE_FAIL, ON_HEARD_START = 3480, ON_HEARD, ON_HEARD_END };
/// What `allow.*` answers, as mobile's `Allowed`.
enum : uint32_t { ALLOW_NOT_ASKED, ALLOW_DENIED, ALLOW_RESTRICTED, ALLOW_GRANTED, ALLOW_LIMITED };

void putDouble(Bytes &b, double n);
void allowed(uint32_t request, uint32_t allowed);
/// What Windows or COM say of an error.
std::string said(HRESULT hr);

/// Whether the user lets programs like this one use the "microphone" or the "location".
uint32_t privacy(const wchar_t *what);
/// Answers an `allow.*` with what `now` says. When `asking` and the user was not asked yet, Windows' page for it opens
/// (`privacy-speech`), and the answer comes once they chose or are back in the app.
void askPrivacy(uint32_t request, bool asking, const wchar_t *page, std::function<uint32_t()> now);

}
