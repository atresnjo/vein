// Text that is typed in: the letters, the selection, undo, and what keys and the pointer do to them, as Windows has it.
// Without a window or a layout, so that a field, an area, rich text and a code editor can each show it their own way.
// host/win/text/edit.blood does it all; this is what C++ derives from and calls while it is C++. On the UI thread.
// Places are UTF-16 units.
#pragma once
#include "blood_edit.h"
#include <utility>

namespace vein::text {

extern "C" {
// host/win/text/edit.blood. A pair comes back as one number, the first in the lower half.
uint32_t VeinBoundsNext(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinBoundsPrev(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinBoundsBack(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinBoundsNextWord(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinBoundsPrevWord(const wchar_t *s, uint64_t units, uint32_t at);
uint64_t VeinBoundsWord(const wchar_t *s, uint64_t units, uint32_t at, bool spaces);
uint64_t VeinBoundsParagraph(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinBoundsBreakAt(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinBoundsWhole(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinTextScalars(const wchar_t *s, uint64_t units);
uint32_t VeinTextBytesBefore(const wchar_t *s, uint64_t units, uint32_t at);
uint32_t VeinTextUnitsBefore(const wchar_t *s, uint64_t units, uint32_t bytes);
/// Where the change begins, and how long what it takes away is.
uint64_t VeinTextDifference(const wchar_t *was, uint64_t wasUnits, const wchar_t *now, uint64_t nowUnits, uint32_t caret);
uint32_t VeinTextShifted(uint32_t at, uint32_t from, uint32_t length, uint32_t with);

IUnknown *VeinEditorMake(EditorCalls *who); // the caller releases it
void VeinEditorSelect(IUnknown *editor, uint32_t anchor, uint32_t caret, bool upper);
void VeinEditorSelectAll(IUnknown *editor);
void VeinEditorWrite(IUnknown *editor, const wchar_t *text, uint64_t units);
bool VeinEditorReplace(IUnknown *editor, uint32_t from, uint32_t to, const wchar_t *text, uint64_t units, uint32_t kind);
/// 0 begin, 1 end, 2 seal.
void VeinEditorGroup(IUnknown *editor, uint32_t what);
/// 0 undo, 1 redo, 2 copy, 3 cut, 4 paste.
bool VeinEditorAct(IUnknown *editor, uint32_t what);
bool VeinEditorKey(IUnknown *editor, const Key *k);
void VeinEditorPress(IUnknown *editor, plain::Point p, uint32_t clicks, bool extend);
void VeinEditorDrag(IUnknown *editor, plain::Point p);
}

/// Where a caret can stop, and where words and paragraphs are.
namespace bounds {
/// The next and the previous place between characters: an emoji, a flag, a letter with its accents is one.
inline uint32_t next(std::wstring_view s, uint32_t at) { return VeinBoundsNext(s.data(), s.size(), at); }
inline uint32_t prev(std::wstring_view s, uint32_t at) { return VeinBoundsPrev(s.data(), s.size(), at); }
/// Where what Backspace takes begins: the last accent alone, but the whole of an emoji or a line break.
inline uint32_t back(std::wstring_view s, uint32_t at) { return VeinBoundsBack(s.data(), s.size(), at); }
/// Ctrl+Right goes to the start of the next word, past the spaces after this one, Ctrl+Left to the start of this one or
/// of the one before.
inline uint32_t nextWord(std::wstring_view s, uint32_t at) { return VeinBoundsNextWord(s.data(), s.size(), at); }
inline uint32_t prevWord(std::wstring_view s, uint32_t at) { return VeinBoundsPrevWord(s.data(), s.size(), at); }
inline std::pair<uint32_t, uint32_t> pairOf(uint64_t p) { return {uint32_t(p), uint32_t(p >> 32)}; }
/// What a double click selects: a word with the spaces after it. `spaces` false leaves them out.
inline std::pair<uint32_t, uint32_t> word(std::wstring_view s, uint32_t at, bool spaces = true) { return pairOf(VeinBoundsWord(s.data(), s.size(), at, spaces)); }
/// The paragraph around a place, without its line break, and how long a line break at `at` is (0 for none).
inline std::pair<uint32_t, uint32_t> paragraph(std::wstring_view s, uint32_t at) { return pairOf(VeinBoundsParagraph(s.data(), s.size(), at)); }
inline uint32_t breakAt(std::wstring_view s, uint32_t at) { return VeinBoundsBreakAt(s.data(), s.size(), at); }
/// The nearest place at or before `at` that is not in the middle of a surrogate pair.
inline uint32_t whole(std::wstring_view s, uint32_t at) { return VeinBoundsWhole(s.data(), s.size(), at); }
}

/// Unicode characters in `s`, as Blood counts them.
inline uint32_t scalars(std::wstring_view s) { return VeinTextScalars(s.data(), s.size()); }
/// UTF-8 bytes in front of a place, as Blood counts places, and back; one in the middle of a character is its start.
inline uint32_t bytesBefore(std::wstring_view s, uint32_t at) { return VeinTextBytesBefore(s.data(), s.size(), at); }
inline uint32_t unitsBefore(std::wstring_view s, uint32_t bytes) { return VeinTextUnitsBefore(s.data(), s.size(), bytes); }

/// What turns one text into another: `length` units at `at` become `with`.
struct Change { uint32_t at = 0, length = 0; std::wstring with; };
/// The smallest one, given that what follows the caret is likelier to have stayed.
inline Change difference(std::wstring_view was, std::wstring_view now, uint32_t caret) {
    const auto [at, length] = bounds::pairOf(VeinTextDifference(was.data(), was.size(), now.data(), now.size(), caret));
    return {at, length, std::wstring(now.substr(at, now.size() - was.size() + length))};
}
/// Where a place is once the change is made.
inline uint32_t shifted(uint32_t at, const Change &c) { return VeinTextShifted(at, c.at, c.length, uint32_t(c.with.size())); }

/// What the class that derives answers is asked through `EditorCalls`; what it reads is a copy, told after each change.
class Editor {
public:
    Editor() { code.Attach(VeinEditorMake(&asked)); }
    virtual ~Editor() = default;
    Editor(const Editor &) = delete;
    Editor &operator=(const Editor &) = delete;
    const std::wstring &value() const { return text; }
    uint32_t anchor() const { return held; }
    uint32_t caret() const { return tip; }
    uint32_t from() const { return std::min(held, tip); }
    uint32_t to() const { return std::max(held, tip); }
    bool selects() const { return held != tip; }
    /// The caret stands at the end of a line that breaks there by itself, and not at the start of the next.
    bool upper() const { return told & 1; }
    std::wstring_view selected() const { return std::wstring_view(text).substr(from(), to() - from()); }

    // How it edits
    bool line = false;     // one line: a line break never goes in, and Up and Down are not its own
    bool readOnly = false;
    bool secret = false;   // what it holds is neither copied nor told by its words
    uint32_t longest = 0;  // so many characters at most, 0 for any number

    void select(uint32_t anchor, uint32_t caret, bool upper = false) { VeinEditorSelect(code.Get(), anchor, caret, upper); }
    void selectAll() { VeinEditorSelectAll(code.Get()); }
    /// Shows another text that is not the user's edit, and moves the selection along. What could be undone is forgotten.
    void write(std::wstring_view s) { VeinEditorWrite(code.Get(), s.data(), s.size()); }

    enum Kind { TYPING, ERASING, OTHER };
    /// An edit of the user's: `with` for a stretch, as much of it as fits. False when nothing changed.
    bool replace(uint32_t from, uint32_t to, std::wstring_view with, Kind kind = OTHER) { return VeinEditorReplace(code.Get(), from, to, with.data(), with.size(), kind); }
    /// Types over what is selected.
    bool type(std::wstring_view s) { return replace(from(), to(), s, TYPING); }
    /// All edits between the two are one step of undo, and `longest` waits: what an input method composes.
    void begin() { VeinEditorGroup(code.Get(), 0); }
    void end() { VeinEditorGroup(code.Get(), 1); }
    bool grouping() const { return told & 2; }

    bool canUndo() const { return !readOnly && told & 4; }
    bool canRedo() const { return !readOnly && told & 8; }
    void undo() { VeinEditorAct(code.Get(), 0); }
    void redo() { VeinEditorAct(code.Get(), 1); }
    /// Typing that follows is a step of its own.
    void seal() { VeinEditorGroup(code.Get(), 2); }

    /// The clipboard. A field that hides its letters gives none.
    bool copy() { return VeinEditorAct(code.Get(), 2); }
    bool cut() { return VeinEditorAct(code.Get(), 3); }
    bool paste() { return VeinEditorAct(code.Get(), 4); }

    /// A key that went down. True when it was the text's own; letters come as characters, to `type`.
    bool key(const Key &k) { return VeinEditorKey(code.Get(), &k); }
    /// A press at a point: 1 click sets the caret (with Shift it extends), 2 select a word, 3 the paragraph. A drag goes
    /// on by the same measure.
    void press(Point p, uint32_t clicks, bool extend) { VeinEditorPress(code.Get(), plain::of(p), clicks, extend); }
    void drag(Point p) { VeinEditorDrag(code.Get(), plain::of(p)); }

protected:
    struct Line { uint32_t from = 0, to = 0; }; // the last place on it included, its break not
    // Where things are, which who shows the text knows.
    /// The place nearest to a point, and whether that is the end of the line the point is on (`upper`).
    virtual uint32_t placeAt(Point p, bool &upper) = 0;
    /// The caret's box at a place: x, the top, 0, the height.
    virtual Rect caretAt(uint32_t at, bool upper) = 0;
    virtual Line lineAt(uint32_t at, bool upper) = 0;
    /// Whether the line runs from the right, where Left goes on instead of back.
    virtual bool runsBack(uint32_t at) { return false; }
    /// How much of the text shows, for Page Up and Page Down.
    virtual float shows() { return 0; }
    /// The user changed the text (what is selected may have moved too), or only the selection. Each may be the end of
    /// the editor.
    virtual void edited() {}
    virtual void moved() {}
    /// Pasting: true when it took something from the clipboard itself, such as files.
    virtual bool pasteOther() { return false; }

private:
    struct Asked final : Standing<EditorCalls> {
        Editor &e;
        explicit Asked(Editor &e) : e(e) {}
        uint32_t STDMETHODCALLTYPE placeAt(plain::Point p, bool *upper) override { return e.placeAt(p, *upper); }
        void STDMETHODCALLTYPE caretAt(uint32_t at, bool upper, plain::Rect *out) override { *out = plain::of(e.caretAt(at, upper)); }
        void STDMETHODCALLTYPE lineAt(uint32_t at, bool upper, uint32_t *from, uint32_t *to) override { const Line l = e.lineAt(at, upper); *from = l.from; *to = l.to; }
        bool STDMETHODCALLTYPE runsBack(uint32_t at) override { return e.runsBack(at); }
        float STDMETHODCALLTYPE shows() override { return e.shows(); }
        uint32_t STDMETHODCALLTYPE how() override { return e.line | e.readOnly << 1 | e.secret << 2; }
        uint32_t STDMETHODCALLTYPE longest() override { return e.longest; }
        void STDMETHODCALLTYPE holds(const wchar_t *s, uint64_t n, uint32_t a, uint32_t c, uint32_t flags) override {
            if (flags & 16) e.text.assign(s, size_t(n));
            e.held = a; e.tip = c; e.told = flags;
        }
        void STDMETHODCALLTYPE edited() override { e.edited(); }
        void STDMETHODCALLTYPE moved() override { e.moved(); }
        bool STDMETHODCALLTYPE pasteOther() override { return e.pasteOther(); }
    } asked{*this};
    Com<IUnknown> code;
    std::wstring text;
    uint32_t held = 0, tip = 0, told = 0; // `told` has the flags of `EditorCalls::holds`
};
}
