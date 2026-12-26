package io.github.atresnjo.vein;

import android.os.Build;
import android.view.View;
import android.view.ViewParent;
import android.window.BackEvent;
import android.window.OnBackAnimationCallback;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

/**
 * The back gesture and the back button. What takes it, front first: the top overlay that listens to it, then in the
 * sheet or window on top, or else in the app, the innermost stack that can go back, columns collapsed past the first,
 * and tabs past the first; then the sheet or window itself. From Android 13 on a callback is registered only while
 * something takes it, so that Android shows its own preview of going home otherwise; from 14 on the top page or sheet
 * follows the finger before it is let go.
 */
final class VeinNavBack {
    private VeinNavBack() {}

    // ---- What takes it

    private static boolean isIn(View v, View root) {
        if (root == null) return true;
        for (View at = v; at != null; at = at.getParent() instanceof View ? (View) at.getParent() : null) if (at == root) return true;
        return false;
    }
    private static int depth(View v) { int n = 0; for (ViewParent p = v.getParent(); p != null; p = p.getParent()) n++; return n; }
    /** The sheet or window on top that is open, or null. */
    static View surface() {
        VeinNavLayer l = VeinNavLayer.sheets;
        if (l == null) return null;
        for (int i = l.getChildCount() - 1; i >= 0; i--) {
            View k = l.getChildAt(i);
            if (k instanceof VeinSheet && ((VeinSheet) k).open()) return k;
            if (k instanceof VeinNavWindow && ((VeinNavWindow) k).open()) return k;
        }
        return null;
    }
    /** The owner inside `surface` that goes back first: stacks and columns, the innermost and rightmost first, then tabs. */
    private static VeinNav.Owner owner(View surface) {
        VeinNav.Owner best = null;
        int bestRank = -1, bestDepth = -1, bestX = Integer.MIN_VALUE;
        for (VeinNav.Owner o : VeinNav.allOwners()) {
            View v = (View) o;
            if (v.getWindowToken() == null || !v.isShown() || !isIn(v, surface != null ? surface : Vein.root) || !o.back(false)) continue;
            int rank = o instanceof VeinNavTabs ? 0 : 1, d = depth(v);
            int[] at = new int[2];
            v.getLocationInWindow(at);
            if (rank > bestRank || (rank == bestRank && (d > bestDepth || (d == bestDepth && at[0] > bestX)))) { best = o; bestRank = rank; bestDepth = d; bestX = at[0]; }
        }
        return best;
    }
    static Object front() {
        VeinNavOverlay o = VeinNavOverlay.frontTaker();
        if (o != null) return o;
        View s = surface();
        VeinNav.Owner w = owner(s);
        if (w != null) return w;
        if (s != null) return s;
        return VeinFieldKeys.escaper(); // last: a node of the app that takes Escape
    }
    /** What `front` answers when a node of the app takes the back gesture as Escape. */
    private static boolean escapes(Object f) {
        return f instanceof View && !(f instanceof VeinNavOverlay) && !(f instanceof VeinNav.Owner) && !(f instanceof VeinSheet) && !(f instanceof VeinNavWindow);
    }
    /** Does what the back gesture does; true when something took it. */
    static boolean take() {
        Object f = front();
        if (f instanceof VeinNavOverlay) return ((VeinNavOverlay) f).escape();
        if (f instanceof VeinNav.Owner) return ((VeinNav.Owner) f).back(true);
        if (f instanceof VeinSheet) { ((VeinSheet) f).tryClose(VeinNav.GONE_ESCAPE); return true; }
        if (f instanceof VeinNavWindow) { ((VeinNavWindow) f).askClose(); return true; }
        if (escapes(f)) { VeinFieldKeys.escape((View) f); return true; }
        return false;
    }
    /** Escape on a hardware keyboard: overlays, then the sheet or window on top. */
    static boolean escape() {
        VeinNavOverlay o = VeinNavOverlay.frontTaker();
        if (o != null) return o.escape();
        View s = surface();
        if (s instanceof VeinSheet) { ((VeinSheet) s).tryClose(VeinNav.GONE_ESCAPE); return true; }
        if (s instanceof VeinNavWindow) { ((VeinNavWindow) s).askClose(); return true; }
        return false;
    }
    /** The top page of the stack in front, whose status bar and rotation count. */
    static VeinNavPage frontPage() {
        View s = surface();
        VeinNavStack best = null;
        int bestDepth = -1;
        for (VeinNav.Owner o : VeinNav.allOwners()) {
            if (!(o instanceof VeinNavStack)) continue;
            VeinNavStack st = (VeinNavStack) o;
            if (st.gone || st.top == null || st.getWindowToken() == null || !st.isShown() || !isIn(st, s != null ? s : Vein.root)) continue;
            int d = depth(st);
            if (d > bestDepth) { best = st; bestDepth = d; }
        }
        return best == null ? null : best.top;
    }

    // ---- Android 13 and later: the callback, while something takes it

    private static boolean queued;
    private static Object callback;
    private static OnBackInvokedDispatcher on;

    static void update() {
        if (queued) return;
        queued = true;
        VeinNav.later(() -> { queued = false; apply(); });
    }
    private static void apply() {
        if (Build.VERSION.SDK_INT < 33 || Vein.activity == null) return;
        boolean want = front() != null;
        OnBackInvokedDispatcher d = Vein.activity.getOnBackInvokedDispatcher();
        if (want && d == on) return;
        if (on != null && callback != null) { try { on.unregisterOnBackInvokedCallback((OnBackInvokedCallback) callback); } catch (RuntimeException ignored) {} }
        on = null;
        if (!want) return;
        if (callback == null) callback = Build.VERSION.SDK_INT >= 34 ? new Animated() : (OnBackInvokedCallback) VeinNavBack::invoked;
        d.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, (OnBackInvokedCallback) callback);
        on = d;
    }
    /** Let go: the host's Blood asks what takes it, which is `take`. Nothing does any more: Android's own way. */
    private static void invoked() {
        if (!Vein.back() && Vein.activity != null) { if (Vein.activity.isTaskRoot()) Vein.activity.moveTaskToBack(false); else Vein.activity.finish(); }
        update();
    }

    /** Android 14's predictive back: the page or sheet in front follows the finger. */
    private static final class Animated implements OnBackAnimationCallback {
        private Object target;
        @Override public void onBackStarted(BackEvent e) {
            Object f = front();
            target = null;
            if (f instanceof VeinNavStack && ((VeinNavStack) f).previewStart()) target = f;
            else if (f instanceof VeinSheet) target = f;
        }
        @Override public void onBackProgressed(BackEvent e) {
            float p = e.getProgress();
            if (target instanceof VeinNavStack) ((VeinNavStack) target).preview(p, e.getSwipeEdge() == BackEvent.EDGE_LEFT);
            else if (target instanceof VeinSheet) ((VeinSheet) target).preview(p);
        }
        @Override public void onBackCancelled() {
            if (target instanceof VeinNavStack) ((VeinNavStack) target).previewCancel();
            else if (target instanceof VeinSheet) ((VeinSheet) target).previewCancel();
            target = null;
        }
        @Override public void onBackInvoked() {
            Object t = target;
            target = null;
            invoked();
            // The app kept the page, or was only asked: it goes back where it was.
            if (t instanceof VeinNavStack) VeinNav.later(() -> { if (((VeinNavStack) t).previewing()) ((VeinNavStack) t).previewCancel(); });
            if (t instanceof VeinSheet) VeinNav.later(() -> ((VeinSheet) t).previewCancel());
        }
    }
}
