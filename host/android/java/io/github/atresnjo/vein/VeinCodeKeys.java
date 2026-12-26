package io.github.atresnjo.vein;

import android.view.KeyEvent;

/**
 * The code editor's keys: the commands of base/code_edit.blood (`CODE_COMMANDS`, in the same order) and the chords
 * that run them, as host/shared/code.blood has them for the Apple hosts. Chords are written as for `View.keys`.
 */
final class VeinCodeKeys {
    private VeinCodeKeys() {}

    static final int LEFT = 0, RIGHT = 1, UP = 2, DOWN = 3, WORD_LEFT = 4, WORD_RIGHT = 5, PART_LEFT = 6, PART_RIGHT = 7,
        LINE_START = 8, LINE_END = 9, PAGE_UP = 10, PAGE_DOWN = 11, START = 12, END = 13, PARAGRAPH_UP = 14, PARAGRAPH_DOWN = 15,
        BRACKET = 16, SELECT_ALL = 17, SELECT_LINE = 18, SELECT_WORD = 19, SELECT_NEXT = 20, SELECT_PREVIOUS = 21, SELECT_EVERY = 22,
        CARET_ABOVE = 23, CARET_BELOW = 24, SINGLE = 25, SPLIT_LINES = 26, SELECTION_BACK = 27, SELECTION_FORWARD = 28,
        EXPAND = 29, SHRINK = 30, BACKSPACE = 31, DELETE = 32, DELETE_WORD_LEFT = 33, DELETE_WORD_RIGHT = 34, DELETE_TO_START = 35,
        DELETE_TO_END = 36, DELETE_LINE = 37, NEWLINE = 38, NEWLINE_BELOW = 39, NEWLINE_ABOVE = 40, INDENT = 41, OUTDENT = 42,
        COMMENT = 43, BLOCK_COMMENT = 44, LINES_UP = 45, LINES_DOWN = 46, COPY_LINES_UP = 47, COPY_LINES_DOWN = 48, JOIN_LINES = 49,
        TRANSPOSE = 50, SORT_LINES = 51, SORT_LINES_BACK = 52, UPPER_CASE = 53, LOWER_CASE = 54, TITLE_CASE = 55, TRIM = 56,
        UNDO = 57, REDO = 58, COPY = 59, CUT = 60, FOLD = 61, UNFOLD = 62, FOLD_ALL = 63, UNFOLD_ALL = 64, FOLD_DEEP = 65,
        UNFOLD_DEEP = 66, FOLD_SELECTION = 67, FIND_NEXT = 68, FIND_PREVIOUS = 69, FIND = 70, COMPLETE = 71, DEFINITION = 72, ACTIONS = 73;

    /** A chord, what it does, and whether Shift takes the selection along. */
    static final class Key {
        final String chord; final int does; final boolean grows;
        Key(String chord, int does, boolean grows) { this.chord = chord; this.does = does; this.grows = grows; }
    }
    private static Key k(String chord, int does, boolean grows) { return new Key(chord, does, grows); }

    static final Key[] KEYS = {
        k("tab", INDENT, false), k("shift+tab", OUTDENT, false), k("cmd+]", INDENT, false), k("cmd+[", OUTDENT, false), k("esc", SINGLE, false),
        k("cmd+return", NEWLINE_BELOW, false), k("shift+cmd+return", NEWLINE_ABOVE, false),
        k("cmd+l", SELECT_LINE, false), k("cmd+d", SELECT_NEXT, false), k("shift+cmd+l", SELECT_EVERY, false), k("alt+shift+i", SPLIT_LINES, false),
        k("alt+cmd+up", CARET_ABOVE, false), k("alt+cmd+down", CARET_BELOW, false), k("cmd+u", SELECTION_BACK, false),
        k("ctrl+shift+cmd+right", EXPAND, false), k("ctrl+shift+cmd+left", SHRINK, false),
        k("ctrl+alt+left", PART_LEFT, true), k("ctrl+alt+right", PART_RIGHT, true), k("shift+cmd+\\", BRACKET, false),
        k("alt+up", LINES_UP, false), k("alt+down", LINES_DOWN, false), k("alt+shift+up", COPY_LINES_UP, false), k("alt+shift+down", COPY_LINES_DOWN, false),
        k("shift+cmd+k", DELETE_LINE, false), k("ctrl+j", JOIN_LINES, false), k("cmd+/", COMMENT, false), k("alt+shift+a", BLOCK_COMMENT, false),
        k("cmd+e", FIND, false), k("cmd+g", FIND_NEXT, false), k("shift+cmd+g", FIND_PREVIOUS, false), k("f3", FIND_NEXT, false), k("shift+f3", FIND_PREVIOUS, false),
        k("f12", DEFINITION, false), k("cmd+.", ACTIONS, false), k("ctrl+space", COMPLETE, false), k("alt+esc", COMPLETE, false),
        k("alt+cmd+[", FOLD, false), k("alt+cmd+]", UNFOLD, false),
    };
    static final Key[] PLAIN = {
        k("left", LEFT, true), k("right", RIGHT, true), k("up", UP, true), k("down", DOWN, true),
        k("alt+left", WORD_LEFT, true), k("alt+right", WORD_RIGHT, true), k("cmd+left", LINE_START, true), k("cmd+right", LINE_END, true),
        k("cmd+up", START, true), k("cmd+down", END, true), k("home", LINE_START, true), k("end", LINE_END, true),
        k("pageup", PAGE_UP, true), k("pagedown", PAGE_DOWN, true),
        k("ctrl+a", LINE_START, true), k("ctrl+e", LINE_END, true), k("ctrl+b", LEFT, true), k("ctrl+f", RIGHT, true),
        k("ctrl+p", UP, true), k("ctrl+n", DOWN, true), k("ctrl+h", BACKSPACE, false), k("ctrl+d", DELETE, false), k("ctrl+k", DELETE_TO_END, false), k("ctrl+t", TRANSPOSE, false),
        k("forward", DELETE, false), k("alt+delete", DELETE_WORD_LEFT, false), k("alt+forward", DELETE_WORD_RIGHT, false), k("cmd+delete", DELETE_TO_START, false),
        k("cmd+forward", DELETE_TO_END, false), k("cmd+z", UNDO, false), k("shift+cmd+z", REDO, false),
    };

    /** The command of a chord, or null; Shift grows the selection of a command that takes it along. */
    static Key keyFor(String chord) {
        for (Key k : KEYS) if (k.chord.equals(chord)) return k;
        for (Key k : PLAIN) if (k.chord.equals(chord)) return k;
        int at = chord.indexOf("shift+");
        if (at < 0) return null;
        Key k = keyFor(chord.substring(0, at) + chord.substring(at + 6));
        return k != null && k.grows ? k : null;
    }

    /** Whether a command changes the text, which a read-only editor does not. */
    static boolean edits(int c) { return (c >= BACKSPACE && c <= REDO) || c == CUT || c == COMPLETE; }

    /** The name of a key as `View.keys` writes it; null for one without a name or letter. */
    static String named(KeyEvent e) {
        switch (e.getKeyCode()) {
            case KeyEvent.KEYCODE_DPAD_UP: return "up";
            case KeyEvent.KEYCODE_DPAD_DOWN: return "down";
            case KeyEvent.KEYCODE_DPAD_LEFT: return "left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "right";
            case KeyEvent.KEYCODE_ENTER: case KeyEvent.KEYCODE_NUMPAD_ENTER: return "return";
            case KeyEvent.KEYCODE_SPACE: return "space";
            case KeyEvent.KEYCODE_ESCAPE: return "esc";
            case KeyEvent.KEYCODE_TAB: return "tab";
            case KeyEvent.KEYCODE_DEL: return "delete";
            case KeyEvent.KEYCODE_FORWARD_DEL: return "forward";
            case KeyEvent.KEYCODE_MOVE_HOME: return "home";
            case KeyEvent.KEYCODE_MOVE_END: return "end";
            case KeyEvent.KEYCODE_PAGE_UP: return "pageup";
            case KeyEvent.KEYCODE_PAGE_DOWN: return "pagedown";
            default:
                if (e.getKeyCode() >= KeyEvent.KEYCODE_F1 && e.getKeyCode() <= KeyEvent.KEYCODE_F12) return "f" + (e.getKeyCode() - KeyEvent.KEYCODE_F1 + 1);
                int c = e.getUnicodeChar(0);
                return c > 0 ? new String(Character.toChars(Character.toLowerCase(c))) : null;
        }
    }
    /** The chord in the order `View.keys` writes it: ctrl, alt, shift, cmd. `cmd` is Meta. */
    static String chord(KeyEvent e, String key, boolean ctrl, boolean meta) {
        return (ctrl ? "ctrl+" : "") + (e.isAltPressed() ? "alt+" : "") + (e.isShiftPressed() ? "shift+" : "") + (meta ? "cmd+" : "") + key;
    }
    /** The keys held, as the code editor's events count them: 1 Shift, 2 Control, 4 Option (Alt), 8 Command (Meta). */
    static int mods(int meta) {
        return ((meta & KeyEvent.META_SHIFT_ON) != 0 ? 1 : 0) | ((meta & KeyEvent.META_CTRL_ON) != 0 ? 2 : 0)
            | ((meta & KeyEvent.META_ALT_ON) != 0 ? 4 : 0) | ((meta & KeyEvent.META_META_ON) != 0 ? 8 : 0);
    }
}
