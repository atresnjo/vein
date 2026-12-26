package io.github.atresnjo.vein;

import android.content.Context;
import android.text.Editable;
import android.text.Selection;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.InputMethodManager;

/**
 * What the keyboard on the screen writes into a terminal. Nothing that shows can be edited, so its editable holds only
 * what the keyboard composes: what it commits goes to the program at once, and what it composes stays as the keyboard
 * has it, drawn at the cursor, until it is committed or dropped. Deleting with nothing composed is the program's
 * Backspace. `VeinTerm` wraps it in a `VeinFieldConnection`, which tells of each change and of Return.
 */
final class VeinTermInput extends BaseInputConnection {
    private final VeinTerm term;
    private final Editable own = Editable.Factory.getInstance().newEditable("");
    private int batch;

    VeinTermInput(VeinTerm term) {
        super(term, true);
        this.term = term;
    }

    @Override public Editable getEditable() { return own; }
    @Override public boolean beginBatchEdit() { batch++; return true; }
    @Override public boolean endBatchEdit() { if (batch > 0) batch--; return batch > 0; }

    @Override public boolean deleteSurroundingText(int before, int after) {
        if (own.length() > 0) return super.deleteSurroundingText(before, after);
        for (int i = 0; i < before; i++) term.key("delete");
        for (int i = 0; i < after; i++) term.key("forward");
        return true;
    }
    @Override public boolean deleteSurroundingTextInCodePoints(int before, int after) {
        if (own.length() > 0) return super.deleteSurroundingTextInCodePoints(before, after);
        return deleteSurroundingText(before, after);
    }
    @Override public boolean performEditorAction(int action) { return term.enter(false, false); }
    @Override public boolean performContextMenuAction(int id) { return term.action(id) || super.performContextMenuAction(id); }

    /** After each change: what is committed goes to the program, what is composed shows. Never during a batch. */
    void flush() {
        if (batch > 0) return;
        int cs = getComposingSpanStart(own), ce = getComposingSpanEnd(own);
        if (cs > ce) { int t = cs; cs = ce; ce = t; }
        if (cs < 0 || ce <= cs) {
            if (cs >= 0) removeComposingSpans(own);
            term.compose("");
            if (own.length() == 0) return;
            String typed = own.toString();
            own.clear();
            updated();
            term.typed(typed);
            return;
        }
        // Committed text beside what is composed goes now; the composition itself is the keyboard's and stays.
        String before = own.subSequence(0, cs).toString(), after = own.subSequence(ce, own.length()).toString();
        if (!before.isEmpty() || !after.isEmpty()) {
            own.delete(ce, own.length());
            own.delete(0, cs);
            updated();
            term.typed(before + after);
        }
        int s = getComposingSpanStart(own), e = getComposingSpanEnd(own);
        term.compose(s >= 0 && e > s ? own.subSequence(s, e).toString() : "");
    }
    /** What is composed is committed as it is: before Return. */
    void commitAll() {
        removeComposingSpans(own);
        flush();
    }
    /** The terminal lost the focus: what was composed is dropped. */
    void drop() {
        removeComposingSpans(own);
        own.clear();
        updated();
        term.compose("");
    }
    /** Tells the keyboard what its editor holds now that the terminal changed it. */
    private void updated() {
        InputMethodManager imm = (InputMethodManager) term.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm == null) return;
        int cs = getComposingSpanStart(own), ce = getComposingSpanEnd(own);
        int a = Selection.getSelectionStart(own), b = Selection.getSelectionEnd(own);
        if (a < 0 || b < 0) { a = b = own.length(); Selection.setSelection(own, a); }
        imm.updateSelection(term, a, b, cs, ce);
    }
}
