// The system's dialogs and panels, for what opens them besides the services: controls, menus, the web view.
#pragma once
#include "system.h"

/// The share sheet, one at a time: another takes its place. `over` is NULL for the window the user is in. `fields` are a text, a link,
/// a title and a list of whole paths; `request` hears how it ended. dialogs_share.blood
extern "C" void VeinShareSheet(HWND over, uint32_t request, const uint8_t *fields, uint64_t size);

namespace vein::sys {

/// Runs `show` on a thread of its own with a COM apartment, so that the app goes on while the dialog waits. Dialogs that hold
/// up the window come one after the other. `over` is the window it opens over, NULL when none is on the screen. On the UI thread.
void ask(std::function<void(HWND over)> show);
/// Whether the words run from right to left, for a dialog's layout.
bool mirrored();

/// The extensions, without a dot, of types given as extensions or by Apple's names. It leaves out those it does not know, and
/// is empty when any file will do or none is left.
std::vector<std::string> extensionsOf(const std::vector<std::string> &types);

/// The color panel. There is one: opened again it shows another color and tells another. `to` hears each color picked, and
/// nothing once the user closed it. 0xAARRGGBB; the panel leaves the opacity as it was.
void openColors(uint32_t now, std::function<void(std::optional<uint32_t>)> to);
void closeColors();
/// The font panel, in the same way. A size of 0 says that the user closed it.
void openFonts(const std::string &family, float size, std::function<void(const std::string &family, float size)> to);
void closeFonts();

/// Prints a file, or the window the user is in for an empty path, after asking how. Answers `request`.
void print(uint32_t request, const std::string &path);
}
