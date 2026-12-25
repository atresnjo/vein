// Misspelled words, found by Windows' own checker in the language of the keyboard. On the UI thread. spell.blood has it.
#pragma once
#include "blood_fonts.h"
#include <atomic>
#include <utility>

namespace vein::text {
/// Who hears what `spell` found. Blood holds it, so it ends on the UI thread, after `done`.
struct SpellHeard final : SpellCalls {
    explicit SpellHeard(std::function<void(std::vector<std::pair<uint32_t, uint32_t>>)> f) : done(std::move(f)) {}
    std::function<void(std::vector<std::pair<uint32_t, uint32_t>>)> done;
    std::atomic<ULONG> count{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override { *o = iid == __uuidof(IUnknown) || iid == __uuidof(SpellCalls) ? this : nullptr; if (*o) AddRef(); return *o ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --count; if (!n) delete this; return n; }
    void STDMETHODCALLTYPE found(const uint32_t *spans, uint64_t n) override {
        std::vector<std::pair<uint32_t, uint32_t>> all;
        for (uint64_t i = 0; i + 1 < n; i += 2) all.emplace_back(spans[i], spans[i + 1]);
        done(std::move(all));
    }
};
extern "C" {
/// Takes over the reference to `who`, which hears later on the UI thread.
void VeinSpell(const wchar_t *text, uint64_t units, SpellCalls *who);
/// A list, as `Reader::str` reads it after the count.
void VeinSpellCorrections(const wchar_t *word, uint64_t units, OutText *out);
void VeinSpellLearn(const wchar_t *word, uint64_t units);
}

/// Looks through a text on another thread; `done` hears later where words are misspelled, from and length in UTF-16.
inline void spell(std::wstring text, std::function<void(std::vector<std::pair<uint32_t, uint32_t>>)> done) { VeinSpell(text.data(), text.size(), new SpellHeard(std::move(done))); }
/// What the word may have been meant to be, the likeliest first.
inline std::vector<std::wstring> corrections(const std::wstring &word) {
    std::string list;
    VeinSpellCorrections(word.data(), word.size(), out(list));
    Reader r{reinterpret_cast<const uint8_t *>(list.data()), reinterpret_cast<const uint8_t *>(list.data() + list.size())};
    std::vector<std::wstring> all(r.u32());
    for (auto &one : all) one = wide(r.str());
    return all;
}
/// Adds a word to the user's dictionary.
inline void learn(const std::wstring &word) { VeinSpellLearn(word.data(), word.size()); }
}
