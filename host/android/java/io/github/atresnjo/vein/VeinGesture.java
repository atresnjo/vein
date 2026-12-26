package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.Context;
import android.graphics.Matrix;
import android.os.Build;
import android.view.ActionMode;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.SearchEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.Window;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;
import android.widget.EditText;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;
import java.util.WeakHashMap;

/**
 * Who gets a finger, and what it does: presses, taps and double taps, holding, dragging a node, the pointer and its
 * hovering, pinching and turning, presses and the focus heard inside a container, hardware keyboard focus and Tab.
 * Each box that hears something has this as its touch listener; the window's callback is wrapped so that a finger is
 * seen before the views see it, to decide what is nobody's view alone: a drag of a container around what was pressed,
 * two fingers, a drag a drive follows, and a press on what leaves. Scroll views (VeinGestureScroll) take a finger as
 * Android's do, once it moves their way, unless what was pressed drags that way itself.
 */
final class VeinGesture implements View.OnTouchListener {
    private VeinGesture() {}
    private static final VeinGesture LISTENER = new VeinGesture();

    static final int EV_TAP = 2, EV_DRAG = 9, EV_DOUBLE = 13, EV_CUSTOM = 16;
    static final int ON_FOCUS = 1, ON_POINTER = 3, ON_HOVER = 5, ON_HOLD = 6, ON_PINCH = 7, ON_TURN = 8, ON_PRESS_INSIDE = 7300, ON_FOCUS_INSIDE = 7301;
    static final int DOWN = 1, MOVE = 2, UP = 4, CANCEL = 8, HOVER = 16, WHEEL = 32;

    /** What a view asked for. Lengths are pixels. */
    static final class Hand {
        int slot, mask, axis, holdMs = -1, insideMask, cursor = -1;
        boolean hover, pinch, turn, slides, focusInside, declared, stop, auto, trap, overNow, insideNow;
        float slopL, slopT, slopR, slopB;
    }
    private static final WeakHashMap<View, Hand> hands = new WeakHashMap<>();
    static Hand hand(View v) {
        Hand h = hands.get(v);
        if (h == null) { h = new Hand(); hands.put(v, h); }
        return h;
    }
    static Hand findHand(View v) { return v == null ? null : hands.get(v); }

    static int slotOf(View v) {
        if (v instanceof VeinBox) return ((VeinBox) v).slot;
        if (v instanceof VeinScroll) return ((VeinScroll) v).slot;
        if (v instanceof VeinText) return ((VeinText) v).slot;
        Hand h = hands.get(v);
        if (h != null && h.slot != 0) return h.slot;
        VeinMotion.State s = VeinMotion.find(v);
        return s == null ? 0 : s.slot;
    }
    static float dp() { return Vein.density > 0 ? Vein.density : 1; }
    static int flags(View v) { VeinMotion.State s = VeinMotion.find(v); return s == null ? 0 : s.flags; }
    /** EV_CUSTOM of the node whose view `v` is; nothing once it is no node's. */
    static void emit(View v, int code, float b, byte[] body) { Vein.event(v, EV_CUSTOM, code, b, body); }
    static int mods(int meta) {
        return ((meta & KeyEvent.META_SHIFT_ON) != 0 ? 1 : 0) | ((meta & (KeyEvent.META_CTRL_ON | KeyEvent.META_META_ON)) != 0 ? 2 : 0) | ((meta & KeyEvent.META_ALT_ON) != 0 ? 4 : 0);
    }

    // ---- Where a point of the window is

    /** A view that others show through and that touches pass, as an overlay does beside its box: whether one at x, y, in
     *  its own pixels, is its. */
    interface Covers { boolean covers(float x, float y); }

    /** The views under a point of the window, the outermost first, as Android hands a touch down. */
    static ArrayList<View> path(float x, float y) {
        ArrayList<View> out = new ArrayList<>();
        Activity a = Vein.activity;
        if (a == null) return out;
        View d = a.getWindow().getDecorView();
        out.add(d);
        if (d instanceof ViewGroup) descend((ViewGroup) d, x, y, out);
        return out;
    }
    private static void descend(ViewGroup g, float x, float y, ArrayList<View> out) {
        for (int i = g.getChildCount() - 1; i >= 0; i--) {
            View c = g.getChildAt(i);
            if (c.getVisibility() != View.VISIBLE || c.getAlpha() < 0.01f) continue;
            float[] p = {x + g.getScrollX() - c.getLeft(), y + g.getScrollY() - c.getTop()};
            Matrix m = c.getMatrix();
            if (!m.isIdentity()) { Matrix back = new Matrix(); if (!m.invert(back)) continue; back.mapPoints(p); }
            if (p[0] < 0 || p[1] < 0 || p[0] >= c.getWidth() || p[1] >= c.getHeight()) continue;
            if (c instanceof Covers && !((Covers) c).covers(p[0], p[1])) continue;
            out.add(c);
            if (c instanceof ViewGroup) descend((ViewGroup) c, p[0], p[1], out);
            return;
        }
    }
    /** A point of the window in the view's own pixels. */
    static float[] local(View v, float x, float y) {
        ArrayList<View> chain = new ArrayList<>();
        for (View c = v; c != null; ) { chain.add(c); ViewParent p = c.getParent(); c = p instanceof View ? (View) p : null; }
        float[] p = {x, y};
        for (int i = chain.size() - 2; i >= 0; i--) {
            View c = chain.get(i), up = chain.get(i + 1);
            p[0] += up.getScrollX() - c.getLeft();
            p[1] += up.getScrollY() - c.getTop();
            Matrix m = c.getMatrix();
            if (!m.isIdentity()) { Matrix back = new Matrix(); if (m.invert(back)) back.mapPoints(p); }
        }
        return p;
    }
    static boolean within(View v, View around) {
        for (View c = v; c != null; ) { if (c == around) return true; ViewParent p = c.getParent(); c = p instanceof View ? (View) p : null; }
        return false;
    }

    // ---- What the host's Blood says

    /** Watches the window of the activity: once for each. */
    private static Activity watched;
    static void attach() {
        Activity a = Vein.activity;
        if (a == null || a == watched) return;
        watched = a;
        Window w = a.getWindow();
        Window.Callback was = w.getCallback();
        if (!(was instanceof Watch)) w.setCallback(new Watch(was));
        View d = w.getDecorView();
        d.getViewTreeObserver().addOnGlobalFocusChangeListener((old, now) -> focusMoved(old, now));
        d.getViewTreeObserver().addOnTouchModeChangeListener(touch -> keyboardLook(touch ? null : focused()));
    }
    /** Another activity took over the views (VeinActivity): its window is watched as the one before was. */
    static void moved() { if (watched != null) attach(); VeinGestureEdges.moved(); }
    static void pointer(View v, int slot, int mask, int axis) { if (v == null) return; Hand h = hand(v); h.slot = slot; h.mask = mask; h.axis = axis; listen(v); edges(v); }
    static void slop(View v, float l, float t, float r, float b) { if (v == null) return; Hand h = hand(v); h.slopL = l; h.slopT = t; h.slopR = r; h.slopB = b; }
    static void hover(View v, int slot, boolean on) { if (v == null) return; Hand h = hand(v); h.slot = slot; h.hover = on; }
    static void hold(View v, int slot, int ms) { if (v == null) return; Hand h = hand(v); h.slot = slot; h.holdMs = ms; listen(v); }
    static void twist(View v, int slot, boolean pinch, boolean on) { if (v == null) return; Hand h = hand(v); h.slot = slot; if (pinch) h.pinch = on; else h.turn = on; }
    static void slides(View v, boolean on) { if (v != null) hand(v).slides = on; }
    static void inside(View v, int slot, int mask) { if (v == null) return; Hand h = hand(v); h.slot = slot; h.insideMask = mask; }
    static void focusInside(View v, int slot, boolean on) { if (v == null) return; Hand h = hand(v); h.slot = slot; h.focusInside = on; }
    /** Facet 16: the pointer's look over it, by `View.cursor`'s order; -1 for the system's. */
    static void cursor(View v, int n) {
        if (v == null) return;
        hand(v).cursor = n;
        if (Build.VERSION.SDK_INT < 24) return;
        int[] types = {PointerIcon.TYPE_ARROW, PointerIcon.TYPE_HAND, PointerIcon.TYPE_TEXT, PointerIcon.TYPE_CROSSHAIR, PointerIcon.TYPE_GRAB, PointerIcon.TYPE_GRABBING,
            PointerIcon.TYPE_HORIZONTAL_DOUBLE_ARROW, PointerIcon.TYPE_VERTICAL_DOUBLE_ARROW, PointerIcon.TYPE_TOP_LEFT_DIAGONAL_DOUBLE_ARROW,
            PointerIcon.TYPE_TOP_RIGHT_DIAGONAL_DOUBLE_ARROW, PointerIcon.TYPE_NO_DROP, PointerIcon.TYPE_NULL};
        v.setPointerIcon(n < 0 || n >= types.length ? null : PointerIcon.getSystemIcon(v.getContext(), types[n]));
    }
    /** The paint's flags changed: taps, drags, a menu. */
    static void painted(View v, int flags) {
        if ((flags & (VeinMotion.F_TAP | VeinMotion.F_DOUBLE | VeinMotion.F_PRESS | VeinMotion.F_DRAG | VeinMotion.F_DRAG_Y | VeinMotion.F_MENU)) != 0) listen(v);
        Hand h = hands.get(v);
        if (h != null && h.declared) focusable(v, h);
        else if ((flags & VeinMotion.F_PRESS) != 0 && ours(v)) { v.setFocusable(true); if (Build.VERSION.SDK_INT >= 26) v.setDefaultFocusHighlightEnabled(!hasFocusLook(v)); }
        edges(v);
    }
    /** The looks of its states changed. */
    static void looks(View v) {
        VeinMotion.State s = VeinMotion.find(v);
        if (s != null && s.styled && s.pressed != null && s.pressed.says()) listen(v);
        if (Build.VERSION.SDK_INT >= 26 && v.isFocusable()) v.setDefaultFocusHighlightEnabled(!hasFocusLook(v));
    }
    private static boolean hasFocusLook(View v) {
        VeinMotion.State s = VeinMotion.find(v);
        return s != null && ((s.focused != null && s.focused.says()) || (s.focusRing != null && s.focusRing.on()));
    }
    /** Vein's own boxes and texts: a system control of another part (A2, A1's fields) keeps its own touches. */
    private static boolean ours(View v) { return v instanceof VeinBox || v instanceof VeinText || v instanceof VeinDraw; } // a canvas hears the finger as a box does
    private static void listen(View v) {
        attach();
        if (!ours(v) && besides(v) == null) return;
        v.setOnTouchListener(LISTENER);
        if (ours(v)) listened.put(v, Boolean.TRUE);
    }

    // ---- Presses of a view: a tap counts on release inside, a double tap when two come soon enough

    /** One finger on a view. Points are of the window, in pixels. */
    private static final class Press {
        View v;
        int clicks, mods, button, flags;
        float x0, y0, x, y, lastStep;
        long t0;
        boolean moved, inside = true, held, dragging, claimed, down, taken;
        VelocityTracker speed;
        Runnable holding, showing;
    }
    private static final WeakHashMap<View, Press> presses = new WeakHashMap<>();
    private static final WeakHashMap<View, long[]> lastUps = new WeakHashMap<>();
    /** Which ways what was pressed drags itself: 1 sideways, 2 up and down; scroll views leave it those. */
    private static int claims;
    static boolean claims(boolean across) { return (claims & (across ? 1 : 2)) != 0; }
    /** A system control took the finger that goes down now: containers around it hear of it as of a press on a box, and
     *  what drags leaves it the ways it drags itself. */
    static void took(View control, int ways) { current = control; claims = ways; }
    /** The finger that is down, for what times a long press itself; null for none. */
    static Object finger() { return finger; }
    /** A long press took the finger `o`, if it is still down where it was pressed: the views hear it cancelled, and the
     *  rest of it is nobody's. */
    static boolean takes(Object o) {
        Finger f = finger;
        if (f == null || f != o || f.decided || f.many || f.twisting || f.swallowed) return false;
        taken();
        pressCancel(f);
        followUp(f);
        MotionEvent e = MotionEvent.obtain(f.t0, android.os.SystemClock.uptimeMillis(), MotionEvent.ACTION_CANCEL, f.x, f.y, 0);
        cancelViews(e, f.to, f);
        e.recycle();
        f.swallowed = true;
        return true;
    }

    private static int dragWays(View v, int flags, Hand h) {
        int w = 0;
        if ((flags & VeinMotion.F_DRAG) != 0) w |= (flags & VeinMotion.F_DRAG_Y) != 0 ? 2 : 1;
        if (h != null && (h.mask & MOVE) != 0) w |= h.axis == 1 ? 1 : h.axis == 2 ? 2 : 3;
        return w;
    }
    private static boolean inScroll(View v) {
        for (ViewParent p = v.getParent(); p instanceof View; p = p.getParent()) if (p instanceof VeinGestureScroll) return true;
        return false;
    }
    /** Whether a point of its own is on it: what can be pressed is at least 48 points large to a finger, and the slop. */
    private static boolean contains(View v, float lx, float ly, boolean finger) {
        Hand h = hands.get(v);
        float l = h == null ? 0 : h.slopL, t = h == null ? 0 : h.slopT, r = h == null ? 0 : h.slopR, b = h == null ? 0 : h.slopB;
        if (finger && VeinMotion.pressable(VeinMotion.find(v))) {
            float x = Math.max(0, (48 * dp() - v.getWidth()) / 2), y = Math.max(0, (48 * dp() - v.getHeight()) / 2);
            l = Math.max(l, x); r = Math.max(r, x); t = Math.max(t, y); b = Math.max(b, y);
        }
        float slop = finger ? ViewConfiguration.get(v.getContext()).getScaledTouchSlop() : 0;
        return lx >= -l - slop && ly >= -t - slop && lx < v.getWidth() + r + slop && ly < v.getHeight() + b + slop;
    }

    /** What else hears every touch of a view whose touch listener this is: A4's drag out (facet 230) after a long press.
     *  A tag of the view, not a weak map: what hears holds the view, which would keep it for good. */
    private static final int R_BESIDE = 0x56450602;
    @SuppressWarnings("unchecked")
    private static java.util.function.Consumer<MotionEvent> besides(View v) {
        Object o = v.getTag(R_BESIDE);
        return o instanceof java.util.function.Consumer ? (java.util.function.Consumer<MotionEvent>) o : null;
    }
    /** Has `c` hear every touch of `v` beside what this does with it; null for no longer. A part that would set the
     *  view's touch listener calls this instead. */
    static void beside(View v, java.util.function.Consumer<MotionEvent> c) {
        if (v == null) return;
        if (c == null) { v.setTag(R_BESIDE, null); if (!ours(v)) v.setOnTouchListener(null); return; }
        v.setTag(R_BESIDE, c);
        listen(v);
    }
    /** A text whose link was pressed: the text has the finger (A1's `VeinText`). */
    private static View linked;
    /** A box or a scroll view hears its touches here, those a view inside it takes too: its touch listener would
     *  hear only those that nothing inside takes. */
    static void dispatching(ViewGroup g, MotionEvent e) {
        java.util.function.Consumer<MotionEvent> other = besides(g);
        if (other != null) other.accept(e);
    }
    @Override public boolean onTouch(View v, MotionEvent e) {
        java.util.function.Consumer<MotionEvent> other = besides(v);
        if (other == null) return ours(v) ? mine(v, e) : false;
        if (!(v instanceof ViewGroup)) other.accept(e);
        if (!ours(v)) { v.onTouchEvent(e); return true; }
        // What has nothing for this still hears the whole touch, for the other: the view does with it what it would.
        if (mine(v, e)) return true;
        v.onTouchEvent(e);
        return true;
    }
    private boolean mine(View v, MotionEvent e) {
        if (VeinMotion.deaf(v)) return true;
        if (v instanceof VeinText) {
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN) linked = v.onTouchEvent(e) ? v : null;
            if (linked == v) {
                boolean r = e.getActionMasked() == MotionEvent.ACTION_DOWN || v.onTouchEvent(e);
                if (e.getActionMasked() == MotionEvent.ACTION_UP || e.getActionMasked() == MotionEvent.ACTION_CANCEL) linked = null;
                return r;
            }
        }
        return touch(v, e, false);
    }
    /** `taken`: the window gave it this finger, which went its way, after others had it. */
    private static boolean touch(View v, MotionEvent e, boolean taken) {
        int flags = flags(v);
        Hand h = hands.get(v);
        int taps = flags & (VeinMotion.F_TAP | VeinMotion.F_DOUBLE | VeinMotion.F_PRESS);
        int ways = dragWays(v, flags, h);
        int mask = h == null ? 0 : h.mask & (DOWN | MOVE | UP | CANCEL);
        boolean holds = (h != null && h.holdMs >= 0) || (flags & VeinMotion.F_MENU) != 0 || v.isLongClickable(); // a part's context menu (A5)
        boolean declared = h != null && h.declared;
        VeinMotion.State st = VeinMotion.find(v);
        boolean looks = st != null && st.styled && st.pressed != null;
        Press p = presses.get(v);
        float[] w = taken ? new float[] {e.getX(), e.getY()} : windowPoint(e);
        float rx = w[0], ry = w[1];
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                if (taps == 0 && ways == 0 && mask == 0 && !holds && !declared && !looks) return false;
                if (p != null) end(p, false);
                p = new Press();
                p.v = v; p.flags = flags; p.taken = taken;
                p.x0 = p.x = rx; p.y0 = p.y = ry; p.t0 = e.getEventTime();
                p.mods = mods(e.getMetaState());
                p.button = (e.getButtonState() & MotionEvent.BUTTON_SECONDARY) != 0 ? 1 : 0;
                long[] last = lastUps.get(v);
                p.clicks = last != null && e.getEventTime() - last[0] < ViewConfiguration.getDoubleTapTimeout() ? (int) last[1] + 1 : 1;
                p.speed = VelocityTracker.obtain();
                p.speed.addMovement(e);
                presses.put(v, p);
                claims = ways;
                current = v;
                final Press q = p;
                if (taps != 0 || looks) {
                    // In a scroll view it looks pressed only once it is clear that the finger does not scroll.
                    if (inScroll(v) && !taken) { q.showing = () -> { q.showing = null; if (presses.get(v) == q && !q.dragging) { q.down = true; VeinMotion.down(v, true); } }; v.postDelayed(q.showing, ViewConfiguration.getTapTimeout()); }
                    else { q.down = true; VeinMotion.down(v, true); }
                }
                if (holds && p.button == 0) {
                    int ms = h != null && h.holdMs >= 0 ? (h.holdMs == 0 ? 500 : h.holdMs) : ViewConfiguration.getLongPressTimeout();
                    q.holding = () -> held(v, q);
                    v.postDelayed(q.holding, ms);
                }
                // What drags every way takes the finger at once.
                if (ways == 3 && v.getParent() != null) { v.getParent().requestDisallowInterceptTouchEvent(true); p.claimed = true; }
                if ((mask & DOWN) != 0) pointerEvent(v, DOWN, rx, ry, p, 0, 0);
                if (p.button == 1 && ((flags & VeinMotion.F_MENU) != 0 || v.isLongClickable())) { float[] l = local(v, rx, ry); if (Build.VERSION.SDK_INT >= 24) v.performLongClick(l[0], l[1]); else v.performLongClick(); p.held = true; }
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                if (p == null) return false;
                p.speed.addMovement(e);
                p.x = rx; p.y = ry;
                float dx = rx - p.x0, dy = ry - p.y0;
                int slop = ViewConfiguration.get(v.getContext()).getScaledTouchSlop();
                if (!p.moved && Math.hypot(dx, dy) > slop) {
                    p.moved = true;
                    if (p.holding != null) { v.removeCallbacks(p.holding); p.holding = null; }
                    int way = Math.abs(dx) > Math.abs(dy) ? 1 : 2;
                    if ((ways & way) != 0 || taken) {
                        p.dragging = true;
                        if (!p.claimed && v.getParent() != null) { v.getParent().requestDisallowInterceptTouchEvent(true); p.claimed = true; }
                        if (p.showing != null) { v.removeCallbacks(p.showing); p.showing = null; }
                        if (p.down && taps == 0) { p.down = false; VeinMotion.down(v, false); }
                        p.lastStep = 0;
                    }
                }
                float[] l = local(v, rx, ry);
                boolean in = contains(v, l[0], l[1], true);
                if (in != p.inside) {
                    p.inside = in;
                    if (taps != 0 && !p.held && !p.dragging && p.showing == null) { p.down = in; VeinMotion.down(v, in); }
                }
                if (p.dragging) {
                    if ((mask & MOVE) != 0) pointerEvent(v, MOVE, rx, ry, p, dx, dy);
                    if ((flags & VeinMotion.F_DRAG) != 0) {
                        float along = ((flags & VeinMotion.F_DRAG_Y) != 0 ? dy : dx) / dp();
                        float step = along - p.lastStep;
                        p.lastStep = along;
                        if (step != 0) Vein.event(v, EV_DRAG, step, 0, null);
                    }
                }
                return true;
            }
            case MotionEvent.ACTION_UP: {
                if (p == null) return false;
                p.speed.addMovement(e);
                p.x = rx; p.y = ry;
                float[] l = local(v, rx, ry);
                boolean in = contains(v, l[0], l[1], true);
                boolean tap = in && !p.held && !p.dragging && taps != 0 && p.button == 0;
                if ((mask & UP) != 0 && (p.dragging || !p.moved || in)) pointerEvent(v, UP, rx, ry, p, rx - p.x0, ry - p.y0);
                end(p, false);
                if (tap) {
                    // Looks pressed for a moment when it was too quick to show it before.
                    if (!p.down && taps != 0) { VeinMotion.down(v, true); v.postDelayed(() -> VeinMotion.down(v, false), 60); }
                    touchFocus(v);
                    long[] last = lastUps.get(v);
                    boolean twice = (flags & VeinMotion.F_DOUBLE) != 0 && last != null && e.getEventTime() - last[0] < ViewConfiguration.getDoubleTapTimeout() && last[1] % 2 == 1;
                    lastUps.put(v, new long[] {e.getEventTime(), p.clicks});
                    if (twice) Vein.event(v, EV_DOUBLE, 0, 0, null);
                    else if ((flags & (VeinMotion.F_TAP | VeinMotion.F_PRESS)) != 0) Vein.event(v, EV_TAP, p.mods, 0, null);
                } else if (!p.moved) lastUps.put(v, new long[] {e.getEventTime(), p.clicks});
                return true;
            }
            case MotionEvent.ACTION_CANCEL: {
                if (p == null) return false;
                if ((mask & CANCEL) != 0) pointerEvent(v, CANCEL, p.x, p.y, p, p.x - p.x0, p.y - p.y0);
                end(p, true);
                return true;
            }
        }
        return p != null;
    }
    /** Where a touch that a view heard is in the window: raw points are of the screen, and a finger beside a small
     *  target was moved onto it. */
    private static float[] windowPoint(MotionEvent e) {
        float x = e.getRawX(), y = e.getRawY();
        if (Vein.activity != null) {
            int[] at = new int[2];
            Vein.activity.getWindow().getDecorView().getLocationOnScreen(at);
            x -= at[0]; y -= at[1];
        }
        Finger f = finger;
        if (f != null) { x += f.offX; y += f.offY; }
        return new float[] {x, y};
    }
    private static void end(Press p, boolean cancel) {
        View v = p.v;
        if (p.holding != null) { v.removeCallbacks(p.holding); p.holding = null; }
        if (p.showing != null) { v.removeCallbacks(p.showing); p.showing = null; }
        if (p.down) { p.down = false; VeinMotion.down(v, false); }
        if (p.speed != null) { p.speed.recycle(); p.speed = null; }
        if (presses.get(v) == p) presses.remove(v);
        if (current == v) { current = null; claims = 0; }
    }
    /** A finger held `v` for a part of its own: letting go is no tap any more, and `v` looks pressed no longer. */
    static void untap(View v) { Press p = presses.get(v); if (p != null) untap(p); }
    private static void untap(Press p) {
        p.held = true;
        if (p.down) { p.down = false; VeinMotion.down(p.v, false); }
    }
    private static void held(View v, Press p) {
        p.holding = null;
        if (presses.get(v) != p || p.moved) return;
        untap(p);
        Hand h = hands.get(v);
        if (h != null && h.holdMs >= 0) {
            v.performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
            emit(p.v, ON_HOLD, 0, null);
            return;
        }
        float[] l = local(v, p.x, p.y);
        if (Build.VERSION.SDK_INT >= 24) v.performLongClick(l[0], l[1]); else v.performLongClick();
    }
    /** ON_POINTER: phase, x, y, width, height, the way since the press, its speed, button, keys and clicks; points. */
    private static void pointerEvent(View v, int phase, float wx, float wy, Press p, float dx, float dy) {
        emit(v, ON_POINTER, 0, pointerBody(v, phase, wx, wy, p, dx, dy));
    }
    private static byte[] pointerBody(View v, int phase, float wx, float wy, Press p, float dx, float dy) {
        float[] l = local(v, wx, wy);
        float d = dp(), vx = 0, vy = 0;
        if (p != null && p.speed != null && (phase & (UP | CANCEL)) != 0) { p.speed.computeCurrentVelocity(1000); vx = p.speed.getXVelocity() / d; vy = p.speed.getYVelocity() / d; }
        ByteBuffer b = ByteBuffer.allocate(48).order(ByteOrder.LITTLE_ENDIAN);
        b.putInt(phase).putFloat(l[0] / d).putFloat(l[1] / d).putFloat(v.getWidth() / d).putFloat(v.getHeight() / d)
            .putFloat(dx / d).putFloat(dy / d).putFloat(vx).putFloat(vy)
            .putInt(p == null ? 0 : p.button).putInt(p == null ? 0 : p.mods).putInt(p == null ? 0 : p.clicks);
        return b.array();
    }

    // ---- The window: what nobody's view decides alone

    /** The view that took the finger last. */
    private static View current;
    /** A finger and what it is for, as the window sees it. */
    private static final class Finger {
        float x0, y0, x, y;
        long t0;
        ArrayList<View> path = new ArrayList<>();
        View target, owner;      // what took it down; a view around it that took it over
        boolean decided, swallowed, twisting, sliding;
        View twisted;            // what two fingers pinch or turn
        float span0, angle0, spanLast, angleLast;
        float offX, offY;        // a finger beside a small target is moved onto it
        VelocityTracker speed;
        ArrayList<View> ears = new ArrayList<>(), pans = new ArrayList<>();
        View slideOn;
        boolean many;            // a second finger came
        Window.Callback to;
    }
    private static Finger finger;

    /** The window's callback, with a look at every touch, hover and key first. */
    private static final class Watch implements Window.Callback {
        final Window.Callback to;
        Watch(Window.Callback to) { this.to = to; }
        // Shaders that read the pointer hear it here (A3): they take no touch from anybody.
        @Override public boolean dispatchTouchEvent(MotionEvent e) { VeinDrawEffect.pointer(e); return window(e, to); }
        @Override public boolean dispatchGenericMotionEvent(MotionEvent e) { VeinDrawEffect.pointer(e); generic(e); return to.dispatchGenericMotionEvent(e); }
        @Override public boolean dispatchKeyEvent(KeyEvent e) { return to.dispatchKeyEvent(e) || key(e); }
        @Override public boolean dispatchKeyShortcutEvent(KeyEvent e) { return to.dispatchKeyShortcutEvent(e); }
        @Override public boolean dispatchTrackballEvent(MotionEvent e) { return to.dispatchTrackballEvent(e); }
        @Override public boolean dispatchPopulateAccessibilityEvent(AccessibilityEvent e) { return to.dispatchPopulateAccessibilityEvent(e); }
        @Override public View onCreatePanelView(int id) { return to.onCreatePanelView(id); }
        @Override public boolean onCreatePanelMenu(int id, Menu m) { return to.onCreatePanelMenu(id, m); }
        @Override public boolean onPreparePanel(int id, View v, Menu m) { return to.onPreparePanel(id, v, m); }
        @Override public boolean onMenuOpened(int id, Menu m) { return to.onMenuOpened(id, m); }
        @Override public boolean onMenuItemSelected(int id, MenuItem i) { return to.onMenuItemSelected(id, i); }
        @Override public void onWindowAttributesChanged(WindowManager.LayoutParams p) { to.onWindowAttributesChanged(p); }
        @Override public void onContentChanged() { to.onContentChanged(); }
        @Override public void onWindowFocusChanged(boolean has) { to.onWindowFocusChanged(has); if (!has) hoverGone(); }
        @Override public void onAttachedToWindow() { to.onAttachedToWindow(); }
        @Override public void onDetachedFromWindow() { to.onDetachedFromWindow(); }
        @Override public void onPanelClosed(int id, Menu m) { to.onPanelClosed(id, m); }
        @Override public boolean onSearchRequested() { return to.onSearchRequested(); }
        @Override public boolean onSearchRequested(SearchEvent e) { return to.onSearchRequested(e); }
        @Override public ActionMode onWindowStartingActionMode(ActionMode.Callback c) { return to.onWindowStartingActionMode(c); }
        @Override public ActionMode onWindowStartingActionMode(ActionMode.Callback c, int type) { return to.onWindowStartingActionMode(c, type); }
        @Override public void onActionModeStarted(ActionMode m) { to.onActionModeStarted(m); }
        @Override public void onActionModeFinished(ActionMode m) { to.onActionModeFinished(m); }
        @Override public void onPointerCaptureChanged(boolean has) { to.onPointerCaptureChanged(has); }
    }

    private static boolean pass(MotionEvent e, Window.Callback to, Finger f) {
        if (f == null || (f.offX == 0 && f.offY == 0)) return to.dispatchTouchEvent(e);
        MotionEvent m = MotionEvent.obtain(e);
        m.offsetLocation(f.offX, f.offY);
        boolean r = to.dispatchTouchEvent(m);
        m.recycle();
        return r;
    }
    /** What the views had of the finger ends: they hear it cancelled. */
    private static void cancelViews(MotionEvent e, Window.Callback to, Finger f) {
        MotionEvent c = MotionEvent.obtain(e);
        c.setAction(MotionEvent.ACTION_CANCEL);
        pass(c, to, f);
        c.recycle();
    }

    private static boolean window(MotionEvent e, Window.Callback to) {
        int action = e.getActionMasked();
        float x = e.getX(), y = e.getY();
        if (action == MotionEvent.ACTION_DOWN) {
            Finger f = new Finger();
            finger = f;
            f.to = to;
            f.x0 = f.x = x; f.y0 = f.y = y; f.t0 = e.getEventTime();
            f.speed = VelocityTracker.obtain();
            f.speed.addMovement(e);
            // What leaves takes no press, and a press beside an open row only closes it.
            if (VeinMotion.leavingAt(x, y)) { f.swallowed = true; return true; }
            f.path = path(x, y);
            View under = f.path.isEmpty() ? null : f.path.get(f.path.size() - 1);
            if (VeinGestureScroll.pressedAt(under)) { f.swallowed = true; return true; }
            reach(f);
            followDown(f);
            current = null;
            claims = 0;
            boolean r = pass(e, to, f);
            f.target = current;
            pressDown(f, e);
            slidesDown(f);
            return r;
        }
        Finger f = finger;
        if (f == null) return to.dispatchTouchEvent(e);
        if (f.speed != null) f.speed.addMovement(e);
        if (f.swallowed) { if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) done(f); return true; }
        if (action == MotionEvent.ACTION_POINTER_DOWN) f.many = true;
        if (action == MotionEvent.ACTION_POINTER_DOWN && e.getPointerCount() == 2 && !f.twisting) {
            View t = twisted(f, e);
            if (t != null) {
                cancelViews(e, to, f);
                pressCancel(f);
                f.twisting = true;
                f.twisted = t;
                f.span0 = f.spanLast = span(e);
                f.angle0 = f.angleLast = angle(e);
                twistEvent(f, e, DOWN, 0, 0);
                return true;
            }
        }
        if (f.twisting) {
            if (action == MotionEvent.ACTION_MOVE && e.getPointerCount() >= 2) {
                float s = span(e), a = angle(e);
                float scale = f.spanLast > 0 ? s / f.spanLast - 1 : 0;
                float turn = a - f.angleLast;
                if (turn > 180) turn -= 360;
                if (turn < -180) turn += 360;
                f.spanLast = s; f.angleLast = a;
                twistEvent(f, e, MOVE, scale, turn);
            } else if (action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                if (f.twisted != null) twistEvent(f, e, action == MotionEvent.ACTION_CANCEL ? CANCEL : UP, 0, 0);
                f.twisted = null;
                f.swallowed = true;
                if (action != MotionEvent.ACTION_POINTER_UP) done(f);
            }
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            f.x = x; f.y = y;
            followMove(f);
            if (!f.decided && Math.hypot(x - f.x0, y - f.y0) > ViewConfiguration.get(Vein.context).getScaledTouchSlop()) decide(f, e, to);
            if (f.owner != null) { touch(f.owner, shifted(e, f), true); pressInside(f, MOVE, e); return true; }
            slidesMove(f);
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            f.x = x; f.y = y;
            followUp(f);
            boolean r;
            if (f.owner != null) { touch(f.owner, shifted(e, f), true); r = true; }
            else if (f.sliding && slidesUp(f, e, to)) r = true;
            else r = pass(e, to, f);
            pressInside(f, action == MotionEvent.ACTION_UP ? UP : CANCEL, e);
            pansUp(f, action == MotionEvent.ACTION_UP && !f.decided, e);
            done(f);
            return r;
        }
        boolean r = pass(e, to, f);
        if (action == MotionEvent.ACTION_MOVE) pressInside(f, MOVE, e);
        return r;
    }
    private static MotionEvent shifted(MotionEvent e, Finger f) {
        MotionEvent m = MotionEvent.obtain(e);
        m.offsetLocation(f.offX, f.offY);
        return m;
    }
    private static void done(Finger f) {
        if (f.speed != null) { f.speed.recycle(); f.speed = null; }
        if (f.slideOn != null) { VeinMotion.over(f.slideOn, false); f.slideOn = null; }
        if (finger == f) finger = null;
    }

    /** The finger went far enough to say what it is for: the drag of what it is on, the drag of a container around
     *  that, a scroll view's, or nobody's. Only a container around what took it is decided here; the rest is
     *  Android's, in the same order. */
    private static void decide(Finger f, MotionEvent e, Window.Callback to) {
        f.decided = true;
        float dx = f.x - f.x0, dy = f.y - f.y0;
        int way = Math.abs(dx) > Math.abs(dy) ? 1 : 2;
        for (int i = f.path.size() - 1; i >= 0; i--) {
            View n = f.path.get(i);
            if (n == f.target) {
                if (((dragWays(n, flags(n), hands.get(n)) | claims) & way) != 0) break; // it drags itself, or said it does (`took`)
                continue;
            }
            if (n instanceof VeinGestureScroll && ((VeinGestureScroll) n).scrolls(way == 1)) break;
            if (f.target != null && !within(f.target, n)) continue;
            int ways = dragWays(n, flags(n), hands.get(n));
            if ((ways & way) == 0 || f.target == null) continue;
            // A container around what was pressed drags: what it had hears that it is over.
            cancelViews(e, to, f);
            pressCancelExcept(f, n);
            f.owner = n;
            MotionEvent down = MotionEvent.obtain(f.t0, f.t0, MotionEvent.ACTION_DOWN, f.x0 + f.offX, f.y0 + f.offY, 0);
            touch(n, down, true);
            down.recycle();
            return;
        }
        pressCancelPans(f, way);
    }

    // ---- A finger beside a small target is put onto it, as far as its slop and the least size for a finger reach

    private static void reach(Finger f) {
        View under = f.path.isEmpty() ? null : f.path.get(f.path.size() - 1);
        for (View v = under; v != null; ) {
            if (presses(v) || v instanceof VeinControl) return;
            ViewParent p = v.getParent();
            v = p instanceof View ? (View) p : null;
        }
        View best = null;
        float bestD = Float.MAX_VALUE, bx = 0, by = 0;
        for (View v : LISTENED()) {
            if (!v.isAttachedToWindow() || v.getVisibility() != View.VISIBLE || !presses(v)) continue;
            float[] l = local(v, f.x0, f.y0);
            if (!contains(v, l[0], l[1], true)) continue;
            float cx = Math.max(1, Math.min(v.getWidth() - 1, l[0])), cy = Math.max(1, Math.min(v.getHeight() - 1, l[1]));
            float d = (cx - l[0]) * (cx - l[0]) + (cy - l[1]) * (cy - l[1]);
            if (d < bestD) { bestD = d; best = v; bx = cx - l[0]; by = cy - l[1]; }
        }
        if (best == null || bestD == 0) return;
        // The way in the view's pixels is about the same in the window's, unless it is scaled or turned.
        float sx = best.getScaleX() == 0 ? 1 : best.getScaleX(), sy = best.getScaleY() == 0 ? 1 : best.getScaleY();
        f.offX = bx * sx; f.offY = by * sy;
        f.path = path(f.x0 + f.offX, f.y0 + f.offY);
    }
    private static boolean presses(View v) { return (flags(v) & (VeinMotion.F_TAP | VeinMotion.F_DOUBLE | VeinMotion.F_PRESS)) != 0; }
    /** What can be pressed and reaches beyond its bounds: smaller than a finger, or with a slop. */
    private static final WeakHashMap<View, Boolean> listened = new WeakHashMap<>();
    private static List<View> LISTENED() {
        ArrayList<View> out = new ArrayList<>();
        float least = 48 * dp();
        for (View v : listened.keySet()) {
            if (v == null) continue;
            Hand h = hands.get(v);
            boolean slop = h != null && (h.slopL > 0 || h.slopT > 0 || h.slopR > 0 || h.slopB > 0);
            if (slop || v.getWidth() < least || v.getHeight() < least) out.add(v);
        }
        return out;
    }

    // ---- Containers that hear the pointer of a press that a view inside them took

    private static void pressDown(Finger f, MotionEvent e) {
        for (View v : f.path) {
            Hand h = hands.get(v);
            if (h == null) continue;
            if (h.insideMask != 0) f.ears.add(v);
            if (v != f.target && (h.mask & (DOWN | MOVE | UP | CANCEL)) != 0 && f.target != null && within(f.target, v)) {
                f.pans.add(v);
                if ((h.mask & DOWN) != 0) emit(v, ON_POINTER, 0, pointerBody(v, DOWN, f.x0, f.y0, null, 0, 0));
            }
        }
        pressInside(f, DOWN, e);
    }
    private static void pressInside(Finger f, int phase, MotionEvent e) {
        for (View v : f.ears) {
            Hand h = hands.get(v);
            if (h == null || (h.insideMask & phase) == 0 || !v.isAttachedToWindow()) continue;
            float vx = 0, vy = 0;
            if ((phase & (UP | CANCEL)) != 0 && f.speed != null) { f.speed.computeCurrentVelocity(1000); vx = f.speed.getXVelocity(); vy = f.speed.getYVelocity(); }
            byte[] b = pointerBody(v, phase, f.x, f.y, null, f.x - f.x0, f.y - f.y0);
            ByteBuffer w = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
            w.putFloat(28, vx / dp()).putFloat(32, vy / dp()).putInt(44, 1);
            emit(v, ON_PRESS_INSIDE, 0, b);
        }
        if ((phase & (UP | CANCEL)) != 0) f.ears.clear();
    }
    /** Something took the finger for itself, a scroll view or a menu: the containers that heard of it hear it end. */
    static void taken() {
        Finger f = finger;
        if (f == null || f.ears.isEmpty()) return;
        for (View v : f.ears) {
            Hand h = hands.get(v);
            if (h != null && (h.insideMask & CANCEL) != 0) emit(v, ON_PRESS_INSIDE, 0, pointerBody(v, CANCEL, f.x, f.y, null, f.x - f.x0, f.y - f.y0));
        }
        f.ears.clear();
        pressCancelPans(f, 3);
    }
    private static void pressCancel(Finger f) { pressCancelExcept(f, null); }
    private static void pressCancelExcept(Finger f, View keep) {
        for (View v : f.pans) {
            Hand h = hands.get(v);
            if (v != keep && h != null && (h.mask & CANCEL) != 0) emit(v, ON_POINTER, 0, pointerBody(v, CANCEL, f.x, f.y, null, f.x - f.x0, f.y - f.y0));
        }
        f.pans.clear();
    }
    /** The containers that do not drag the way the finger went hear it end. */
    private static void pressCancelPans(Finger f, int way) {
        ArrayList<View> keep = new ArrayList<>();
        for (View v : f.pans) {
            Hand h = hands.get(v);
            if (h == null) continue;
            int ways = h.axis == 1 ? 1 : h.axis == 2 ? 2 : 3;
            if ((h.mask & MOVE) != 0 && (ways & way) != 0 && way != 3) { keep.add(v); continue; }
            if ((h.mask & CANCEL) != 0) emit(v, ON_POINTER, 0, pointerBody(v, CANCEL, f.x, f.y, null, f.x - f.x0, f.y - f.y0));
        }
        f.pans = keep;
    }
    /** A tap: the containers that heard it go down hear it go up. */
    private static void pansUp(Finger f, boolean tap, MotionEvent e) {
        for (View v : f.pans) {
            Hand h = hands.get(v);
            if (h == null) continue;
            int phase = tap ? UP : CANCEL;
            if ((h.mask & phase) != 0) emit(v, ON_POINTER, 0, pointerBody(v, phase, f.x, f.y, null, f.x - f.x0, f.y - f.y0));
        }
        f.pans.clear();
    }

    // ---- Two fingers: a pinch or a turn of what both are on

    private static View twisted(Finger f, MotionEvent e) {
        int i = e.getActionIndex();
        float x = e.getX(i), y = e.getY(i);
        for (int k = f.path.size() - 1; k >= 0; k--) {
            View v = f.path.get(k);
            Hand h = hands.get(v);
            if (h == null || !(h.pinch || h.turn)) continue;
            float[] l = local(v, x, y);
            if (l[0] >= 0 && l[1] >= 0 && l[0] < v.getWidth() && l[1] < v.getHeight()) return v;
        }
        return null;
    }
    private static float span(MotionEvent e) { return (float) Math.hypot(e.getX(1) - e.getX(0), e.getY(1) - e.getY(0)); }
    private static float angle(MotionEvent e) { return (float) Math.toDegrees(Math.atan2(e.getY(1) - e.getY(0), e.getX(1) - e.getX(0))); }
    /** ON_PINCH and ON_TURN: the change in b; phase, x, y, keys and the width in the body. */
    private static void twistEvent(Finger f, MotionEvent e, int phase, float scale, float turn) {
        View v = f.twisted;
        Hand h = hands.get(v);
        if (v == null || h == null) return;
        float cx = e.getPointerCount() >= 2 ? (e.getX(0) + e.getX(1)) / 2 : e.getX(), cy = e.getPointerCount() >= 2 ? (e.getY(0) + e.getY(1)) / 2 : e.getY();
        float[] l = local(v, cx, cy);
        float d = dp();
        ByteBuffer b = ByteBuffer.allocate(20).order(ByteOrder.LITTLE_ENDIAN);
        b.putInt(phase).putFloat(l[0] / d).putFloat(l[1] / d).putInt(mods(e.getMetaState())).putFloat(v.getWidth() / d);
        if (h.pinch && (phase != MOVE || scale != 0)) emit(v, ON_PINCH, scale, b.array());
        if (h.turn && (phase != MOVE || turn != 0)) emit(v, ON_TURN, turn, b.array());
    }

    // ---- Drags that a drive follows, without taking the finger from who has it

    private static final class Follower { int id; java.lang.ref.WeakReference<View> view; boolean across, held, moved; float x0, y0; }
    private static final ArrayList<Follower> followers = new ArrayList<>();
    static void follow(View v, int id, boolean across) {
        if (v == null) return;
        Follower f = new Follower();
        f.id = id; f.view = new java.lang.ref.WeakReference<>(v); f.across = across;
        followers.add(f);
        attach();
        edges(v);
    }
    static void unfollow(int id) {
        for (Follower f : new ArrayList<>(followers)) if (f.id == id) { followers.remove(f); edges(f.view.get()); }
    }
    private static void followDown(Finger g) {
        View under = g.path.isEmpty() ? null : g.path.get(g.path.size() - 1);
        for (Follower f : followers) {
            View v = f.view.get();
            f.held = false; f.moved = false;
            if (v == null || !v.isAttachedToWindow() || VeinMotion.deaf(v)) continue;
            float[] l = local(v, g.x0, g.y0);
            if (l[0] < 0 || l[1] < 0 || l[0] >= v.getWidth() || l[1] >= v.getHeight()) continue;
            // Not when what the finger is on stands in front of it, as a dialog does.
            if (under != null && !within(under, v) && covers(under, v)) continue;
            f.held = true; f.x0 = g.x0; f.y0 = g.y0;
        }
    }
    private static void followMove(Finger g) {
        for (Follower f : new ArrayList<>(followers)) {
            if (!f.held) continue;
            float dx = g.x - f.x0, dy = g.y - f.y0;
            if (!f.moved) {
                // A press that trembles is not a drag, and one across is not this one's.
                if (Math.hypot(dx, dy) < 3 * dp()) continue;
                if ((Math.abs(dx) > Math.abs(dy)) != f.across) { f.held = false; continue; }
                f.moved = true;
                f.x0 = g.x; f.y0 = g.y;
                dx = dy = 0;
            }
            VeinMotion.heard(2, f.id, (f.across ? dx : dy) / dp(), 0, null);
        }
    }
    private static void followUp(Finger g) {
        for (Follower f : new ArrayList<>(followers)) {
            if (f.held && f.moved) VeinMotion.heard(2, f.id, 0, 1, null);
            f.held = false;
        }
    }
    /** Whether `a` stands in front of `b`: drawn later in what holds both. */
    private static boolean covers(View a, View b) {
        ArrayList<View> up = new ArrayList<>(), vp = new ArrayList<>();
        for (View c = a; c != null; ) { up.add(0, c); ViewParent p = c.getParent(); c = p instanceof View ? (View) p : null; }
        for (View c = b; c != null; ) { vp.add(0, c); ViewParent p = c.getParent(); c = p instanceof View ? (View) p : null; }
        int i = 0;
        while (i < up.size() && i < vp.size() && up.get(i) == vp.get(i)) i++;
        if (i == 0 || i >= up.size() || i >= vp.size()) return false;
        ViewGroup g = (ViewGroup) up.get(i - 1);
        return g.indexOfChild(up.get(i)) > g.indexOfChild(vp.get(i));
    }

    // ---- A press held down slides through a menu (facet 401)

    private static void slidesDown(Finger f) {
        for (View v : f.path) { Hand h = hands.get(v); if (h != null && h.slides) { f.sliding = true; return; } }
    }
    private static View slideTarget(Finger f) {
        ArrayList<View> p = path(f.x, f.y);
        boolean in = false;
        View best = null;
        for (View v : p) {
            Hand h = hands.get(v);
            if (h != null && h.slides) in = true;
            if (in && presses(v)) best = v;
        }
        return best;
    }
    private static void slidesMove(Finger f) {
        if (!f.sliding) return;
        View t = slideTarget(f);
        if (t == f.slideOn) return;
        if (f.slideOn != null) { VeinMotion.over(f.slideOn, false); hoverEvent(f.slideOn, false); }
        f.slideOn = t;
        if (t != null && t != f.target) { VeinMotion.over(t, true); hoverEvent(t, true); }
    }
    /** Let go on another pressable view of a sliding container: that one is pressed. */
    private static boolean slidesUp(Finger f, MotionEvent e, Window.Callback to) {
        View t = slideTarget(f);
        if (t == null || t == f.target) return false;
        cancelViews(e, to, f);
        VeinMotion.over(t, false);
        Vein.event(t, EV_TAP, mods(e.getMetaState()), 0, null);
        return true;
    }

    // ---- Hovering of a mouse or a pen, and its wheel

    private static final ArrayList<java.lang.ref.WeakReference<View>> hovered = new ArrayList<>();
    private static void generic(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_HOVER_ENTER || a == MotionEvent.ACTION_HOVER_MOVE) hoverAt(e.getX(), e.getY(), e);
        else if (a == MotionEvent.ACTION_HOVER_EXIT) hoverGone();
        else if (a == MotionEvent.ACTION_SCROLL) wheel(e);
    }
    private static void hoverAt(float x, float y, MotionEvent e) {
        ArrayList<View> p = path(x, y);
        ArrayList<View> now = new ArrayList<>();
        for (View v : p) if (hearsHover(v)) now.add(v);
        for (java.lang.ref.WeakReference<View> r : new ArrayList<>(hovered)) {
            View v = r.get();
            if (v != null && !now.contains(v)) { VeinMotion.over(v, false); hoverEvent(v, false); }
        }
        hovered.clear();
        for (View v : now) {
            Hand h = hands.get(v);
            if (h == null || !h.overNow) { VeinMotion.over(v, true); hoverEvent(v, true); }
            hovered.add(new java.lang.ref.WeakReference<>(v));
            if (h != null && (h.mask & HOVER) != 0) {
                Press q = new Press();
                q.mods = mods(e.getMetaState());
                emit(v, ON_POINTER, 0, pointerBody(v, HOVER, x, y, q, 0, 0));
            }
        }
    }
    private static void hoverGone() {
        for (java.lang.ref.WeakReference<View> r : hovered) { View v = r.get(); if (v != null) { VeinMotion.over(v, false); hoverEvent(v, false); } }
        hovered.clear();
    }
    private static boolean hearsHover(View v) {
        Hand h = hands.get(v);
        return (h != null && (h.hover || (h.mask & HOVER) != 0)) || VeinMotion.wantsHover(v);
    }
    private static void hoverEvent(View v, boolean on) {
        Hand h = hands.get(v);
        if (h == null) return;
        if (h.overNow == on) return;
        h.overNow = on;
        if (h.hover) emit(v, ON_HOVER, on ? 1 : 0, null);
    }
    private static void wheel(MotionEvent e) {
        for (View v : path(e.getX(), e.getY())) {
            Hand h = hands.get(v);
            if (h == null || (h.mask & WHEEL) == 0) continue;
            float step = 40 * dp();
            float dx = -e.getAxisValue(MotionEvent.AXIS_HSCROLL) * step, dy = -e.getAxisValue(MotionEvent.AXIS_VSCROLL) * step;
            Press q = new Press();
            q.mods = mods(e.getMetaState());
            emit(v, ON_POINTER, 0, pointerBody(v, WHEEL, e.getX(), e.getY(), q, dx, dy));
        }
    }

    // ---- The system's back gesture: a node that drags sideways keeps the edges of the screen for itself (VeinGestureEdges)

    static void edges(View v) {
        if (v == null) return;
        boolean across = (dragWays(v, flags(v), hands.get(v)) & 1) != 0;
        for (Follower f : followers) if (f.view.get() == v && f.across) across = true;
        VeinGestureEdges.keep(v, VeinGestureEdges.NODE, across);
    }

    // ---- The focus: which views take it, by the keyboard or a press, Tab, traps, and focus inside a container

    /** Facet 3: it takes the focus; `stop` for Tab, `auto` when it appears, `trap` keeps Tab inside it. */
    static void focus(View v, int slot, boolean declared, boolean stop, boolean auto, boolean trap) {
        if (v == null) return;
        Hand h = hand(v);
        h.slot = slot; h.declared = declared; h.stop = stop; h.auto = auto; h.trap = trap;
        attach();
        if (declared) listen(v);
        focusable(v, h);
        if (declared && auto) v.post(() -> { if (v.isAttachedToWindow() && v.getVisibility() == View.VISIBLE) { v.setFocusableInTouchMode(true); v.requestFocus(); } });
    }
    private static void focusable(View v, Hand h) {
        if (!ours(v)) return; // fields and controls take the focus their own way
        boolean takes = h.declared || (flags(v) & VeinMotion.F_PRESS) != 0;
        v.setFocusable(takes);
        if (!takes) v.setFocusableInTouchMode(false);
        if (Build.VERSION.SDK_INT >= 26) v.setDefaultFocusHighlightEnabled(!hasFocusLook(v));
    }
    /** A press focuses what takes the focus, unless it only presses a button while a field is typed in. */
    private static void touchFocus(View v) {
        for (View c = v; c != null; ) {
            Hand h = hands.get(c);
            if (h != null && h.declared) { c.setFocusableInTouchMode(true); c.requestFocus(); return; }
            ViewParent p = c.getParent();
            c = p instanceof View ? (View) p : null;
        }
    }
    static View focused() { Activity a = Vein.activity; return a == null ? null : a.getCurrentFocus(); }
    /** What has the focus for the app: the control of a part around the system's widget that has it, else the view. */
    private static View owner(View v) {
        for (View c = v; c != null; ) { if (c instanceof VeinControl) return c; ViewParent p = c.getParent(); c = p instanceof View ? (View) p : null; }
        return v;
    }
    private static void focusMoved(View from, View to) {
        View old = owner(from), now = owner(to);
        if (old == now) return;
        boolean keys = now != null && !now.isInTouchMode();
        if (old != null) {
            Hand h = hands.get(old);
            VeinMotion.keyboard(old, false);
            VeinMotion.down(old, false);
            if (h != null && h.declared) emit(old, ON_FOCUS, 0, null);
        }
        if (now != null) {
            Hand h = hands.get(now);
            VeinMotion.keyboard(now, keys);
            if (h != null && h.declared) emit(now, ON_FOCUS, keys ? 2 : 1, null);
        }
        // Containers that hear of the focus inside them, and the looks of focus inside.
        ArrayList<View> was = chain(old), is = chain(now);
        for (View v : was) if (!is.contains(v)) { Hand h = hands.get(v); if (h != null && h.focusInside && h.insideNow) { h.insideNow = false; emit(v, ON_FOCUS_INSIDE, 0, null); } if (VeinMotion.wantsWithin(v)) VeinMotion.inside(v, false); }
        for (int i = is.size() - 1; i >= 0; i--) { View v = is.get(i); Hand h = hands.get(v); if (h != null && h.focusInside && !h.insideNow) { h.insideNow = true; emit(v, ON_FOCUS_INSIDE, 1, null); } if (VeinMotion.wantsWithin(v)) VeinMotion.inside(v, true); }
    }
    private static ArrayList<View> chain(View v) {
        ArrayList<View> out = new ArrayList<>();
        for (View c = v; c != null; ) { out.add(c); ViewParent p = c.getParent(); c = p instanceof View ? (View) p : null; }
        return out;
    }
    private static void keyboardLook(View v) { if (v != null) VeinMotion.keyboard(v, !v.isInTouchMode()); }

    /** Tab and Shift+Tab, Enter and Space on a focused button, and the keys that scroll: what no view took. */
    private static boolean key(KeyEvent e) {
        int k = e.getKeyCode();
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        if (k == KeyEvent.KEYCODE_TAB && (e.getMetaState() & (KeyEvent.META_CTRL_ON | KeyEvent.META_ALT_ON | KeyEvent.META_META_ON)) == 0) {
            if (down) tab(e.isShiftPressed());
            return true;
        }
        View f = focused();
        if ((k == KeyEvent.KEYCODE_ENTER || k == KeyEvent.KEYCODE_SPACE || k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_NUMPAD_ENTER) && f != null && !(f instanceof EditText)) {
            int flags = flags(f);
            if ((flags & (VeinMotion.F_TAP | VeinMotion.F_PRESS)) == 0) return false;
            if (down) { if (e.getRepeatCount() == 0) VeinMotion.down(f, true); return true; }
            VeinMotion.down(f, false);
            Vein.event(f, EV_TAP, mods(e.getMetaState()), 0, null);
            return true;
        }
        return down && VeinGestureScroll.key(e, f);
    }
    /** The `tab` service: once the frame of the event is on screen. */
    static void tabSoon(boolean back) { Vein.main.post(() -> tab(back)); }
    /** Moves the focus on from what has it, or else from the start of what is in front; inside the trap it is in. */
    static void tab(boolean back) {
        Activity a = Vein.activity;
        if (a == null) return;
        View current = focused();
        View root = null;
        for (View c = current; c != null && root == null; ) {
            Hand h = hands.get(c);
            if (h != null && h.trap) root = c;
            ViewParent p = c.getParent();
            c = p instanceof View ? (View) p : null;
        }
        if (root == null) root = a.getWindow().getDecorView();
        ArrayList<View> all = new ArrayList<>();
        stops(root, current, all);
        int n = all.size();
        if (n == 0) return;
        int i = current == null ? (back ? 0 : -1) : all.indexOf(current);
        if (i < 0 && current != null) i = back ? 0 : -1;
        for (int k = 0; k < n; k++) {
            i = (i + (back ? n - 1 : 1)) % n;
            View v = all.get(i);
            if (!stop(v)) continue;
            if (v.requestFocus(back ? View.FOCUS_BACKWARD : View.FOCUS_FORWARD)) { keyboardLook(v); return; }
        }
    }
    private static boolean stop(View v) {
        Hand h = hands.get(v);
        if (h != null && h.declared) return h.stop;
        return v.isFocusable() && v.isEnabled();
    }
    private static void stops(View v, View current, ArrayList<View> out) {
        if (v.getVisibility() != View.VISIBLE || v.getAlpha() < 0.01f || VeinMotion.deaf(v)) return;
        if (v == current || (stop(v) && v != Vein.root && !(v instanceof ViewGroup && ((ViewGroup) v).getDescendantFocusability() == ViewGroup.FOCUS_BLOCK_DESCENDANTS && !v.isFocusable()))) {
            if (v == current || v.isFocusable()) out.add(v);
        }
        if (v instanceof EditText) return;
        // Tab goes past a control that is no stop, whatever widgets are in it.
        Hand h = v instanceof VeinControl ? hands.get(v) : null;
        if (h != null && h.declared && !h.stop) { if (current != null && current != v && within(current, v)) out.add(current); return; }
        if (v instanceof ViewGroup) {
            ViewGroup g = (ViewGroup) v;
            if (g.getDescendantFocusability() == ViewGroup.FOCUS_BLOCK_DESCENDANTS) return;
            for (int i = 0; i < g.getChildCount(); i++) stops(g.getChildAt(i), current, out);
        }
    }
    /** The `blur` service: what has the focus gives it up, and the keyboard goes (A1's `VeinFieldKeys.blur`). */
    static void blur() { VeinFieldKeys.blur(); }
}
