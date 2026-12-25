// The system's dialogs and panels, for what opens them besides the services: controls, menus, the web view.
#pragma once
#include "system.h"
#include "blood.h"

namespace vein::sys {

// dialogs_panel.blood. `to` is held while the panel is open.
extern "C" void VeinOpenColors(uint32_t now, PanelCalls *to);
extern "C" void VeinCloseColors();
extern "C" void VeinOpenFonts(const char *family, uint64_t length, float size, PanelCalls *to);
extern "C" void VeinCloseFonts();

/// Hands on what a panel tells. There is one of each panel, so one of these each, for good.
struct PanelHeard final : Standing<PanelCalls> {
    std::function<void(std::optional<uint32_t>)> colors;
    std::function<void(const std::string &family, float size)> fonts;
    void STDMETHODCALLTYPE color(uint32_t argb) override { if (auto to = colors) to(argb); }
    void STDMETHODCALLTYPE font(const char *family, uint64_t length, float size) override { if (auto to = fonts) to({family, size_t(length)}, size); }
    void STDMETHODCALLTYPE closed() override { if (auto to = colors) to(std::nullopt); else if (auto to = fonts) to({}, 0); }
};
inline PanelHeard &colorsHeard() { static auto &heard = *new PanelHeard; return heard; }
inline PanelHeard &fontsHeard() { static auto &heard = *new PanelHeard; return heard; }

/// The color panel. There is one: opened again it shows another color and tells another. `to` hears each color picked, and
/// nothing once the user closed it. 0xAARRGGBB; the panel leaves the opacity as it was.
inline void openColors(uint32_t now, std::function<void(std::optional<uint32_t>)> to) {
    colorsHeard().colors = std::move(to);
    VeinOpenColors(now, &colorsHeard());
}
inline void closeColors() { VeinCloseColors(); }
/// The font panel, in the same way. A size of 0 says that the user closed it.
inline void openFonts(const std::string &family, float size, std::function<void(const std::string &family, float size)> to) {
    fontsHeard().fonts = std::move(to);
    VeinOpenFonts(family.data(), family.size(), size, &fontsHeard());
}
inline void closeFonts() { VeinCloseFonts(); }
}
