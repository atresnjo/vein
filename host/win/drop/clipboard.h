// The clipboard for the C++ there is: board.blood has it. It goes with text/acts.cpp and text/field.cpp.
#pragma once
#include "blood.h"
#include <optional>

extern "C" {
bool VeinBoardHasText();
bool VeinBoardOpen();
bool VeinHeldHas(vein::board::Held *what, const char *kind, uint64_t length);
bool VeinHeldText(vein::board::Held *what, vein::OutText *out);
bool VeinHeldData(vein::board::Held *what, const char *kind, uint64_t length, vein::OutText *out);
void VeinHeldFiles(vein::board::Held *what, vein::OutText *out);
}

namespace vein::board {

/// Whether there is text, found without reading it: whether to offer Paste.
inline bool hasText() { return VeinBoardHasText(); }

/// What is on the clipboard or in a drag, by the names of types that every system has. It is never made: its address says which.
class Held {
public:
    Held() = delete;
    bool has(std::string_view kind) { return VeinHeldHas(this, kind.data(), kind.size()); }
    std::optional<std::string> text() { std::string s; return VeinHeldText(this, out(s)) ? std::optional(std::move(s)) : std::nullopt; }
    std::optional<std::string> data(std::string_view kind) { std::string s; return VeinHeldData(this, kind.data(), kind.size(), out(s)) ? std::optional(std::move(s)) : std::nullopt; }
    std::vector<std::string> files() {
        std::vector<std::string> all;
        std::string s;
        VeinHeldFiles(this, out(s));
        for (size_t at = 0, to; at < s.size(); at = to + 1) { to = std::min(s.find('\n', at), s.size()); all.push_back(s.substr(at, to - at)); }
        return all;
    }
};
/// The clipboard, open for as long as this lives: for no longer than reading takes, for no other app gets in.
class Now {
public:
    ~Now() { if (on) CloseClipboard(); }
    explicit operator bool() const { return on; }
    Held *operator->() const { return reinterpret_cast<Held *>(1); } // `NOW` of board.blood
private:
    const bool on = VeinBoardOpen();
};

}
