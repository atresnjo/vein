// Misspelled words, found by Windows' own checker in the language of the keyboard. On the UI thread.
#pragma once
#include "../host.h"
#include <utility>

namespace vein::text {
/// Looks through a text on another thread; `done` hears later where words are misspelled, from and length in UTF-16.
void spell(std::wstring text, std::function<void(std::vector<std::pair<uint32_t, uint32_t>>)> done);
/// What the word may have been meant to be, the likeliest first.
std::vector<std::wstring> corrections(const std::wstring &word);
/// Adds a word to the user's dictionary.
void learn(const std::wstring &word);
}
