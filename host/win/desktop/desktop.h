// The app among the others on the desktop: what the files of this folder share, and what updates and packaging need of it.
#pragma once
#include "../system/system.h"
#include "../picture/picture.h"
#include <shobjidl.h>

namespace vein::desk {

// ---- The app as a whole. app.blood

}
extern "C" void VeinToFront();
extern "C" void VeinOpenedAgain();
extern "C" bool VeinShows();
extern "C" bool VeinStartNext();
extern "C" bool VeinPackaged();
namespace vein::desk {
/// Brings it to the front, with the windows `app hide` took away. Windows allows that only after the user did something in the
/// app; otherwise its button in the taskbar flashes.
inline void toFront() { VeinToFront(); }
/// The user opened it once more: the app hears of it, or its first window shows when none does.
inline void openedAgain() { VeinOpenedAgain(); }
/// Whether one of its windows is there to be seen, or in the taskbar.
inline bool shows() { return VeinShows(); }
/// Starts another copy, which waits until this one is gone. Then end this one with `quit`. False when it cannot.
inline bool startNext() { return VeinStartNext(); }
/// It was installed as a package (MSIX): Windows knows its links, files and notices from that, and starts it at login another way.
inline bool packaged() { return VeinPackaged(); }

// ---- Values in the registry, under the user's own key. registry.blood

}
extern "C" wchar_t *VeinRegText(const wchar_t *key, const wchar_t *name); // the caller's to free with CoTaskMemFree
extern "C" uint32_t VeinRegPut(const wchar_t *key, const wchar_t *name, const wchar_t *value);
extern "C" uint32_t VeinRegDrop(const wchar_t *key, const wchar_t *name);
extern "C" void VeinRegOpens();
namespace vein::desk {
inline std::optional<std::wstring> regText(const std::wstring &key, const wchar_t *name) {
    wchar_t *t = VeinRegText(key.c_str(), name);
    if (!t) return std::nullopt;
    std::wstring s(t);
    CoTaskMemFree(t);
    return s;
}
/// Makes the key when it is missing; `name` is null for its default value.
inline DWORD regPut(const std::wstring &key, const wchar_t *name, const std::wstring &value) { return VeinRegPut(key.c_str(), name, value.c_str()); }
/// One that is gone already is no error.
inline DWORD regDrop(const std::wstring &key, const wchar_t *name) { return VeinRegDrop(key.c_str(), name); }
/// Tells Windows how to open the app's links and files, when that changed. Off the main thread.
inline void regOpens() { VeinRegOpens(); }

// ---- Its button in the taskbar. taskbar.blood

}
extern "C" bool VeinInTaskbar();
extern "C" void VeinTaskbarPolicy(bool shown);
extern "C" void VeinTaskChosen(const char *task, uint64_t length);
namespace vein::desk {
/// Whether its windows have one.
inline bool inTaskbar() { return VeinInTaskbar(); }
inline void taskbarPolicy(bool shown) { VeinTaskbarPolicy(shown); }
/// An item of its menu that was chosen in a jump list, as `taskOf` wrote it: goes to the app, now or once it describes the menu.
inline void taskChosen(const std::string &task) { VeinTaskChosen(task.data(), task.size()); }
/// What comes before it on the command line: `TASK` of taskbar.blood.
inline const wchar_t *const TASK = L"--vein-task=";

// ---- Icons. icon.blood

}
extern "C" HICON VeinIconOfPixels(const uint8_t *bits, uint32_t w, uint32_t h, int32_t side);
extern "C" HICON VeinIconOfFile(const wchar_t *path, int32_t side, const D2D1_COLOR_F *ink);
extern "C" HICON VeinIconOfApp(int32_t side);
extern "C" bool VeinIconToFile(int32_t side, const wchar_t *path);
extern "C" void VeinLettersIn(vein::Draw *d, const wchar_t *text, uint64_t units, const vein::Rect *box, float size, const D2D1_COLOR_F *ink);
namespace vein::desk {
/// The caller's to destroy, as all of these. `draw` paints into so many points each way, a pixel each, on nothing. Null when
/// nothing was painted.
inline HICON iconDrawn(int side, const std::function<void(Draw &)> &draw) {
    const auto p = side > 0 ? pics::drawn({float(side), float(side)}, 1, draw) : nullptr;
    return p && p->bits ? VeinIconOfPixels(p->bits.get(), p->w, p->h, side) : nullptr;
}
/// The picture of a file, as large as it fits; its shape in `ink` when there is one. Null when it cannot be read.
inline HICON iconOfFile(const std::wstring &path, int side, const D2D1_COLOR_F *ink) { return VeinIconOfFile(path.c_str(), side, ink); }
/// The app's own.
inline HICON iconOfApp(int side) { return VeinIconOfApp(side); }
/// A PNG of it, for what wants a file. Any thread that has COM.
inline bool iconToFile(int side, const std::wstring &path) { return VeinIconToFile(side, path.c_str()); }
/// A few letters in the middle of `box`, smaller when they do not fit.
inline void lettersIn(Draw &d, const std::wstring &text, Rect box, float size, D2D1_COLOR_F ink) { VeinLettersIn(&d, text.data(), text.size(), &box, size, &ink); }

}
