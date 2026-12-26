package io.github.atresnjo.vein;

import android.os.Build;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.WindowInsets;

/**
 * `base.dock` on Android, as on iOS: a panel placed but not shown (facet 520), a tab that a finger drags after a long
 * press and a mouse at once (521, `ON_DOCK_HOLD`), and how far the keyboard and the status bar cover an area (523,
 * `ON_DOCK_KEYS`). Places are points.
 */
final class VeinRichDock {
    private VeinRichDock() {}

    static final int ON_HOLD = 6200, ON_KEYS = 6202;

    // ---- 520: hidden, with what it holds kept

    /** Neither drawn nor touched, focused or read out, and still laid out with all it holds. */
    static void hide(View v, boolean hidden) {
        if (v == null) return;
        v.setVisibility(hidden ? View.INVISIBLE : View.VISIBLE);
        v.setImportantForAccessibility(hidden ? View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS : View.IMPORTANT_FOR_ACCESSIBILITY_AUTO);
        if (hidden && v.hasFocus()) v.clearFocus();
    }

    // ---- 521: a tab dragged after a long press

    /** The touch of one view: where it began, whether the hold has begun, and whether a mouse presses. */
    private static final class Hold implements java.util.function.Consumer<MotionEvent> {
        final int slot;
        float x0, y0, wx0, wy0;
        boolean held, pointer, live;
        final Runnable begin = this::begin;
        final View v;
        MotionEvent last;

        Hold(View v, int slot) { this.v = v; this.slot = slot; }

        /** Every touch of the tab, beside what A6's `VeinGesture` does with it. */
        @Override public void accept(MotionEvent e) {
            View view = v;
            int slop = Math.round(10 * VeinRich.density());
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: {
                    pointer = e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE || e.isFromSource(android.view.InputDevice.SOURCE_MOUSE);
                    // A secondary button is a menu's.
                    if (pointer && (e.getButtonState() & MotionEvent.BUTTON_SECONDARY) != 0) { live = false; return; }
                    live = true; held = false;
                    x0 = e.getX(); y0 = e.getY(); wx0 = e.getRawX(); wy0 = e.getRawY();
                    remember(e);
                    if (pointer) begin();
                    else view.postDelayed(begin, ViewConfiguration.getLongPressTimeout());
                    return;
                }
                case MotionEvent.ACTION_MOVE:
                    if (!live) return;
                    remember(e);
                    if (held) tell(2, e);
                    else if (Math.abs(e.getX() - x0) > slop || Math.abs(e.getY() - y0) > slop) {
                        // A swipe: the list around it scrolls, as it would without the hold.
                        live = false;
                        view.removeCallbacks(begin);
                    }
                    return;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL: {
                    boolean up = e.getActionMasked() == MotionEvent.ACTION_UP;
                    view.removeCallbacks(begin);
                    if (held) tell(up ? 4 : 8, e);
                    held = false; live = false;
                    recycle();
                }
            }
        }
        private void remember(MotionEvent e) { recycle(); last = MotionEvent.obtain(e); }
        private void recycle() { if (last != null) { last.recycle(); last = null; } }

        private void begin() {
            if (!live || held || last == null) return;
            held = true;
            // Neither the list of tabs nor what is around it scrolls with this finger any more.
            if (v instanceof android.view.ViewGroup) ((android.view.ViewGroup) v).requestDisallowInterceptTouchEvent(true);
            else if (v.getParent() != null) v.getParent().requestDisallowInterceptTouchEvent(true);
            // A mouse begins as it presses, and its click still chooses the tab.
            if (!pointer) { untapUnder(); v.performHapticFeedback(android.view.HapticFeedbackConstants.LONG_PRESS); }
            tell(1, last);
        }
        /** The press of the tab under the finger is not a tap when it is let go: the hold is on the list of tabs. */
        private void untapUnder() {
            int[] at = new int[2];
            v.getLocationInWindow(at);
            for (View u : VeinGesture.path(at[0] + last.getX(), at[1] + last.getY())) if (VeinGesture.within(u, v)) VeinGesture.untap(u);
        }
        /** `ON_POINTER`'s bytes: the phase (1 began, 2 moved, 4 ended, 8 cancelled), where in the view, its size, how far from the start. */
        private void tell(int phase, MotionEvent e) {
            if (v == null) return;
            float d = VeinRich.density();
            VeinRich.Out o = new VeinRich.Out().u32(phase)
                .f32(e.getX() / d).f32(e.getY() / d).f32(v.getWidth() / d).f32(v.getHeight() / d)
                .f32((e.getRawX() - wx0) / d).f32((e.getRawY() - wy0) / d).f32(0).f32(0)
                .u32(0).u32(0).u32(pointer ? 1 : 0);
            VeinRich.emit(v, ON_HOLD, 0, o.bytes());
        }
    }

    static void hold(View v, int slot, boolean on) {
        if (v == null) return;
        VeinGesture.beside(v, on ? new Hold(v, slot) : null);
        VeinGestureEdges.keep(v, VeinGestureEdges.DOCK, on);
    }

    // ---- 523: how far the keyboard covers an area from below, and the status bar from above

    private static final class Keys implements ViewTreeObserver.OnGlobalLayoutListener, View.OnAttachStateChangeListener {
        final int slot;
        final View v;
        float bottom = -1, top = -1;
        boolean moving;
        Keys(View v, int slot) { this.v = v; this.slot = slot; }
        @Override public void onGlobalLayout() { tell(null, moving); }
        // The window's layouts are heard only while the area is in it: a node that goes takes its listener along.
        @Override public void onViewAttachedToWindow(View w) { w.getViewTreeObserver().addOnGlobalLayoutListener(this); }
        @Override public void onViewDetachedFromWindow(View w) { w.getViewTreeObserver().removeOnGlobalLayoutListener(this); }

        /** `now` are the insets of a step of the keyboard's motion, or null for those of the window. */
        void tell(WindowInsets now, boolean nowMoving) {
            WindowInsets in = now != null ? now : v.getRootWindowInsets();
            if (in == null || !v.isAttachedToWindow()) return;
            int ime, status;
            if (Build.VERSION.SDK_INT >= 30) {
                ime = in.getInsets(WindowInsets.Type.ime()).bottom;
                status = in.getInsets(WindowInsets.Type.statusBars()).top;
            } else {
                ime = in.getSystemWindowInsetBottom() > in.getStableInsetBottom() ? in.getSystemWindowInsetBottom() : 0;
                status = in.getStableInsetTop();
            }
            View root = v.getRootView();
            int[] at = new int[2];
            v.getLocationInWindow(at);
            int h = v.getHeight();
            float d = VeinRich.density();
            float b = Math.max(0, Math.min(h, at[1] + h - (root.getHeight() - ime))) / d;
            float t = Math.max(0, status - at[1]) / d;
            boolean same = Math.abs(b - bottom) < 0.5f && Math.abs(t - top) < 0.5f;
            // Told once when it changes, and once more when the keyboard's motion ends.
            if (same && (nowMoving || !moving)) return;
            bottom = b; top = t; moving = nowMoving;
            VeinRich.emit(v, ON_KEYS, 0, new VeinRich.Out().f32(b).f32(t).u32(nowMoving ? 1 : 0).bytes());
        }
    }
    /** A tag of the view, not a weak map: what it keeps holds the view, which would keep it for good. */
    private static final int R_KEYS = 0x56450604;

    static void keys(View v, int slot, boolean on) {
        if (v == null) return;
        Object o = v.getTag(R_KEYS);
        Keys was = o instanceof Keys ? (Keys) o : null;
        if (on == (was != null)) return;
        if (!on) {
            v.setTag(R_KEYS, null);
            v.removeOnAttachStateChangeListener(was);
            v.getViewTreeObserver().removeOnGlobalLayoutListener(was);
            if (Build.VERSION.SDK_INT >= 30) v.setWindowInsetsAnimationCallback(null);
            return;
        }
        Keys k = new Keys(v, slot);
        v.setTag(R_KEYS, k);
        v.addOnAttachStateChangeListener(k);
        if (v.isAttachedToWindow()) v.getViewTreeObserver().addOnGlobalLayoutListener(k);
        if (Build.VERSION.SDK_INT >= 30) Moving.install(v, k);
        v.post(() -> k.tell(null, false));
    }

    /** From Android 11 the area hears the keyboard's own motion, each step of it, and when it ends. */
    private static final class Moving {
        static void install(View v, Keys k) {
            v.setWindowInsetsAnimationCallback(new android.view.WindowInsetsAnimation.Callback(android.view.WindowInsetsAnimation.Callback.DISPATCH_MODE_CONTINUE_ON_SUBTREE) {
                int running;
                @Override public void onPrepare(android.view.WindowInsetsAnimation a) { if (ime(a)) running++; }
                @Override public WindowInsets onProgress(WindowInsets insets, java.util.List<android.view.WindowInsetsAnimation> all) {
                    if (running > 0) k.tell(insets, true);
                    return insets;
                }
                @Override public void onEnd(android.view.WindowInsetsAnimation a) {
                    if (!ime(a)) return;
                    running = Math.max(0, running - 1);
                    if (running == 0) k.tell(null, false);
                }
                private boolean ime(android.view.WindowInsetsAnimation a) { return (a.getTypeMask() & WindowInsets.Type.ime()) != 0; }
            });
        }
    }
}
