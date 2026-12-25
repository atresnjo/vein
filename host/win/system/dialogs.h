// The system's dialogs and panels, for what opens them besides the services: controls, menus, the web view.
#pragma once
#include "system.h"
#include "blood.h"
#include <wrl/implements.h>

namespace vein::sys {

// dialogs.blood and kinds.blood
extern "C" void VeinAsk(ShowCalls *show); // held until it has shown
extern "C" bool VeinMirrored();
extern "C" void VeinExtensionsOf(const uint8_t *types, uint64_t length, std::string *out);
/// Hands on to a function of C++ when a dialog's turn comes.
class Shows final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, ShowCalls> {
public:
    std::function<void(HWND over)> then;
    void STDMETHODCALLTYPE show(HWND over) override { then(over); }
};
/// Runs `show` on a thread of its own with a COM apartment, so that the app goes on while the dialog waits. Dialogs that hold
/// up the window come one after the other. `over` is the window it opens over, NULL when none is on the screen. On the UI thread.
inline void ask(std::function<void(HWND over)> show) {
    auto s = Microsoft::WRL::Make<Shows>();
    s->then = std::move(show);
    VeinAsk(s.Get());
}
/// Whether the words run from right to left, for a dialog's layout.
inline bool mirrored() { return VeinMirrored(); }

/// The extensions, without a dot, of types given as extensions or by Apple's names. It leaves out those it does not know, and
/// is empty when any file will do or none is left.
inline std::vector<std::string> extensionsOf(const std::vector<std::string> &types) {
    const Bytes given = list(types);
    std::string all;
    VeinExtensionsOf(reinterpret_cast<const uint8_t *>(given.b.data()), given.b.size(), &all);
    Reader r{reinterpret_cast<const uint8_t *>(all.data()), reinterpret_cast<const uint8_t *>(all.data()) + all.size()};
    return takeList(r);
}

// dialogs_panel.blood. `to` is held while the panel is open.
extern "C" void VeinOpenColors(uint32_t now, PanelCalls *to);
extern "C" void VeinCloseColors();
extern "C" void VeinOpenFonts(const char *family, uint64_t length, float size, PanelCalls *to);
extern "C" void VeinCloseFonts();
/// Hands on what a panel tells.
class PanelHeard final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, PanelCalls> {
public:
    std::function<void(std::optional<uint32_t>)> colors;
    std::function<void(const std::string &family, float size)> fonts;
    void STDMETHODCALLTYPE color(uint32_t argb) override { if (colors) colors(argb); }
    void STDMETHODCALLTYPE font(const char *family, uint64_t length, float size) override { if (fonts) fonts({family, size_t(length)}, size); }
    void STDMETHODCALLTYPE closed() override { if (colors) colors(std::nullopt); else if (fonts) fonts({}, 0); }
};
/// The color panel. There is one: opened again it shows another color and tells another. `to` hears each color picked, and
/// nothing once the user closed it. 0xAARRGGBB; the panel leaves the opacity as it was.
inline void openColors(uint32_t now, std::function<void(std::optional<uint32_t>)> to) {
    auto heard = Microsoft::WRL::Make<PanelHeard>();
    heard->colors = std::move(to);
    VeinOpenColors(now, heard.Get());
}
inline void closeColors() { VeinCloseColors(); }
/// The font panel, in the same way. A size of 0 says that the user closed it.
inline void openFonts(const std::string &family, float size, std::function<void(const std::string &family, float size)> to) {
    auto heard = Microsoft::WRL::Make<PanelHeard>();
    heard->fonts = std::move(to);
    VeinOpenFonts(family.data(), family.size(), size, heard.Get());
}
inline void closeFonts() { VeinCloseFonts(); }

/// The share sheet, one at a time: another takes its place. `end` hears an `Outcome` with the name of what the user shared
/// with, or with why it failed. `over` is NULL for the window the user is in.
struct Sharing { std::string text, link, title; std::vector<std::wstring> files; };
void share(HWND over, Sharing what, std::function<void(int32_t status, const std::string &words)> end);

/// Prints a file, or the window the user is in for an empty path, after asking how. Answers `request`.
void print(uint32_t request, const std::string &path);
}
