// Text that is typed in: the letters, the selection, undo, and what keys and the pointer do to them, as Windows has it.
// Without a window or a layout, so that a field, an area, rich text and a code editor can each show it their own way.
// On the UI thread. Places are UTF-16 units.
#pragma once
#include "../host.h"
#include <utility>

namespace vein::text {

/// Where a caret can stop, and where words and paragraphs are.
namespace bounds {
/// The next and the previous place between characters: an emoji, a flag, a letter with its accents is one.
uint32_t next(std::wstring_view s, uint32_t at);
uint32_t prev(std::wstring_view s, uint32_t at);
/// Where what Backspace takes begins: the last accent alone, but the whole of an emoji or a line break.
uint32_t back(std::wstring_view s, uint32_t at);
/// Ctrl+Right goes to the start of the next word, past the spaces after this one, Ctrl+Left to the start of this one or
/// of the one before.
uint32_t nextWord(std::wstring_view s, uint32_t at);
uint32_t prevWord(std::wstring_view s, uint32_t at);
/// What a double click selects: a word with the spaces after it. `spaces` false leaves them out.
std::pair<uint32_t, uint32_t> word(std::wstring_view s, uint32_t at, bool spaces = true);
/// The paragraph around a place, without its line break, and how long a line break at `at` is (0 for none).
std::pair<uint32_t, uint32_t> paragraph(std::wstring_view s, uint32_t at);
uint32_t breakAt(std::wstring_view s, uint32_t at);
/// The nearest place at or before `at` that is not in the middle of a surrogate pair.
uint32_t whole(std::wstring_view s, uint32_t at);
}

/// Unicode characters in `s`, as Blood counts them.
uint32_t scalars(std::wstring_view s);
/// UTF-8 bytes in front of a place, as Blood counts places, and back; one in the middle of a character is its start.
uint32_t bytesBefore(std::wstring_view s, uint32_t at);
uint32_t unitsBefore(std::wstring_view s, uint32_t bytes);

/// What turns one text into another: `length` units at `at` become `with`.
struct Change { uint32_t at = 0, length = 0; std::wstring with; };
/// The smallest one, given that what follows the caret is likelier to have stayed.
Change difference(std::wstring_view was, std::wstring_view now, uint32_t caret);
/// Where a place is once the change is made.
uint32_t shifted(uint32_t at, const Change &c);

class Editor {
public:
    virtual ~Editor() = default;
    const std::wstring &value() const { return text; }
    uint32_t anchor() const { return held; }
    uint32_t caret() const { return tip; }
    uint32_t from() const { return std::min(held, tip); }
    uint32_t to() const { return std::max(held, tip); }
    bool selects() const { return held != tip; }
    /// The caret stands at the end of a line that breaks there by itself, and not at the start of the next.
    bool upper() const { return above; }
    std::wstring_view selected() const { return std::wstring_view(text).substr(from(), to() - from()); }

    // How it edits
    bool line = false;     // one line: a line break never goes in, and Up and Down are not its own
    bool readOnly = false;
    bool secret = false;   // what it holds is neither copied nor told by its words
    uint32_t longest = 0;  // so many characters at most, 0 for any number

    void select(uint32_t anchor, uint32_t caret, bool upper = false);
    void selectAll() { select(0, uint32_t(text.size())); }
    /// Shows another text that is not the user's edit, and moves the selection along. What could be undone is forgotten.
    void write(std::wstring_view s);

    enum Kind { TYPING, ERASING, OTHER };
    /// An edit of the user's: `with` for a stretch, as much of it as fits. False when nothing changed.
    bool replace(uint32_t from, uint32_t to, std::wstring_view with, Kind kind = OTHER);
    /// Types over what is selected.
    bool type(std::wstring_view s) { return replace(from(), to(), s, TYPING); }
    /// As much of `s` as may stand there: one line for a field, within `longest`.
    std::wstring fitting(std::wstring_view s, uint32_t from, uint32_t to) const;
    /// All edits between the two are one step of undo, and `longest` waits: what an input method composes.
    void begin();
    void end();
    bool grouping() const { return grouped; }

    bool canUndo() const { return !readOnly && !undone.empty(); }
    bool canRedo() const { return !readOnly && !redone.empty(); }
    void undo();
    void redo();
    /// Typing that follows is a step of its own.
    void seal() { joins = false; }

    /// The clipboard. A field that hides its letters gives none.
    bool copy();
    bool cut();
    bool paste();

    /// A key that went down. True when it was the text's own; letters come as characters, to `type`.
    bool key(const Key &k);
    /// A press at a point: 1 click sets the caret (with Shift it extends), 2 select a word, 3 the paragraph. A drag goes
    /// on by the same measure.
    void press(Point p, uint32_t clicks, bool extend);
    void drag(Point p);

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
    /// The user changed the text (what is selected may have moved too), or only the selection.
    virtual void edited() {}
    virtual void moved() {}
    /// Pasting: true when it took something from the clipboard itself, such as files.
    virtual bool pasteOther() { return false; }

private:
    struct Step { uint32_t at; std::wstring was, now; uint32_t anchor, caret; Kind kind; };
    void put(uint32_t at, uint32_t length, std::wstring_view with);
    void keep(Step s);
    void move(uint32_t to, bool extend, bool upper = false);
    void vertical(int lines, float by, bool extend);
    bool erase(uint32_t from, uint32_t to);
    std::wstring text;
    uint32_t held = 0, tip = 0;
    bool above = false, joins = false, grouped = false;
    float goal = -1;          // the x that Up and Down go back to
    uint32_t unit = 1, first = 0, last = 0; // what a drag selects by, and what its press selected
    std::vector<Step> undone, redone;
    std::wstring before;      // the text when a group began
    uint32_t beforeAnchor = 0, beforeCaret = 0;
};
}
