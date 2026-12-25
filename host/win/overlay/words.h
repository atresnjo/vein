// Windows' words for menus, keys and controls, in the language the app shows: the same as vein/own.blood has for what Blood
// draws. They are written in words.blood; the numbers here are those of `ALL` there.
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
/// In the language of `speaks()`, UTF-8. It stays for as long as the app runs.
const char *own(Own w);

}
