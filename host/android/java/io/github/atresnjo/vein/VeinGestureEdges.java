package io.github.atresnjo.vein;

import android.graphics.Point;
import android.graphics.Rect;
import android.os.Build;
import android.view.View;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.WindowInsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.WeakHashMap;

/**
 * Which parts of the screen's left and right edge are kept from the system's back gesture, for what a finger drags
 * sideways there. Android gives an app 200 dp of each edge, and of more only the lowest 200. So that is shared out here:
 * the smallest first (a switch, a slider, a tab), whole; what is taller than what is left (a map, a page) has it at its
 * middle, and above and below that a swipe from the edge goes back. From Android 10.
 */
final class VeinGestureEdges {
    private VeinGestureEdges() {}

    /** A view that says itself whether a finger drags something of it sideways now. */
    interface Sideways { boolean sideways(); }

    /** Why a view keeps the edge: its node drags, it is a tab of the dock, or it is `Sideways`. */
    static final int NODE = 1, DOCK = 2, OWN = 4;
    private static final int MOST = 200, LEAST = 24; // dp

    private static final WeakHashMap<View, Integer> views = new WeakHashMap<>();
    private static View heard;
    private static boolean due;
    private static final ViewTreeObserver.OnPreDrawListener drawn = () -> { soon(); return true; };

    static void keep(View v, int why, boolean on) {
        if (Build.VERSION.SDK_INT < 29 || v == null) return;
        Integer had = views.get(v);
        int was = had == null ? 0 : had, now = on ? was | why : was & ~why;
        if (now == was) return;
        if (now != 0) views.put(v, now); else { views.remove(v); give(v, Collections.emptyList()); }
        hear();
        soon();
    }
    /** Things move, come and go: it looks again soon after the window was drawn. */
    private static void hear() {
        View root = views.isEmpty() ? null : Vein.root;
        if (root == heard) return;
        if (heard != null) heard.getViewTreeObserver().removeOnPreDrawListener(drawn);
        heard = root;
        if (root != null) root.getViewTreeObserver().addOnPreDrawListener(drawn);
    }
    /** Another activity has the views. */
    static void moved() { if (Build.VERSION.SDK_INT >= 29) hear(); }
    private static void soon() {
        if (due) return;
        due = true;
        Vein.main.postDelayed(VeinGestureEdges::share, 100);
    }

    private static final class One {
        final View v;
        final Rect seen; // in the window
        final Point at;
        final ArrayList<Rect> keeps = new ArrayList<>();
        One(View v, Rect seen, Point at) { this.v = v; this.seen = seen; this.at = at; }
    }
    private static void share() {
        due = false;
        View root = Vein.root;
        WindowInsets in = root == null ? null : root.getRootWindowInsets();
        if (in == null) return;
        @SuppressWarnings("deprecation") android.graphics.Insets edge = in.getSystemGestureInsets();
        View window = root.getRootView();
        ArrayList<One> all = new ArrayList<>();
        for (View v : new ArrayList<>(views.keySet())) {
            Integer why = views.get(v);
            boolean drags = why != null && ((why & ~OWN) != 0 || v instanceof Sideways && ((Sideways) v).sideways());
            Rect seen = new Rect();
            Point at = new Point();
            boolean shows = drags && v.isShown() && v.getRootView() == window && !behind(v) && v.getGlobalVisibleRect(seen, at);
            if (shows) all.add(new One(v, seen, at)); else give(v, Collections.emptyList());
        }
        all.sort(Comparator.comparingInt(o -> o.seen.height()));
        // Without gestures, with buttons for back and home, the edges are 0 wide and nothing has to be kept.
        share(all, 0, edge.left);
        share(all, window.getWidth() - edge.right, window.getWidth());
        for (One o : all) give(o.v, o.keeps);
    }
    private static void share(ArrayList<One> all, int from, int to) {
        float d = Vein.density;
        int left = Math.round(MOST * d);
        for (One o : all) {
            int l = Math.max(o.seen.left, from), r = Math.min(o.seen.right, to);
            if (l >= r) continue;
            int h = Math.min(o.seen.height(), left);
            if (h < o.seen.height() && h < LEAST * d) return;
            int t = o.seen.top + (o.seen.height() - h) / 2;
            left -= h;
            Rect k = new Rect(l, t, r, t + h);
            k.offset(-o.at.x, -o.at.y);
            o.keeps.add(k);
        }
    }
    private static void give(View v, List<Rect> keeps) { if (!v.getSystemGestureExclusionRects().equals(keeps)) v.setSystemGestureExclusionRects(keeps); }
    /** Behind a modal sheet, window or overlay (`VeinAccess.modal`): no finger comes there. */
    private static boolean behind(View v) {
        for (View c = v; c != null; ) {
            ViewParent p = c.getParent();
            boolean layer = c == Vein.root || c instanceof VeinNavLayer || p instanceof VeinNavLayer;
            if (layer && c.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS) return true;
            c = p instanceof View ? (View) p : null;
        }
        return false;
    }
}
