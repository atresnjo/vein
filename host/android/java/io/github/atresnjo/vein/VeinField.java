package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Rect;
import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.widget.EditText;

/** A field of the app: one line of text, never a line break, in an `EditText`. What it does is `VeinFieldEntry`'s, which an area shares. */
public class VeinField extends EditText {
    final int slot;
    final VeinFieldEntry entry;

    VeinField(Context c, int slot) {
        super(c);
        this.slot = slot;
        this.entry = new VeinFieldEntry(this, slot, true);
    }
    /** The view of a node of its kind. */
    static View make(int slot) { return new VeinField(Vein.context, slot); }

    /** What a field or an area has of its `VeinFieldEntry`, for the host's calls; null for another view. */
    static VeinFieldEntry entryOf(View v) { return v instanceof VeinField ? ((VeinField) v).entry : v instanceof VeinArea ? ((VeinArea) v).entry : null; }
    /** Facet 171, the bytes of an `Input` with its colors resolved; null without. */
    static void look(View v, byte[] input) { VeinFieldEntry e = entryOf(v); if (e != null) e.look(input); }
    /** Facet 172: the bytes of the value to select, once it is shown. */
    static void want(View v, int from, int to, boolean wants) { VeinFieldEntry e = entryOf(v); if (e != null) e.want(from, to, wants); }
    /** After the batch: the selection asked for, if it can be made now. */
    static void pick(View v) { VeinFieldEntry e = entryOf(v); if (e != null) e.pick(); }
    /** Facet 173: the events it is to tell. */
    static void hear(View v, int what) { VeinFieldEntry e = entryOf(v); if (e != null) e.hear(what); }
    /** `OP_VALUE`: whether it is enabled. */
    static void enable(View v, boolean on) { VeinFieldEntry e = entryOf(v); if (e != null) e.enable(on); }

    /** `OP_PAINT`, by way of `Vein.paint`. */
    void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) { entry.paint(bg, hover, border, borderPx, radiusPx, flags); }

    // TextView asks while it is made, before `entry` is there.
    @Override public boolean onCheckIsTextEditor() { return (entry == null || !entry.readOnly()) && super.onCheckIsTextEditor(); }
    @Override public InputConnection onCreateInputConnection(EditorInfo info) {
        if (entry.readOnly()) return null;
        return entry.connect(super.onCreateInputConnection(info), info);
    }
    @Override protected void onSelectionChanged(int start, int end) {
        super.onSelectionChanged(start, end);
        if (entry != null) entry.moved(); // TextView calls it while it is made, before `entry` is there
    }
    @Override protected void onScrollChanged(int l, int t, int ol, int ot) { super.onScrollChanged(l, t, ol, ot); if (entry != null) entry.moved(); }
    @Override protected void onFocusChanged(boolean now, int direction, Rect from) {
        super.onFocusChanged(now, direction, from);
        if (entry != null) entry.focused(now);
    }
    @Override public boolean onTextContextMenuItem(int id) {
        if (entry.readOnly() && (id == android.R.id.paste || id == android.R.id.pasteAsPlainText || id == android.R.id.cut)) return true;
        if ((id == android.R.id.paste || id == android.R.id.pasteAsPlainText) && entry.paste(id)) return true;
        return super.onTextContextMenuItem(id);
    }
    private boolean tookEnter;
    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_NUMPAD_ENTER) {
            tookEnter = entry.enter(e.isShiftPressed() || e.isAltPressed(), e.isCtrlPressed() || e.isMetaPressed());
            if (tookEnter) return true;
        }
        return super.onKeyDown(code, e);
    }
    @Override public boolean onKeyUp(int code, KeyEvent e) {
        if ((code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_NUMPAD_ENTER) && tookEnter) { tookEnter = false; return true; }
        return super.onKeyUp(code, e);
    }
    @Override public void getFocusedRect(Rect r) {
        // Android's search for the next view to focus measures by this; an unfocused field is all of itself, not its caret.
        if (isFocused()) super.getFocusedRect(r); else getDrawingRect(r);
    }
}
