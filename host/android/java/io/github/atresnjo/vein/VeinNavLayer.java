package io.github.atresnjo.vein;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.os.Bundle;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;

/**
 * The layers above the root, in the activity's content beside it: one for sheets and windows, and one for overlays above
 * that. Each holder fills its layer and places what it shows itself. What a layer does not hold goes through it to what is
 * below. The overlays' layer also sees where every touch goes down, for a menu at the finger and an overlay at the pointer.
 */
final class VeinNavLayer extends ViewGroup implements VeinGesture.Covers {
    /** A holder that goes on its way out when Blood takes it away: it calls `done` once out of sight. */
    interface Leaves { boolean leave(Runnable done); }

    static VeinNavLayer sheets, overlays;
    /** Where the last touch went down, in pixels of the window. */
    static float touchX, touchY;
    private static boolean watching;

    final boolean top;

    private VeinNavLayer(Context c, boolean top) {
        super(c);
        this.top = top;
        setClipChildren(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    }

    static VeinNavLayer sheets() { ensure(); return sheets; }
    static VeinNavLayer overlays() { ensure(); return overlays; }

    /** Both layers are in the content of the activity that has the root, above it. */
    static void ensure() {
        if (Vein.root == null || Vein.context == null) return;
        if (sheets == null) { sheets = new VeinNavLayer(Vein.context, false); overlays = new VeinNavLayer(Vein.context, true); }
        if (!(Vein.root.getParent() instanceof ViewGroup)) return;
        ViewGroup content = (ViewGroup) Vein.root.getParent();
        for (VeinNavLayer l : new VeinNavLayer[] {sheets, overlays}) {
            if (l.getParent() == content) continue;
            if (l.getParent() instanceof ViewGroup) ((ViewGroup) l.getParent()).removeView(l);
            content.addView(l, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }
        if (overlays.getParent() == content && content.indexOfChild(overlays) < content.indexOfChild(sheets)) { content.removeView(overlays); content.addView(overlays, new ViewGroup.LayoutParams(-1, -1)); }
        VeinMenu.listen();
        // Another activity takes the root over after the first one ended: the layers go along.
        if (!watching && Vein.activity != null) {
            watching = true;
            Vein.activity.getApplication().registerActivityLifecycleCallbacks(new Application.ActivityLifecycleCallbacks() {
                @Override public void onActivityResumed(Activity a) { ensure(); VeinNav.changed(); }
                @Override public void onActivityCreated(Activity a, Bundle b) {}
                @Override public void onActivityStarted(Activity a) {}
                @Override public void onActivityPaused(Activity a) {}
                @Override public void onActivityStopped(Activity a) {}
                @Override public void onActivitySaveInstanceState(Activity a, Bundle b) {}
                @Override public void onActivityDestroyed(Activity a) {}
            });
        }
    }

    @Override protected void onMeasure(int w, int h) {
        setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h));
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (k instanceof VeinMenu.Spot) k.measure(MeasureSpec.makeMeasureSpec(1, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(1, MeasureSpec.EXACTLY));
            else k.measure(MeasureSpec.makeMeasureSpec(getMeasuredWidth(), MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(getMeasuredHeight(), MeasureSpec.EXACTLY));
        }
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (k instanceof VeinMenu.Spot) { VeinMenu.Spot s = (VeinMenu.Spot) k; k.layout(s.x, s.y, s.x + 1, s.y + 1); }
            else k.layout(0, 0, r - l, b - t);
        }
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); VeinNav.changed(); }
    @Override public WindowInsets onApplyWindowInsets(WindowInsets in) {
        for (int i = 0; i < getChildCount(); i++) getChildAt(i).requestLayout();
        VeinNav.changed();
        return in;
    }

    /** A holder Blood takes away stays on its way out. */
    @Override public void removeView(View v) {
        if (v instanceof Leaves && !Vein.known(v) && getWindowToken() != null) {
            startViewTransition(v);
            super.removeView(v);
            boolean going = ((Leaves) v).leave(() -> { endViewTransition(v); invalidate(); });
            if (!going) endViewTransition(v);
            VeinNavBack.update();
            return;
        }
        super.removeView(v);
        VeinNavBack.update();
    }
    @Override public void onViewAdded(View v) { super.onViewAdded(v); VeinNavBack.update(); }

    /** The holder on top that is not on its way out, or null. */
    View front() {
        for (int i = getChildCount() - 1; i >= 0; i--) { View v = getChildAt(i); if (v.getVisibility() == VISIBLE && !(v instanceof VeinMenu.Spot)) return v; }
        return null;
    }

    // ---- Touches

    /** Whether a touch there is one of its holders', which fill it: the layers stay once something was in them, empty too. */
    @Override public boolean covers(float x, float y) {
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (k.getVisibility() == VISIBLE && !(k instanceof VeinMenu.Spot) && !(k instanceof VeinGesture.Covers && !((VeinGesture.Covers) k).covers(x, y))) return true;
        }
        return false;
    }
    private int gesture; // 0 none, 1 to a holder, 2 swallowed
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (top && e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            int[] at = new int[2];
            getLocationInWindow(at);
            touchX = e.getX() + at[0];
            touchY = e.getY() + at[1];
        }
        if (getChildCount() == 0) return false;
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            boolean handled = super.dispatchTouchEvent(e);
            boolean swallow = top ? VeinNavOverlay.touched(this, e.getX(), e.getY(), handled) : false;
            gesture = handled ? 1 : swallow ? 2 : 0;
            return gesture != 0;
        }
        if (gesture == 1) return super.dispatchTouchEvent(e);
        return gesture == 2;
    }
}
