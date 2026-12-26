package io.github.atresnjo.vein;

import android.graphics.RectF;
import android.view.View;
import android.view.ViewParent;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Where a node is seen right now, and scrolling to it (vein/place.blood): the services `place` and `place.reveal`. The
 * host calls them after the batch, when all frames are set. They look when they are asked and keep nothing.
 */
final class VeinDrawPlace {
    private VeinDrawPlace() {}
    private static final int START = 0, CENTER = 1, END = 2, NEAREST = 3;

    /** The scroll view whose content `v` is. */
    private static VeinGestureScroll scroll(View v) {
        ViewParent p = v.getParent();
        return p instanceof VeinGestureScroll && ((VeinGestureScroll) p).content == v ? (VeinGestureScroll) p : null;
    }
    /** `r` of `v` in the view around it, as `v` is drawn at this moment. */
    private static View up(View v, RectF r) {
        if (!v.getMatrix().isIdentity()) v.getMatrix().mapRect(r);
        r.offset(v.getLeft(), v.getTop());
        if (!(v.getParent() instanceof View)) return null;
        View p = (View) v.getParent();
        r.offset(-p.getScrollX(), -p.getScrollY());
        return p;
    }
    private static void put(ByteBuffer b, RectF r, float d) { b.putFloat(r.left / d).putFloat(r.top / d).putFloat(r.width() / d).putFloat(r.height() / d); }

    /** `rtl`: the content of its window starts at the right. */
    static void place(int request, View v, boolean rtl) {
        if (v == null || !v.isAttachedToWindow()) { VeinSystem.reply(request, 1, new byte[0]); return; }
        float d = VeinDraw.density();
        View top = Vein.root != null ? Vein.root : v.getRootView();
        RectF r = new RectF(0, 0, v.getWidth(), v.getHeight()), scrolled = new RectF();
        int has = 0;
        View p = v;
        while (p != null && p != top) {
            VeinGestureScroll s = has == 0 ? scroll(p) : null;
            if (s != null) {
                // Now it is in the content of that scroll view, wherever it is scrolled to.
                has = 1;
                scrolled.set(r);
                if (s.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL) scrolled.offsetTo(p.getWidth() - r.right, r.top);
            }
            p = up(p, r);
        }
        if (p == null) {
            // Something over the root: its place is counted from the root's.
            int[] a = new int[2], b = new int[2];
            v.getRootView().getLocationOnScreen(a);
            top.getLocationOnScreen(b);
            r.offset(a[0] - b[0], a[1] - b[1]);
        }
        if (rtl) r.offsetTo(top.getWidth() - r.right, r.top);
        ByteBuffer out = ByteBuffer.allocate(52).order(ByteOrder.LITTLE_ENDIAN).putInt(has);
        put(out, r, d);
        put(out, scrolled, d);
        put(out, new RectF(), d); // the screen is the Mac's
        VeinSystem.reply(request, 0, out.array());
    }

    /** Where what shows, `room` long, begins for something at `at` to be at `place`; it begins at `from` now. */
    private static float aimed(int place, float at, float size, float from, float room) {
        float end = at + size - room;
        if (place == START) return at;
        if (place == CENTER) return at + (size - room) / 2;
        if (place == END) return end;
        // Whole in view already, or all there is to see.
        if (at >= from && end <= from || at <= from && end >= from) return from;
        return (at < from) == (size > room) ? end : at; // the edge it is past, or its other one when it is longer than the view
    }
    static void reveal(View v, int down, int across, float margin, boolean animated) {
        if (v == null || !v.isAttachedToWindow()) return;
        float m = margin * VeinDraw.density();
        RectF r = new RectF(-m, -m, v.getWidth() + m, v.getHeight() + m);
        boolean glides = animated && !VeinDraw.still();
        for (View p = v; p != null; ) {
            VeinGestureScroll s = scroll(p);
            if (s == null) { p = up(p, r); continue; }
            // As large as it is zoomed, and where it sits: what it is scrolled by is counted in that.
            if (!p.getMatrix().isIdentity()) p.getMatrix().mapRect(r);
            // Blood counts from the side the content starts from.
            int side = s.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL && across != CENTER && across != NEAREST ? END - across : across;
            int x = s.getScrollX(), y = s.getScrollY();
            int toX = Math.max(s.minX(), Math.min(s.maxX(), Math.round(aimed(side, r.left, r.width(), x, s.getWidth()))));
            int toY = Math.max(s.minY(), Math.min(s.maxY(), Math.round(aimed(down, r.top, r.height(), y, s.getHeight()))));
            if (toX != x || toY != y) s.go(toX, toY, glides);
            // The scroll views around it go by where this one brings it.
            r.offset(p.getLeft() - toX, p.getTop() - toY);
            p = s;
        }
    }
}
