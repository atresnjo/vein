package io.github.atresnjo.vein;

import android.content.Context;
import android.view.View;
import android.view.ViewParent;

/**
 * A view of the app's in the rich text editor's text: `rich_node`, room for an atom, a picture or a table, which the
 * editor keeps where the atom stands; or `rich_spot`, what the app puts beside a place of the text (`place` is -1 for
 * one the app places itself, by the selection's box). The host lays both out where Blood says, at the top left of the
 * editor; the editor moves them to their place with `VeinMotion`'s shift, so motion and looks still work on them.
 */
final class VeinRichEditNode extends VeinBox {
    final boolean spot;
    int number;
    int place = -1;
    boolean line;
    /** Where the editor wants it in its content, and how far that is scrolled. */
    float x, y, scroll;
    boolean placed;

    VeinRichEditNode(Context c, int slot, boolean spot) {
        super(c, slot);
        this.spot = spot;
    }

    static View node(int slot) { return new VeinRichEditNode(Vein.context, slot, false); }
    static View spot(int slot) { return new VeinRichEditNode(Vein.context, slot, true); }

    /** `rich_node`: its number. `rich_spot`: a place in the text and whether at the left of its line, or nothing. */
    static void set(View v, byte[] args) {
        if (!(v instanceof VeinRichEditNode)) return;
        VeinRichEditNode n = (VeinRichEditNode) v;
        VeinRich.In r = new VeinRich.In(args);
        if (!n.spot) n.number = r.u32();
        else if (r.more()) { n.place = r.u32(); n.line = r.flag(); }
        else n.place = -1;
        n.told();
    }

    /** The editor it is in. */
    VeinRichEdit editor() {
        for (ViewParent p = getParent(); p != null; p = p.getParent()) if (p instanceof VeinRichEdit) return (VeinRichEdit) p;
        return null;
    }
    private void told() { VeinRichEdit e = editor(); if (e != null) e.later(); }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        if (!spot) told();
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        super.onLayout(changed, l, t, r, b);
        if (placed) shift();
    }

    /** Puts it at `x`, `y` of the editor's content, which is scrolled by `scroll`. */
    void moveTo(float x, float y, float scroll) { this.x = x; this.y = y; this.scroll = scroll; placed = true; shift(); }
    /** Lets the host's place in the content stand: a spot the app places by itself. */
    void stay(float scroll) { moveTo(getLeft(), getTop(), scroll); }
    /** The editor's content scrolled. */
    void slide(float scroll) { if (placed && scroll != this.scroll) { this.scroll = scroll; shift(); } }
    private void shift() {
        VeinMotion.State s = VeinMotion.state(this);
        float sx = Math.round(x - getLeft()), sy = Math.round(y - scroll - getTop());
        if (s.shiftX == sx && s.shiftY == sy) return;
        s.shiftX = sx; s.shiftY = sy;
        VeinMotion.place(this, s);
    }
}
