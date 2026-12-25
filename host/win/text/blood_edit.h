// What host/win/text/edit.blood asks of the C++ of text/edit.h: the methods that a class derived from `text::Editor`
// overrides. The exports of edit.blood are declared in edit.h.
#pragma once
#include "../blood.h"

namespace vein {

/// What `text::Editor` asks of the class that derives from it. Of C++, for as long as the editor is there.
MIDL_INTERFACE("123f6101-1cb4-422a-802e-a7aa528ce1bf") EditorCalls : public IUnknown {
    /// The place nearest to a point, and whether that is the end of the line the point is on.
    virtual uint32_t STDMETHODCALLTYPE placeAt(plain::Point p, bool *upper) = 0;
    /// The caret's box at a place: x, the top, 0, the height.
    virtual void STDMETHODCALLTYPE caretAt(uint32_t at, bool upper, plain::Rect *out) = 0;
    /// The line at a place: its first place, and its last, without its break.
    virtual void STDMETHODCALLTYPE lineAt(uint32_t at, bool upper, uint32_t *from, uint32_t *to) = 0;
    virtual bool STDMETHODCALLTYPE runsBack(uint32_t at) = 0;
    virtual float STDMETHODCALLTYPE shows() = 0;
    /// 1 one line, 2 only read, 4 a secret.
    virtual uint32_t STDMETHODCALLTYPE how() = 0;
    /// So many characters at most, 0 for any number.
    virtual uint32_t STDMETHODCALLTYPE longest() = 0;
    /// What it holds now, told when a call ends, before `edited` or `moved`. `flags`: 1 the caret is upper, 2 a group is
    /// open, 4 there is something to undo, 8 something to redo, 16 the text is new; without 16 `text` is left out.
    virtual void STDMETHODCALLTYPE holds(const wchar_t *text, uint64_t units, uint32_t anchor, uint32_t caret, uint32_t flags) = 0;
    /// The user changed the text, or only the selection: told last, when a call ends. These two and `pasteOther` may call
    /// the editor again, or end it; the others only look.
    virtual void STDMETHODCALLTYPE edited() = 0;
    virtual void STDMETHODCALLTYPE moved() = 0;
    /// Pasting: true when it took something from the clipboard itself, such as files. Asked before the clipboard's text.
    virtual bool STDMETHODCALLTYPE pasteOther() = 0;
};

}
