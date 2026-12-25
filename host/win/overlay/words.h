// Windows' words for menus, keys and controls, in the language the app shows: the same as vein/own.blood has for what Blood
// draws. Change both together.
#pragma once
#include "../host.h"

namespace vein::words {

enum Own : uint32_t {
    KeyCtrl, KeyShift, KeyEnter, KeyEsc, KeyBack, KeyDel, KeyHome, KeyEnd, KeyPageUp, KeyPageDown, KeySpace,
    KeyInsert, File, Edit, Window, Help, Settings, About, Exit, Undo, Redo, Cut, Copy, Paste, PastePlain, Delete,
    SelectAll, Minimize, Maximize, FullScreen, Close, Recents, ShowInExplorer, Search, Clear, More, Back, Sidebar,
    Increase, Decrease, Previous, Next, Refresh, Remove, Share, Page,
    COUNT
};
/// In the language of `speaks()`, UTF-8.
const char *own(Own w);
/// Whether `s` is that word in any of the languages.
bool isOwn(Own w, std::string_view s);
/// A shortcut as Windows writes it, "Ctrl+Umschalt+N", from the app's writing of it, "cmd+shift+n". Empty when it has none.
std::string keys(std::string_view chord);

}
