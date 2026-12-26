package io.github.atresnjo.vein;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;

/**
 * A page, a tab or a column: Blood lays out what is in it at the size the host gives it, its room, and tells it the
 * safe area inside: under the bars of what holds it and of the window, above the keyboard. Its owner places it; Blood's
 * frame for it is only what it was told. What is in it goes into `content`, a box.
 */
abstract class VeinNavRoom extends ViewGroup implements Vein.Holder {
    final int slot;
    final VeinBox content;
    int index, flags;
    /** Blood took it away. */
    boolean gone;
    /** The safe area it told, in pixels from its edges, the size, and the density they were in. */
    final int[] safe = new int[4];
    private int toldW = -1, toldH = -1;
    private float toldD;
    private final int[] toldSafe = {-1, -1, -1, -1};

    VeinNavRoom(Context c, int slot) {
        super(c);
        this.slot = slot;
        content = new VeinBox(c, slot);
        addView(content);
        setClipChildren(false);
        setClipToPadding(false);
    }

    @Override public ViewGroup inside() { return content; }
    @Override public void frame(int l, int t, int r, int b) {}

    @Override protected void onMeasure(int w, int h) {
        setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h));
        content.measure(MeasureSpec.makeMeasureSpec(getMeasuredWidth(), MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(getMeasuredHeight(), MeasureSpec.EXACTLY));
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { content.layout(0, 0, r - l, b - t); }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); VeinNav.changed(); }

    /** Tells Blood its size and safe area when they are other than it told last: true when it did. */
    boolean report(VeinNav.Owner owner) {
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0 || gone || getWindowToken() == null) return false;
        int[] s = VeinNav.safeOf(this);
        int[] more = owner == null ? new int[4] : owner.covers(this);
        for (int i = 0; i < 4; i++) safe[i] = Math.max(s[i], more[i]);
        float d = Vein.density;
        if (w == toldW && h == toldH && d == toldD && java.util.Arrays.equals(safe, toldSafe)) return false;
        toldW = w; toldH = h; toldD = d;
        System.arraycopy(safe, 0, toldSafe, 0, 4);
        VeinNav.emit(this, VeinNav.ON_NAV_SIZE, 0, VeinNav.floats(w / d, h / d, safe[0] / d, safe[1] / d, safe[2] / d, safe[3] / d));
        return true;
    }
    /** It shows or not; what is hidden keeps its views, where they are scrolled to, and is left out of touch and of
     *  TalkBack. A field in it gives up the keyboard. */
    void show(boolean on) {
        int v = on ? View.VISIBLE : View.INVISIBLE;
        if (getVisibility() == v) return;
        if (!on) { View f = findFocus(); if (f != null) f.clearFocus(); }
        setVisibility(v);
    }
    /** Back where it belongs and all of it to be seen, after a move. */
    void rest() {
        setTranslationX(0); setTranslationY(0); setScaleX(1); setScaleY(1); setAlpha(1); setClipBounds(null); setTranslationZ(0);
    }
}
