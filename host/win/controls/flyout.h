// What a control opens beside it that is no menu: a calendar, a color picker, a list of suggestions. One at a time, in a panel
// that may leave the window. The keyboard stays with the control, and its window active: keys and letters go to the content.
#pragma once
#include "control.h"

namespace vein::controls::flyout {

/// Opens `content`, which this takes over, at `size` points below the control, or above it where there is no room. With `keys`
/// it hears the keys before the control does, and a press on the control closes it; without, the control goes on as it is.
/// Its `takesKeys` has to be false, or a press in it would take the focus and close it.
void open(Control &of, Control *content, Size size, bool keys);
void resize(Size size);
void close();
/// What the control has open, or null.
Control *on(const Control &of);
bool isOpen();
/// The control whose panel `w` is, or null.
Control *of(const Window &w);
/// A press at a point of `w`'s client area, in pixels, does nothing but close it.
bool closedBy(Window &w, POINT at);
/// The control is gone.
void gone(const Control &of);

}
