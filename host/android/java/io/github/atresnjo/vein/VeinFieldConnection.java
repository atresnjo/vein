// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.view.KeyEvent;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputConnectionWrapper;

/**
 * The connection between an input method and an editor, told of every change to what is composed and of Return. Any
 * editor can wrap the connection its view makes in it: fields and areas do, and so can the editors of other parts.
 * Keyboards start, change and end compositions in many ways, so the listener reads the composing span itself after
 * each of them.
 */
class VeinFieldConnection extends InputConnectionWrapper {
    interface Listener {
        /** What is composed may have changed: it started, grew, was committed or dropped. */
        void composed();
        /** Return was pressed; `breaks` with Shift or Alt, `command` with Ctrl or Meta. True when it did all there was to do. */
        boolean enter(boolean breaks, boolean command);
    }

    private final Listener listener;

    VeinFieldConnection(InputConnection target, Listener listener) {
        super(target, true);
        this.listener = listener;
    }

    @Override public boolean commitText(CharSequence text, int position) {
        // Keyboards that type Return as a line break rather than as their action key.
        if (text != null && "\n".contentEquals(text) && listener.enter(false, false)) { super.finishComposingText(); listener.composed(); return true; }
        boolean done = super.commitText(text, position);
        listener.composed();
        return done;
    }
    @Override public boolean setComposingText(CharSequence text, int position) { boolean done = super.setComposingText(text, position); listener.composed(); return done; }
    @Override public boolean setComposingRegion(int start, int end) { boolean done = super.setComposingRegion(start, end); listener.composed(); return done; }
    @Override public boolean finishComposingText() { boolean done = super.finishComposingText(); listener.composed(); return done; }
    @Override public boolean deleteSurroundingText(int before, int after) { boolean done = super.deleteSurroundingText(before, after); listener.composed(); return done; }
    @Override public boolean deleteSurroundingTextInCodePoints(int before, int after) { boolean done = super.deleteSurroundingTextInCodePoints(before, after); listener.composed(); return done; }
    @Override public boolean endBatchEdit() { boolean more = super.endBatchEdit(); listener.composed(); return more; }
    @Override public void closeConnection() { super.closeConnection(); listener.composed(); }
    @Override public boolean sendKeyEvent(KeyEvent e) {
        if (e != null && (e.getKeyCode() == KeyEvent.KEYCODE_ENTER || e.getKeyCode() == KeyEvent.KEYCODE_NUMPAD_ENTER)) {
            boolean breaks = e.isShiftPressed() || e.isAltPressed(), command = e.isCtrlPressed() || e.isMetaPressed();
            if (e.getAction() == KeyEvent.ACTION_DOWN) { swallowsUp = listener.enter(breaks, command); if (swallowsUp) return true; }
            if (e.getAction() == KeyEvent.ACTION_UP && swallowsUp) { swallowsUp = false; return true; }
        }
        return super.sendKeyEvent(e);
    }
    /** The up of a Return whose down was taken is taken too. */
    private boolean swallowsUp;
}
