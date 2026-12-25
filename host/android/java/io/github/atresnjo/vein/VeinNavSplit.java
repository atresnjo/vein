package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;

/**
 * A split view (`navsplit`), Material's list and detail: the columns side by side where there are 600 dp across, the
 * sidebar only where the app wants it and, beside a content column, where there are 1000. Narrower, the columns
 * collapse into one, the app's front column, and going back goes to the column before it.
 */
final class VeinNavSplit extends ViewGroup implements Vein.Holder, VeinNav.Owner {
    static final int THREE = 1, SIDEBAR = 2;
    final int slot;
    final Columns columns;
    int flags, front;
    /** The sidebar's least, ideal and largest width, then the content column's, in pixels; 0 is Material's. */
    float[] widths = new float[6];
    private boolean collapsed, moving;
    private int shownFront = -1;
    private final Paint line = new Paint();
    private final ArrayList<Integer> edges = new ArrayList<>();

    VeinNavSplit(Context c, int slot) {
        super(c);
        this.slot = slot;
        columns = new Columns(c);
        addView(columns);
        setWillNotDraw(false);
        setClipChildren(true);
        VeinNav.own(this);
    }
    @Override public ViewGroup inside() { return columns; }
    @Override public void frame(int l, int t, int r, int b) { VeinBox.place(this, l, t, r, b); }

    void set(int flags, int front, float[] widths) {
        this.flags = flags; this.front = front;
        if (widths != null && widths.length == 6) this.widths = widths;
        VeinNav.changed();
    }
    private ArrayList<VeinNavColumn> sorted() {
        ArrayList<VeinNavColumn> all = new ArrayList<>();
        for (int i = 0; i < columns.getChildCount(); i++) {
            View k = columns.getChildAt(i);
            if (k instanceof VeinNavColumn && !((VeinNavColumn) k).gone) all.add((VeinNavColumn) k);
        }
        all.sort((a, b) -> Integer.compare(a.index, b.index));
        return all;
    }
    private VeinNavColumn of(int index) { for (VeinNavColumn c : sorted()) if (c.index == index) return c; return null; }

    @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { arrange(); }
    private int width(int at, int fallback) {
        float least = widths[at], ideal = widths[at + 1], most = widths[at + 2];
        float w = ideal > 0 ? ideal : fallback;
        if (least > 0) w = Math.max(w, least);
        if (most > 0) w = Math.min(w, most);
        return Math.round(w);
    }
    @Override public void arrange() {
        int w = getWidth(), h = getHeight();
        VeinNav.place(columns, 0, 0, w, h);
        boolean three = (flags & THREE) != 0;
        collapsed = w < VeinNav.dp(600);
        edges.clear();
        ArrayList<VeinNavColumn> all = sorted();
        if (collapsed) {
            VeinNavColumn f = of(front);
            if (f == null && !all.isEmpty()) f = all.get(all.size() - 1);
            for (VeinNavColumn c : all) { VeinNav.place(c, 0, 0, w, h); if (c != f && !moving) c.show(false); }
            if (f != null) f.show(true);
            invalidate();
            return;
        }
        boolean side = (flags & SIDEBAR) != 0 && (!three || w >= VeinNav.dp(1000));
        int sw = side ? width(0, VeinNav.dp(320)) : 0, cw = three ? width(3, VeinNav.dp(320)) : 0;
        if (sw + cw > w - VeinNav.dp(240)) { cw = Math.min(cw, Math.max(0, w - sw - VeinNav.dp(240))); }
        boolean right = VeinNav.rtl(this);
        int x = 0;
        for (int k = 0; k < 3; k++) {
            VeinNavColumn c = of(k);
            int span = k == 0 ? sw : k == 1 ? cw : w - sw - cw;
            if (c == null) continue;
            if (span <= 0) { c.show(false); continue; }
            int l = right ? w - x - span : x;
            VeinNav.place(c, l, 0, l + span, h);
            c.rest();
            c.show(true);
            x += span;
            if (x < w) edges.add(right ? w - x : x);
        }
        invalidate();
    }
    @Override protected void dispatchDraw(Canvas c) {
        super.dispatchDraw(c);
        line.setColor(VeinNav.outlineVariant());
        float px = Math.max(1, Vein.density);
        for (int e : edges) c.drawRect(e - px / 2, 0, e + px / 2, getHeight(), line);
    }
    @Override public int[] covers(VeinNavRoom r) { return new int[4]; }

    /** After a batch: where the columns are collapsed, the front column comes in as a page would. */
    void settle() {
        arrange();
        if (!collapsed) { shownFront = front; return; }
        if (shownFront == front || shownFront < 0) { shownFront = front; return; }
        VeinNavColumn to = of(front), was = of(shownFront);
        boolean back = front < shownFront;
        shownFront = front;
        if (to == null || was == null || VeinNav.calm() || !isShown()) { if (was != null && was != to) was.show(false); return; }
        float w = getWidth() * (VeinNav.rtl(this) ? -1 : 1);
        VeinNavColumn upper = back ? was : to;
        upper.setTranslationZ(1);
        moving = true;
        was.show(true);
        to.show(true);
        to.setTranslationX(back ? -w / 3 : w);
        to.animate().translationX(0).setDuration(back ? 250 : 350).setInterpolator(VeinNav.EMPHASIZED).start();
        was.animate().translationX(back ? w : -w / 3).setDuration(back ? 250 : 350).setInterpolator(VeinNav.EMPHASIZED).withEndAction(() -> {
            moving = false;
            was.rest(); to.rest();
            if (was != of(front)) was.show(false);
        }).start();
    }

    /** Collapsed, back goes from the front column to the one before it. */
    @Override public boolean back(boolean act) {
        if (!collapsed || !isShown()) return false;
        int to = -1;
        for (VeinNavColumn c : sorted()) if (c.index < front) to = Math.max(to, c.index);
        if (to < 0) return false;
        if (act) VeinNav.emit(this, VeinNav.ON_NAV_SPLIT, to, VeinNav.word(0));
        return true;
    }

    final class Columns extends ViewGroup {
        Columns(Context c) { super(c); }
        @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
        @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {}
        @Override public void onViewAdded(View v) { super.onViewAdded(v); VeinNav.changed(); }
        @Override public void onViewRemoved(View v) { super.onViewRemoved(v); VeinNav.changed(); }
    }
}
