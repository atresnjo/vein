package io.github.atresnjo.vein;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import java.lang.ref.WeakReference;

/**
 * An overlay (`View.overlay`, vein/facet.blood): content in the layer above the root, so above sheets too, placed against
 * its anchor inside the safe area and above the keyboard, and following the anchor while it moves. Touches outside go on
 * to what is under them unless it is modal; a press outside, the back gesture and Escape tell the app it wants it gone.
 * It can be swiped to its edge. Its content is `box`.
 */
final class VeinNavOverlay extends ViewGroup implements Vein.Holder, VeinNavLayer.Leaves, VeinGesture.Covers {
    static final int HERE = 0, POINTER = 1, CENTER = 2, EDGE = 3;
    static final int BOTTOM = 0, TOP = 1, RIGHT = 2, LEFT = 3, OVER = 4;
    static final int FLIP = 1, MODAL = 4, DISMISS = 8, PASSIVE = 16, SWIPE = 32, MATERIAL = 64;

    final int slot;
    final VeinBox box;
    private WeakReference<View> anchor, carrier = new WeakReference<>(null);
    private int kind = HERE, side = BOTTOM, align, flags = PASSIVE, shadeL, shadeD;
    private float gap = VeinNav.dp(4), margin = VeinNav.dp(8);
    private final float px, py;
    private int bw, bh, placed = BOTTOM, told = -1;
    private float dragX, dragY, fling, shade, comes = 1, veil = 1;
    private boolean shown, away, gone, modalCounted;
    private ValueAnimator fading;
    private final Rect at = new Rect();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final ViewTreeObserver.OnPreDrawListener follow = () -> { catchUp(); return true; };
    private static int modals;

    private VeinNavOverlay(Context c, int slot, View anchor) {
        super(c);
        this.slot = slot;
        this.anchor = new WeakReference<>(anchor);
        px = VeinNavLayer.touchX; py = VeinNavLayer.touchY;
        box = new VeinBox(c, slot);
        box.setVisibility(INVISIBLE);
        addView(box);
        setWillNotDraw(false);
        setClipChildren(false);
    }
    static VeinNavOverlay make(int slot, View anchor) {
        if (VeinMotion.backdrop == null) VeinMotion.backdrop = VeinNavOverlay::veiled;
        VeinNavOverlay o = new VeinNavOverlay(Vein.context, slot, anchor == null ? Vein.root : anchor);
        VeinNavLayer l = VeinNavLayer.overlays();
        if (l != null) l.addView(o);
        return o;
    }

    @Override public ViewGroup inside() { return box; }
    @Override public void frame(int l, int t, int r, int b) { bw = r - l; bh = b - t; place(); }

    /** Facet 9: anchor, side, align, gap, margin, flags, and the backdrop's color as light and dark. */
    void set(int kind, int side, int align, float gap, float margin, int flags, int shadeL, int shadeD) {
        this.kind = kind; this.side = side; this.align = align; this.gap = gap; this.margin = margin; this.flags = flags;
        this.shadeL = shadeL; this.shadeD = shadeD;
        boolean modal = modal();
        if (modal && !modalCounted) { modalCounted = true; modals++; hideBelow(); fadeShade(true); }
        else if (!modal && modalCounted) { modalCounted = false; modals--; hideBelow(); shade = 0; }
        place();
        VeinNavBack.update();
    }
    private boolean modal() { return !gone && (flags & MODAL) != 0 && (flags & PASSIVE) == 0; }
    private boolean takesEscape() { return !gone && ((flags & DISMISS) != 0 || (flags & (MODAL | PASSIVE)) == MODAL); }
    /** TalkBack leaves out what is under a modal overlay. */
    /** Whether a modal overlay is open: what is under it is left out for TalkBack (A8's `VeinAccess.modal`). */
    static boolean anyModal() { return modals > 0; }
    /** TalkBack leaves out what is under a modal overlay, with the sheets and windows that are modal (A8). */
    private static void hideBelow() { VeinAccess.modal(); }
    private void fadeShade(boolean in) {
        if (VeinNav.calm()) { shade = in ? 1 : 0; invalidate(); return; }
        ValueAnimator a = ValueAnimator.ofFloat(shade, in ? 1 : 0);
        fading = a;
        a.setDuration(200);
        a.addUpdateListener(x -> { shade = (float) x.getAnimatedValue(); repaint(); });
        a.start();
    }
    private void repaint() { invalidate(); if (getParent() == null && VeinNavLayer.overlays != null) VeinNavLayer.overlays.invalidate(); }

    @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { place(); }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); getViewTreeObserver().addOnPreDrawListener(follow); }
    @Override protected void onDetachedFromWindow() { getViewTreeObserver().removeOnPreDrawListener(follow); super.onDetachedFromWindow(); }

    // ---- Where it goes

    /** The anchor in the layer, and whether it is out of sight. */
    private boolean anchorRect(Rect out) {
        if (kind == POINTER) {
            int[] me = new int[2];
            getLocationInWindow(me);
            out.set(Math.round(px - me[0]), Math.round(py - me[1]), Math.round(px - me[0]), Math.round(py - me[1]));
            return false;
        }
        View a = anchor.get();
        if (a == null || a.getWindowToken() == null) { out.setEmpty(); return true; }
        int[] p = new int[2];
        VeinNav.seenIn(a, this, p);
        out.set(p[0], p[1], p[0] + a.getWidth(), p[1] + a.getHeight());
        return !a.isShown() || !a.getGlobalVisibleRect(new Rect());
    }
    private void catchUp() {
        if (gone) return;
        if (carrier.get() != null) invalidate();
        if (kind != HERE) return;
        Rect now = new Rect();
        boolean hid = anchorRect(now);
        if (!now.equals(at) || hid != away) place();
    }
    private static float cross(int align, float lo, float hi, float len) { return align == 1 ? (lo + hi - len) / 2 : align == 2 ? hi - len : lo; }
    private static float within(float v, float lo, float hi, float len) { return Math.max(lo, Math.min(v, hi - len)); }

    void place() {
        int W = getWidth(), H = getHeight();
        if (gone || W <= 0) return;
        int[] s = VeinNav.windowSafe();
        boolean hugs = kind == EDGE && margin <= 0 && side != OVER;
        if (hugs) { s[0] = 0; s[2] = 0; if (side != BOTTOM) s[1] = 0; if (side != TOP) s[3] = 0; }
        RectF area = new RectF(s[0], s[1], W - s[2], H - s[3]);
        float mx = Math.min(margin, area.width() / 2), my = Math.min(margin, area.height() / 2);
        area.inset(mx, my);
        float w = bw, h = bh, g = gap;
        RectF a;
        if (kind < CENTER) { Rect r = new Rect(); away = anchorRect(r); at.set(r); a = new RectF(r); } else { a = new RectF(area); away = false; }
        int sd = side;
        float x, y;
        if (kind == CENTER || (kind == EDGE && sd == OVER)) {
            x = area.centerX() - w / 2;
            y = kind == CENTER && sd == TOP ? area.top + Math.min(area.height() / 5, Math.max(area.height() - VeinNav.dp(420), 0)) : area.centerY() - h / 2;
        } else if (kind == EDGE) {
            if (sd == BOTTOM || sd == TOP) { x = cross(align, area.left, area.right, w); y = sd == TOP ? area.top : area.bottom - h; }
            else { x = sd == LEFT ? area.left : area.right - w; y = cross(align, area.top, area.bottom, h); }
        } else if (sd == OVER) { x = cross(align, a.left, a.right, w); y = a.top + g; }
        else {
            float[] space = {area.bottom - a.bottom - g, a.top - g - area.top, area.right - a.right - g, a.left - g - area.left};
            int other = sd ^ 1;
            float need = sd >= RIGHT ? w : h;
            float has = space[sd], there = space[other];
            if ((flags & FLIP) != 0 && has < need && (there >= need || there > has)) sd = other;
            if (sd == TOP) { x = cross(align, a.left, a.right, w); y = a.top - g - h; }
            else if (sd == BOTTOM) { x = cross(align, a.left, a.right, w); y = a.bottom + g; }
            else if (sd == LEFT) { x = a.left - g - w; y = cross(align, a.top, a.bottom, h); }
            else { x = a.right + g; y = cross(align, a.top, a.bottom, h); }
        }
        placed = sd == OVER ? BOTTOM : sd;
        if (sd != (told < 0 ? side : told)) {
            told = sd;
            final int now = sd;
            VeinNav.later(() -> { if (!gone) VeinNav.emit(this, VeinNav.ON_PLACED, now, null); });
        }
        x = within(x, area.left, area.right, w);
        y = within(y, area.top, area.bottom, h);
        int l = Math.round(x), t = Math.round(y);
        VeinNav.place(box, l, t, l + bw, t + bh);
        box.setTranslationX(dragX);
        box.setTranslationY(dragY);
        boolean show = !away && (w > 0 || h > 0);
        box.setVisibility(show ? VISIBLE : INVISIBLE);
        if (show && !shown) opened();
        invalidate();
    }
    private void opened() {
        shown = true;
        if ((flags & PASSIVE) == 0) box.sendAccessibilityEvent(android.view.accessibility.AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED);
        if (VeinNav.calm()) return;
        if (VeinDrawEffect.passes(this, true, null)) { // through its shader (facet 601), its backdrop with it
            if (fading != null) fading.cancel();
            shade = modal() ? 1 : 0;
            return;
        }
        comes = 0;
        ValueAnimator a = ValueAnimator.ofFloat(0, 1);
        a.setDuration(120);
        a.addUpdateListener(x -> { comes = (float) x.getAnimatedValue(); setAlpha(comes); });
        a.start();
    }

    // ---- What it draws: the backdrop of a modal one, and the material behind its content

    @Override protected void onDraw(Canvas c) {
        if (modal() || (gone && shade > 0)) {
            int color = VeinNav.pick(shadeL, shadeD);
            if ((color >>> 24) > 0) {
                paint.setColor(color);
                paint.setAlpha(Math.round((color >>> 24) * shade * veil));
                c.drawRect(0, 0, getWidth(), getHeight(), paint);
            }
        }
        if ((flags & MATERIAL) == 0 || box.getVisibility() != VISIBLE) return;
        View under = carrier.get() != null ? carrier.get() : box;
        int[] p = new int[2];
        VeinNav.seenIn(under, this, p);
        Outline o = new Outline();
        float r = 0;
        if (under.getOutlineProvider() != null) { under.getOutlineProvider().getOutline(under, o); r = Math.max(0, o.getRadius()); }
        paint.setColor((VeinNav.surfaceHigh() & 0x00FFFFFF) | 0xF2000000);
        paint.setAlpha(Math.round(0xF2 * box.getAlpha()));
        // The box's own alpha is the app's opacity; the overlay's is its coming and going.
        c.drawRoundRect(p[0], p[1], p[0] + under.getWidth() * under.getScaleX(), p[1] + under.getHeight() * under.getScaleY(), r, r, paint);
    }
    /** Facet 412 (A6's `VeinMotion.backdrop`): how much of the backdrop of the overlay `v` is in shows, 0 to 1, as a
     *  drive of `v` goes; a sheet of base/sheet.blood dragged away clears it. */
    static void veiled(View v, float share) {
        for (ViewParent p = v == null ? null : v.getParent(); p != null; p = p.getParent()) {
            if (p instanceof VeinNavOverlay) {
                VeinNavOverlay o = (VeinNavOverlay) p;
                float s = Math.max(0, Math.min(1, share));
                if (s != o.veil) { o.veil = s; o.repaint(); }
                return;
            }
        }
    }
    /** Facet 411: a node in an overlay takes its material along as it moves. */
    static void carry(View v, boolean on) {
        for (ViewParent p = v == null ? null : v.getParent(); p != null; p = p.getParent()) {
            if (p instanceof VeinNavOverlay) { ((VeinNavOverlay) p).carrier = new WeakReference<>(on ? v : null); ((VeinNavOverlay) p).invalidate(); return; }
        }
    }

    // ---- Touches

    private boolean inBox(float x, float y) {
        if (box.getVisibility() != VISIBLE) return false;
        float l = box.getLeft() + box.getTranslationX(), t = box.getTop() + box.getTranslationY();
        return x >= l && y >= t && x < l + box.getWidth() && y < t + box.getHeight();
    }
    @Override public boolean covers(float x, float y) { return !gone && (flags & PASSIVE) == 0 && ((flags & MODAL) != 0 || inBox(x, y)); }
    /** Whether a touch at `x`, `y` is its own: in its content, or in an overlay that opened from it. */
    private boolean holds(VeinNavLayer layer, float x, float y) {
        if (inBox(x, y)) return true;
        for (int i = 0; i < layer.getChildCount(); i++) {
            View k = layer.getChildAt(i);
            if (k == this || !(k instanceof VeinNavOverlay)) continue;
            VeinNavOverlay o = (VeinNavOverlay) k;
            View a = o.anchor.get();
            if (!o.gone && a != null && isIn(a, box) && o.holds(layer, x, y)) return true;
        }
        return false;
    }
    private static boolean isIn(View v, View root) {
        for (View at = v; at != null; at = at.getParent() instanceof View ? (View) at.getParent() : null) if (at == root) return true;
        return false;
    }
    /** A touch went down: overlays it is outside of hear so, from the top down to the first modal one. Touches elsewhere
     *  go on to what is under them; one on the anchor of an overlay that heard it only closes that, so that its trigger
     *  does not open it again. True when the layer takes the touch. */
    static boolean touched(VeinNavLayer layer, float x, float y, boolean handled) {
        boolean swallow = false;
        for (int i = layer.getChildCount() - 1; i >= 0; i--) {
            View k = layer.getChildAt(i);
            if (!(k instanceof VeinNavOverlay)) continue;
            VeinNavOverlay o = (VeinNavOverlay) k;
            if (o.gone || (o.flags & PASSIVE) != 0) continue;
            if (o.holds(layer, x, y)) return swallow;
            if ((o.flags & DISMISS) != 0) {
                VeinNav.later(() -> { if (!o.gone) VeinNav.emit(o, VeinNav.ON_DISMISS, VeinNav.GONE_OUTSIDE, null); });
                swallow = swallow || (o.kind == HERE && o.at.contains(Math.round(x), Math.round(y)));
            }
            if ((o.flags & MODAL) != 0) return true;
        }
        return swallow;
    }
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (gone || (flags & PASSIVE) != 0) return false;
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN && !inBox(e.getX(), e.getY())) return false;
        super.dispatchTouchEvent(e);
        return true;
    }

    // ---- Swiping to its edge

    private float x0, y0;
    private boolean dragging;
    private VelocityTracker speed;
    private float dx() { return placed == RIGHT ? 1 : placed == LEFT ? -1 : 0; }
    private float dy() { return placed == TOP ? -1 : placed == BOTTOM ? 1 : 0; }
    @Override public boolean onInterceptTouchEvent(MotionEvent e) {
        if ((flags & SWIPE) == 0) return false;
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                x0 = e.getRawX(); y0 = e.getRawY(); dragging = false;
                if (speed != null) speed.recycle();
                speed = VelocityTracker.obtain();
                speed.addMovement(e);
                return false;
            case MotionEvent.ACTION_MOVE: {
                speed.addMovement(e);
                float mx = e.getRawX() - x0, my = e.getRawY() - y0;
                boolean wide = dx() != 0;
                if (VeinGesture.claims(wide)) return false; // what was pressed drags that way itself
                float along = wide ? mx : my, acrossBy = wide ? my : mx;
                int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
                if (Math.abs(along) < slop || Math.abs(along) <= Math.abs(acrossBy)) return false;
                // Content that can still scroll back toward its start scrolls first.
                int dir = (int) Math.signum(wide ? -dx() : -dy());
                if (scrolls(box, e.getX() - box.getLeft() - box.getTranslationX(), e.getY() - box.getTop() - box.getTranslationY(), wide, dir)) return false;
                dragging = true;
                x0 = e.getRawX(); y0 = e.getRawY();
                getParent().requestDisallowInterceptTouchEvent(true);
                VeinGesture.taken();
                return true;
            }
        }
        return false;
    }
    private static boolean scrolls(ViewGroup g, float x, float y, boolean wide, int dir) {
        for (int i = g.getChildCount() - 1; i >= 0; i--) {
            View k = g.getChildAt(i);
            float kx = x - k.getLeft() + g.getScrollX(), ky = y - k.getTop() + g.getScrollY();
            if (kx < 0 || ky < 0 || kx >= k.getWidth() || ky >= k.getHeight() || k.getVisibility() != VISIBLE) continue;
            if (wide ? k.canScrollHorizontally(dir) : k.canScrollVertically(dir)) return true;
            if (k instanceof ViewGroup && scrolls((ViewGroup) k, kx, ky, wide, dir)) return true;
        }
        return false;
    }
    private static float rubber(float x, float dim) { float d = Math.max(dim, 1); return (1 - 1 / (x * 0.55f / d + 1)) * d; }
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!dragging) return true;
        speed.addMovement(e);
        float tx = e.getRawX() - x0, ty = e.getRawY() - y0;
        float along = tx * dx() + ty * dy(), len = dx() != 0 ? bw : bh;
        float shownBy = along >= 0 ? along : -rubber(-along, len);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_MOVE:
                dragX = dx() * shownBy; dragY = dy() * shownBy;
                box.setTranslationX(dragX); box.setTranslationY(dragY);
                invalidate();
                return true;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_CANCEL: {
                dragging = false;
                speed.computeCurrentVelocity(1000);
                float v = speed.getXVelocity() * dx() + speed.getYVelocity() * dy();
                if (e.getActionMasked() == MotionEvent.ACTION_UP && along > 0 && (along > len * 0.4f || v > VeinNav.dp(700))) {
                    fling = Math.max(v, 1);
                    VeinNav.emit(this, VeinNav.ON_DISMISS, VeinNav.GONE_SWIPE, null);
                    if (gone) return true;
                    fling = 0;
                }
                dragX = 0; dragY = 0;
                box.animate().translationX(0).translationY(0).setDuration(300).setInterpolator(VeinNav.DECELERATE).start();
                return true;
            }
        }
        return true;
    }

    // ---- Going

    /** The back gesture, or Escape: true when it took it. */
    boolean escape() {
        if (!takesEscape()) return false;
        if ((flags & DISMISS) != 0) VeinNav.emit(this, VeinNav.ON_DISMISS, VeinNav.GONE_ESCAPE, null);
        return true;
    }
    boolean takesBack() { return takesEscape(); }
    @Override public boolean leave(Runnable done) {
        if (gone) return false;
        gone = true;
        if (modalCounted) { modalCounted = false; modals--; hideBelow(); }
        View f = findFocus();
        if (f != null) f.clearFocus();
        if (!shown || VeinNav.calm()) return false;
        if (fling <= 0 && VeinDrawEffect.passes(this, false, null)) return false; // through its shader (facet 601), without it at once
        if (shade > 0) fadeShade(false);
        if (fling > 0) {
            float rest = dx() != 0 ? getWidth() : getHeight();
            box.animate().translationXBy(dx() * rest).translationYBy(dy() * rest).setDuration((long) Math.max(120, Math.min(350, rest / Math.max(fling, 600) * 1000)))
                .setInterpolator(VeinNav.DECELERATE).setUpdateListener(x -> repaint()).withEndAction(done).start();
        } else animate().alpha(0).setDuration(150).setUpdateListener(x -> repaint()).withEndAction(done).start();
        return true;
    }
    static VeinNavOverlay frontTaker() {
        VeinNavLayer l = VeinNavLayer.overlays;
        if (l == null) return null;
        for (int i = l.getChildCount() - 1; i >= 0; i--) {
            View k = l.getChildAt(i);
            if (k instanceof VeinNavOverlay && ((VeinNavOverlay) k).takesEscape()) return (VeinNavOverlay) k;
        }
        return null;
    }
}
