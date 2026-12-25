package io.github.atresnjo.vein;

import android.text.Editable;
import android.text.Selection;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.view.KeyEvent;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.ExtractedText;
import android.view.inputmethod.ExtractedTextRequest;

/**
 * What an input method talks to in the code editor. The text is Blood's: every edit the keyboard makes goes to the
 * app as the iOS host sends it (typed over, composed, committed, a command), and the app's answer comes back in the
 * same batch. The keyboard reads a window of the text around the caret, an `Editable` made again from the editor's
 * copy after each batch, whose places are counted from `base`. What the keyboard composes is the editor's marked text:
 * it lives in the app, and the window shows it as composing, so the app writing back never overwrites a word the
 * keyboard is still composing. VeinCode wraps this in A1's `VeinFieldConnection`.
 */
final class VeinCodeInput extends BaseInputConnection {
    private static final int AROUND = 2000;
    private static final Object COMPOSING = new Object();

    private final VeinCode code;
    private final SpannableStringBuilder window = new SpannableStringBuilder();
    /** The units of the text before the window. */
    int base;
    private int batch;
    private boolean due;

    VeinCodeInput(VeinCode code) {
        super(code, true);
        this.code = code;
        fill(true);
    }

    @Override public Editable getEditable() { return window; }

    /**
     * Makes the window again from the editor's text; `anew` when it may move. It does not move while a word is
     * composed, so that the places the keyboard knows stay. Answers whether it moved.
     */
    boolean fill(boolean anew) {
        VeinCodeText t = code.text;
        int all = t.units();
        int head = t.unitsAt(code.f.head), anchor = t.unitsAt(code.f.anchor);
        int lo = Math.min(head, anchor), hi = Math.max(head, anchor);
        int was = base;
        boolean composing = code.f.markedTo > code.f.marked;
        boolean inside = lo >= base + 256 || base == 0;
        inside = inside && (hi <= base + window.length() - 256 || base + window.length() >= all);
        if (anew && !composing && !inside) base = Math.max(0, lo - AROUND);
        if (base > all) base = Math.max(0, all - AROUND);
        int end = Math.min(all, Math.max(hi, base) + AROUND);
        String s = t.text(t.byteAt(base), t.byteAt(end));
        window.clearSpans();
        window.replace(0, window.length(), s);
        int n = window.length();
        Selection.setSelection(window, clamp(anchor - base, n), clamp(head - base, n));
        if (composing) {
            int a = clamp(t.unitsAt(code.f.marked) - base, n), b = clamp(t.unitsAt(code.f.markedTo) - base, n);
            if (b > a) window.setSpan(COMPOSING, a, b, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE | Spanned.SPAN_COMPOSING);
        }
        return base != was;
    }
    private static int clamp(int v, int n) { return Math.max(0, Math.min(v, n)); }

    int selStart() { return Selection.getSelectionStart(window); }
    int selEnd() { return Selection.getSelectionEnd(window); }
    int composingStart() { return getComposingSpanStart(window); }
    int composingEnd() { return getComposingSpanEnd(window); }
    /** The keyboard is to hear the selection once its batch of edits is over. */
    boolean holds() { if (batch > 0) { due = true; return true; } return false; }

    private boolean marked() { return code.f.markedTo > code.f.marked; }
    private boolean off() { return code.readOnly(); }
    /** A place of the window as a byte of the text. */
    private int byteOf(int i) { return code.text.byteAt(base + Math.max(0, i)); }

    @Override public boolean beginBatchEdit() { batch++; return true; }
    @Override public boolean endBatchEdit() {
        if (batch > 0) batch--;
        if (batch == 0 && due) { due = false; code.tellKeyboard(); }
        return batch > 0;
    }

    @Override public boolean commitText(CharSequence text, int position) {
        if (off()) return true;
        String s = text == null ? "" : text.toString();
        if (!marked() && "\t".equals(s)) { code.run(VeinCodeKeys.INDENT, false); return true; }
        if (!marked() && "\n".equals(s)) { code.run(VeinCodeKeys.NEWLINE, false); return true; }
        code.typeOver(s, -1, -1);
        return true;
    }
    @Override public boolean setComposingText(CharSequence text, int position) {
        if (off()) return true;
        String s = text == null ? "" : text.toString();
        if (s.isEmpty() && !marked()) return true;
        code.compose(s, s.length(), 0, -1, -1);
        return true;
    }
    @Override public boolean setComposingRegion(int start, int end) {
        if (off()) return true;
        int a = Math.max(0, Math.min(start, end)), b = Math.min(window.length(), Math.max(start, end));
        if (marked()) { if (a == composingStart() && b == composingEnd()) return true; code.commit(); }
        if (b <= a) return true;
        int from = byteOf(a), to = byteOf(b);
        String s = code.text.text(from, to);
        code.compose(s, s.length(), 0, from, to);
        return true;
    }
    @Override public boolean finishComposingText() {
        if (marked()) code.commit();
        return true;
    }
    @Override public boolean deleteSurroundingText(int before, int after) {
        if (off()) return true;
        int a = selStart(), b = selEnd();
        if (a < 0 || b < 0) return true;
        int lo = Math.min(a, b), hi = Math.max(a, b);
        // A backspace: the editor's, which knows brackets in pairs and the other carets.
        if (!marked() && lo == hi && after == 0 && before > 0 && before <= 2 && lo - before >= 0
            && (before == 1 || Character.isHighSurrogate(window.charAt(lo - 2)))) { code.run(VeinCodeKeys.BACKSPACE, false); return true; }
        int afterFrom = byteOf(hi), afterTo = byteOf(Math.min(window.length(), hi + Math.max(0, after)));
        int beforeFrom = byteOf(Math.max(0, lo - Math.max(0, before))), beforeTo = byteOf(lo);
        if (afterTo > afterFrom) code.typeOver("", afterFrom, afterTo);
        if (beforeTo > beforeFrom) code.typeOver("", beforeFrom, beforeTo);
        return true;
    }
    @Override public boolean deleteSurroundingTextInCodePoints(int before, int after) {
        int a = selStart(), b = selEnd();
        if (a < 0 || b < 0) return true;
        int lo = Math.min(a, b), hi = Math.max(a, b);
        int back = 0, i = lo;
        for (int k = 0; k < before && i > 0; k++) { int c = Character.codePointBefore(window, i); i -= Character.charCount(c); back += Character.charCount(c); }
        int on = 0, j = hi;
        for (int k = 0; k < after && j < window.length(); k++) { int c = Character.codePointAt(window, j); j += Character.charCount(c); on += Character.charCount(c); }
        return deleteSurroundingText(back, on);
    }
    @Override public boolean setSelection(int start, int end) {
        if (marked()) return true;
        int n = window.length();
        code.selectFromTo(byteOf(clamp(start, n)), byteOf(clamp(end, n)), false);
        return true;
    }
    @Override public boolean performContextMenuAction(int id) {
        if (id == android.R.id.selectAll) code.run(VeinCodeKeys.SELECT_ALL, false);
        else if (id == android.R.id.copy) code.run(VeinCodeKeys.COPY, false);
        else if (id == android.R.id.cut) { if (!off()) code.run(VeinCodeKeys.CUT, false); }
        else if (id == android.R.id.paste || id == android.R.id.pasteAsPlainText) { if (!off()) code.paste(); }
        else return false;
        return true;
    }
    @Override public boolean performEditorAction(int action) {
        if (!off() && !marked()) code.run(VeinCodeKeys.NEWLINE, false);
        return true;
    }
    @Override public ExtractedText getExtractedText(ExtractedTextRequest request, int flags) { return null; }
    @Override public boolean sendKeyEvent(KeyEvent e) { return code.dispatchKeyEvent(e); }
    @Override public boolean requestCursorUpdates(int mode) { return false; }
}
