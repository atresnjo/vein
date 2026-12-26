package io.github.atresnjo.vein;

import android.graphics.Rect;
import android.os.Build;
import android.view.View;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction;

/**
 * Scroll views for TalkBack and Switch Access: A6's `VeinGestureScroll`, which scrolls by itself, says where it is and
 * how far it goes, and scrolls a page for the actions forward, backward and by direction. What TalkBack goes to comes
 * into sight in every scroll view around it.
 */
final class VeinAccessScroll {
    private VeinAccessScroll() {}

    private static boolean tall(VeinGestureScroll s) { return s.maxY() > s.minY() && s.scrolls(false); }
    private static boolean wide(VeinGestureScroll s) { return s.maxX() > s.minX() && s.scrolls(true); }
    private static boolean rtl(View v) { return v.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL; }

    static void describe(VeinScroll v, AccessibilityNodeInfo info) {
        VeinGestureScroll s = VeinGestureScroll.of(v);
        if (s == null) return;
        boolean tall = tall(s), wide = wide(s);
        info.setClassName(wide && !tall ? "android.widget.HorizontalScrollView" : "android.widget.ScrollView");
        info.setScrollable(tall || wide);
        int x = s.getScrollX(), y = s.getScrollY();
        boolean r = rtl(s);
        // Forward is toward the end of what is read: down, or sideways from the side it starts.
        boolean down = tall && y < s.maxY(), up = tall && y > s.minY();
        boolean right = wide && x < s.maxX(), left = wide && x > s.minX();
        boolean on = down || (!tall && (r ? left : right)), back = up || (!tall && (r ? right : left));
        if (on) info.addAction(AccessibilityAction.ACTION_SCROLL_FORWARD);
        if (back) info.addAction(AccessibilityAction.ACTION_SCROLL_BACKWARD);
        if (Build.VERSION.SDK_INT >= 23) {
            if (down) info.addAction(AccessibilityAction.ACTION_SCROLL_DOWN);
            if (up) info.addAction(AccessibilityAction.ACTION_SCROLL_UP);
            if (right) info.addAction(AccessibilityAction.ACTION_SCROLL_RIGHT);
            if (left) info.addAction(AccessibilityAction.ACTION_SCROLL_LEFT);
        }
    }

    static void event(VeinScroll v, AccessibilityEvent e) {
        VeinGestureScroll s = VeinGestureScroll.of(v);
        if (s == null) return;
        e.setScrollable(tall(s) || wide(s));
        e.setScrollX(s.getScrollX() - s.minX());
        e.setScrollY(s.getScrollY() - s.minY());
        e.setMaxScrollX(s.maxX() - s.minX());
        e.setMaxScrollY(s.maxY() - s.minY());
    }

    /** The scroll actions: a page less a little, so that a line stays in sight. */
    static boolean perform(VeinScroll v, int action, VeinAccess.Said said) {
        VeinGestureScroll s = VeinGestureScroll.of(v);
        if (s == null || (said != null && said.steps)) return false;
        boolean tall = tall(s), wide = wide(s);
        int pageY = Math.max(1, Math.round(s.getHeight() * 0.8f)), pageX = Math.max(1, Math.round(s.getWidth() * 0.8f));
        float dx = 0, dy = 0;
        // `scroll` counts sideways from the side the content starts: right to left, plus goes left.
        boolean r = rtl(s);
        if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD) { if (tall) dy = pageY; else if (wide) dx = pageX; }
        else if (action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) { if (tall) dy = -pageY; else if (wide) dx = -pageX; }
        else if (Build.VERSION.SDK_INT >= 23 && action == android.R.id.accessibilityActionScrollDown) dy = pageY;
        else if (Build.VERSION.SDK_INT >= 23 && action == android.R.id.accessibilityActionScrollUp) dy = -pageY;
        else if (Build.VERSION.SDK_INT >= 23 && action == android.R.id.accessibilityActionScrollRight) dx = r ? -pageX : pageX;
        else if (Build.VERSION.SDK_INT >= 23 && action == android.R.id.accessibilityActionScrollLeft) dx = r ? pageX : -pageX;
        else return false;
        int x0 = s.getScrollX(), y0 = s.getScrollY();
        int ty = Math.round(Math.max(s.minY(), Math.min(s.maxY(), y0 + dy)));
        int physical = Math.round(r ? -dx : dx);
        int tx = Math.max(s.minX(), Math.min(s.maxX(), x0 + physical));
        if (tx == x0 && ty == y0) return false;
        VeinGestureScroll.scroll(s, 0, r ? -(tx - x0) : tx - x0, ty - y0, true);
        return true;
    }

    /** Brings `v` into sight in each scroll view around it; whether one moved. */
    static boolean reveal(View v) {
        boolean moved = false;
        View inner = v;
        for (ViewParent p = v.getParent(); p instanceof View; p = p.getParent()) {
            if (!(p instanceof VeinGestureScroll)) continue;
            VeinGestureScroll s = (VeinGestureScroll) p;
            if (inner.getWidth() == 0 && inner.getHeight() == 0) continue;
            Rect r = new Rect();
            inner.getDrawingRect(r);
            s.offsetDescendantRectToMyCoords(inner, r);
            int x = s.getScrollX(), y = s.getScrollY();
            int ty = y, tx = x;
            if (r.height() > s.getHeight() || r.top < y) ty = r.top; else if (r.bottom > y + s.getHeight()) ty = r.bottom - s.getHeight();
            if (r.width() > s.getWidth() || r.left < x) tx = r.left; else if (r.right > x + s.getWidth()) tx = r.right - s.getWidth();
            ty = Math.max(s.minY(), Math.min(s.maxY(), ty));
            tx = Math.max(s.minX(), Math.min(s.maxX(), tx));
            if (tx != x || ty != y) {
                boolean rt = rtl(s);
                VeinGestureScroll.scroll(s, 0, rt ? -(tx - x) : tx - x, ty - y, false);
                moved = true;
            }
            inner = s;
        }
        return moved;
    }
}
