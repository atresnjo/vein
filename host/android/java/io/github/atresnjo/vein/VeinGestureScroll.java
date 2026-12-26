package io.github.atresnjo.vein;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Choreographer;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.WindowInsets;
import android.view.inputmethod.InputMethodManager;
import android.widget.EdgeEffect;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.OverScroller;
import android.widget.TextView;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.WeakHashMap;

/**
 * A scroll view of a node that scrolls by itself rather than through the system's ScrollView: both ways, by pages or
 * to stops, past its insets, zoomed by two fingers, pulled to refresh, with headers that stick, rows that swipe to
 * their actions or are lifted to another place, and the stretch of Android's own edges. Its place is the view's scroll
 * position, so that what is in it is pressed where it is drawn. Each scroll is EV_SCROLL in points: the top and the
 * height seen, and in the body the left (from the right end when it runs right to left), the width and the scale.
 * host/android/motion/scroll.blood makes it for every K_SCROLL.
 */
final class VeinGestureScroll extends VeinScroll {
    static final int PAGING = 1, ONE_STOP = 2, STIFF = 4, BARE = 8, LOCKED = 16, REFRESH = 128, REFRESHING = 256;
    static final int Z_USER = 1, Z_BOUNCES = 2, Z_CENTERS = 4, Z_GLIDES = 8;
    static final int EV_SCROLL = 6, ON_REFRESH = 3100, ON_SWIPE = 3101, ON_MOVE = 3102, ON_KEY_END = 3105;
    static final float GLIDE = 0.35f;

    private int flags, align, dismiss = 2, inL, inT, inR, inB;
    private float snap, rate;
    private int cw, ch;
    private boolean rtl;
    private float start;                     // right to left: how far it is from its right end
    private boolean zooms;
    private float zoom = 1, zLow = 1, zHigh = 1, zAsked, wide;
    private int zFlags;
    boolean side, lifts;

    private final OverScroller scroller;
    private final EdgeEffect top, bottom, left, right;
    private final int slop, minFling, maxFling;
    private VelocityTracker speed;
    private boolean dragging, swiping, pinching, lifting, pulling, liftNow, flung;
    private float downX, downY, lastX, lastY;
    private float downWX, downWY;            // where the finger went down, in the window
    private int ways;                        // which ways this drag goes: 1 sideways, 2 down, 3 both
    private float beganX, beganY;            // where a drag began, for one stop at a time
    // A glide from code, or to a stop.
    private boolean gliding;
    private float gFromX, gFromY, gToX, gToY, gSecs;
    private long gBegan;
    private boolean gEases;
    // Two fingers.
    private float span0, zoom0;
    // Refreshing.
    private float pull;
    private boolean spinning;
    private ValueAnimator pullBack;
    private Runnable asks;                   // a part that has it pulled to refresh (A2's `refresh`), whether it is busy, and its color
    private boolean asksBusy;
    private int asksColor;
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    // The bars that show where it is.
    private long shown;
    private Runnable lift;

    VeinGestureScroll(Context c, int slot) {
        super(c, slot);
        // VeinScroll's own system scroll view gives way to scrolling of its own.
        ViewParent was = content.getParent();
        if (was instanceof ViewGroup) ((ViewGroup) was).removeView(content);
        removeAllViews();
        addView(content, new FrameLayout.LayoutParams(0, 0));
        scroller = new OverScroller(c);
        ViewConfiguration vc = ViewConfiguration.get(c);
        slop = vc.getScaledTouchSlop();
        minFling = vc.getScaledMinimumFlingVelocity();
        maxFling = vc.getScaledMaximumFlingVelocity();
        top = new EdgeEffect(c); bottom = new EdgeEffect(c); left = new EdgeEffect(c); right = new EdgeEffect(c);
        setWillNotDraw(false);
        setClipChildren(true);
        setFocusableInTouchMode(false);
        setDescendantFocusability(FOCUS_AFTER_DESCENDANTS);
    }
    static View make(int slot) {
        VeinGestureScroll s = new VeinGestureScroll(Vein.context, slot);
        VeinGesture.attach();
        return s;
    }
    static VeinGestureScroll of(View v) { return v instanceof VeinGestureScroll ? (VeinGestureScroll) v : null; }
    private static float dp() { return Vein.density > 0 ? Vein.density : 1; }

    // ---- Size and place

    @Override protected void onMeasure(int w, int h) {
        setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h));
        content.measure(MeasureSpec.makeMeasureSpec(cw, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(ch, MeasureSpec.EXACTLY));
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { content.layout(0, 0, cw, ch); seat(); }
    @Override void content(int w, int h) {
        cw = w; ch = h;
        content.setLayoutParams(new FrameLayout.LayoutParams(w, h));
        content.measure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY));
        content.layout(0, 0, w, h);
        seat();
        if (rtl) hold(); else clampNow();
        pin();
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        if (rtl) hold(); else clampNow();
        if (ow > 0 && oh > 0 && (w != ow || h != oh)) keepTyping();
    }
    /** Whether it can scroll that way: A5's sheets and overlays ask before they take a drag, and Android's own
     *  answer knows nothing of a scroll position of our own. */
    @Override public boolean canScrollVertically(int d) {
        if ((flags & LOCKED) != 0) return false;
        int y = getScrollY();
        return d < 0 ? y > minY() : d > 0 && y < maxY();
    }
    @Override public boolean canScrollHorizontally(int d) {
        if ((flags & LOCKED) != 0) return false;
        int x = getScrollX();
        return d < 0 ? x > minX() : d > 0 && x < maxX();
    }
    @Override public boolean dispatchTouchEvent(MotionEvent e) { VeinGesture.dispatching(this, e); return super.dispatchTouchEvent(e); }
    /** As the system's scroll view: what is in it waits to look pressed, and a slider waits for the finger to go sideways. */
    @Override public boolean shouldDelayChildPressedState() { return true; }
    /** A view inside that keeps the finger from the start (a wheel, a map, the terminal) lifts no row. */
    @Override public void requestDisallowInterceptTouchEvent(boolean on) {
        if (on) unpostLift();
        super.requestDisallowInterceptTouchEvent(on);
    }
    private float z() { return zooms ? zoom : 1; }
    private float contentW() { return (zooms && (zFlags & Z_CENTERS) != 0 && wide > 0 ? wide : cw) * z(); }
    private float contentH() { return ch * z(); }
    int minX() { return -inL; }
    int maxX() { return Math.max(minX(), Math.round(contentW()) - getWidth() + inR); }
    int minY() { return -inT; }
    int maxY() { return Math.max(minY(), Math.round(contentH()) - getHeight() + inB); }
    private boolean wide() { return contentW() > getWidth() + 0.5f; }
    private boolean tall() { return contentH() > getHeight() + 0.5f; }
    /** Whether a finger scrolls it this way. */
    boolean scrolls(boolean across) {
        if ((flags & LOCKED) != 0) return false;
        if (across) return wide();
        return tall() || pulls() || ((flags & STIFF) == 0 && !wide());
    }
    private void clampNow() {
        int x = Math.max(minX(), Math.min(maxX(), getScrollX())), y = Math.max(minY(), Math.min(maxY(), getScrollY()));
        if (x != getScrollX() || y != getScrollY()) scrollTo(x, y);
    }
    /** Content smaller than it, zoomed out, is in its middle or where it starts. */
    private void seat() {
        if (!zooms) { content.setTranslationX(0); content.setTranslationY(0); return; }
        float x = Math.max(0, getWidth() - inL - inR - contentW()), y = Math.max(0, getHeight() - inT - inB - contentH());
        boolean middle = (zFlags & Z_CENTERS) != 0;
        float tx = middle ? x / 2 : rtl ? x : 0, ty = middle ? y / 2 : 0;
        if (middle && wide > 0) tx -= (cw - wide) * zoom * (rtl ? 0 : 0);
        content.setTranslationX(tx);
        content.setTranslationY(ty);
    }

    // ---- Right to left: Blood's x counts from the right end

    @Override public void onRtlPropertiesChanged(int dir) {
        super.onRtlPropertiesChanged(dir);
        setRtl(dir == LAYOUT_DIRECTION_RTL);
    }
    private void setRtl(boolean on) {
        if (on == rtl) return;
        float x = rtl ? start : getScrollX() - minX();
        rtl = on;
        start = x;
        if (on) hold(); else scrollTo(minX() + Math.round(x), getScrollY());
        seat();
    }
    /** Right to left: as far from its right end as it was, whatever the widths are now. */
    private void hold() {
        int x = Math.max(minX(), Math.min(maxX(), Math.round(maxX() - start)));
        int y = Math.max(minY(), Math.min(maxY(), getScrollY()));
        if (x != getScrollX() || y != getScrollY()) super.scrollTo(x, y);
    }
    /** An x as Blood has it, from the side the content starts, and back. */
    private float mirrored(float x) { return rtl ? maxX() + minX() - x : x; }

    // ---- What Blood hears

    @Override protected void onScrollChanged(int x, int y, int ox, int oy) {
        super.onScrollChanged(x, y, ox, oy);
        if (rtl) start = maxX() - x;
        if (!swiping) Swipe.scrolled(this);
        pin();
        shown = System.currentTimeMillis();
        tell();
    }
    private void tell() {
        float d = dp();
        float x = mirrored(getScrollX());
        ByteBuffer b = ByteBuffer.allocate(zooms ? 12 : 8).order(ByteOrder.LITTLE_ENDIAN);
        b.putFloat(x / d).putFloat(getWidth() / d);
        if (zooms) b.putFloat(zoom);
        // One that leaves by its exit is no node's: neither its node nor motion hears it, as its slot may be another's.
        if (!Vein.known(this)) return;
        Vein.event(this, EV_SCROLL, getScrollY() / d, getHeight() / d, b.array());
        if (slot != 0) VeinMotion.heard(1, slot, x / d / z(), getScrollY() / d / z(), null);
    }
    /** Where it is, as drives follow it: points of the content, sideways from the side it starts. */
    float[] at() { float d = dp(); return new float[] {mirrored(getScrollX()) / d / z(), getScrollY() / d / z()}; }
    static float[] at(View v) { VeinGestureScroll s = of(v); return s == null ? new float[] {Float.NaN, Float.NaN} : s.at(); }
    /** The slot of the scroll view around `v`, 0 for none. */
    static int around(View v) {
        if (v == null) return 0;
        for (ViewParent p = v.getParent(); p instanceof View; p = p.getParent()) if (p instanceof VeinGestureScroll) return ((VeinGestureScroll) p).slot;
        return 0;
    }

    // ---- What Blood says

    /** Facet 12: flags, the step of stops, where they are, the insets, how the keyboard goes, and the deceleration. */
    static void ways(View v, int flags, float snap, int align, float l, float t, float r, float b, int dismiss, float rate) {
        VeinGestureScroll s = of(v);
        if (s == null) return;
        boolean starts = s.rtl && Math.abs(s.start) < 1;
        int was = s.flags;
        s.flags = flags; s.snap = snap; s.align = align; s.dismiss = dismiss; s.rate = rate;
        s.inL = Math.round(l); s.inT = Math.round(t); s.inR = Math.round(r); s.inB = Math.round(b);
        if (starts) s.start = 0;
        if ((flags & REFRESHING) != 0 && (was & REFRESHING) == 0) s.spin(true);
        else if ((flags & REFRESHING) == 0 && s.spinning && !s.asksBusy) s.spin(false);
        if (s.rtl) s.hold(); else s.clampNow();
        s.invalidate();
    }
    /** Facet 210: the list runs sideways (1), and its rows can be lifted to another place (2). */
    static void list(View v, int flags) {
        VeinGestureScroll s = of(v);
        if (s == null) return;
        s.side = (flags & 1) != 0;
        s.lifts = (flags & 2) != 0;
    }
    /** Facet 600: the scales it may have, the one the app sets, its ways, and how much of the content's width is content. */
    static void zooming(View v, float low, float high, float to, int flags, float wide) {
        VeinGestureScroll s = of(v);
        if (s == null) return;
        if (low <= 0 || high <= low) {
            if (!s.zooms) return;
            float at = s.getScrollX() / s.zoom, y = s.getScrollY() / s.zoom;
            s.zooms = false; s.zoom = 1;
            s.content.setScaleX(1); s.content.setScaleY(1);
            s.seat();
            s.scrollTo(Math.round(at), Math.round(y));
            s.clampNow();
            return;
        }
        boolean fresh = !s.zooms;
        s.zooms = true;
        s.zLow = low; s.zHigh = high; s.zFlags = flags; s.wide = wide;
        s.content.setPivotX(0); s.content.setPivotY(0);
        if (fresh) { s.zoom = 1; s.content.setScaleX(1); s.content.setScaleY(1); }
        if (to > 0 && to != s.zAsked) { float goal = to; boolean anim = !fresh && (flags & Z_GLIDES) != 0; s.post(() -> s.zoomTo(goal, s.getWidth() / 2f, s.getHeight() / 2f, anim)); }
        s.zAsked = to;
        if (s.zoom < low || s.zoom > high) s.post(() -> s.zoomTo(s.zoom, s.getWidth() / 2f, s.getHeight() / 2f, false));
        s.seat();
    }
    /** The `scroll` service: 0 by, 1 to, 2 to the end, 3 to the end sideways, 4 to instead of where a glide goes. */
    static void scroll(View v, int op, float x, float y, boolean animated) {
        VeinGestureScroll s = of(v);
        if (s == null) return;
        if (op == 4) { if (s.gliding) s.retarget(s.unmirror(x), y); return; }
        float bx = s.getScrollX() + (s.rtl ? -x : x), by = s.getScrollY() + y;
        if (op == 0 && !animated) { if (s.gliding) { s.gFromX += bx - s.getScrollX(); s.gFromY += by - s.getScrollY(); s.scrollTo(Math.round(bx), Math.round(by)); } else s.go(bx, by, false); return; }
        float tx = op == 0 ? bx : op == 1 ? s.unmirror(x) : op == 2 ? s.getScrollX() : (s.rtl ? s.minX() : s.maxX());
        float ty = op == 0 ? by : op == 1 ? y : op == 2 ? s.maxY() : s.getScrollY();
        s.go(tx, ty, animated);
    }
    private float unmirror(float x) { return rtl ? maxX() + minX() - x : x; }
    /** The `zoom` service: about the middle (0), a point (1) or a rectangle (2), in the content's pixels. */
    static void zoom(View v, int kind, float scale, float x, float y, float w, float h, boolean animated) {
        VeinGestureScroll s = of(v);
        if (s == null || !s.zooms) return;
        float to = scale;
        if (kind == 2) { if (w <= 0 || h <= 0) return; to = Math.min(s.getWidth() / w, s.getHeight() / h); }
        if (kind == 0) { s.zoomTo(to, s.getWidth() / 2f, s.getHeight() / 2f, animated); return; }
        float cx = (s.rtl ? s.cw - x - w / 2 : x + w / 2), cy = y + h / 2;
        s.zoomAround(to, cx, cy, animated);
    }
    /** Scrolls so that `y` is at its top: the core's `reveal` and `scroll_to`. */
    @Override void scrollTo(int y, boolean animated) { go(getScrollX(), y, animated); }

    // ---- Scrolling from code: it goes on when what is in it moves under it, as a list measuring what is above does

    void go(float x, float y, boolean animated) {
        float tx = Math.max(minX(), Math.min(maxX(), x)), ty = Math.max(minY(), Math.min(maxY(), y));
        stopAll();
        if (!animated || !isAttachedToWindow() || VeinMotion.scale() == 0 || (Math.round(tx) == getScrollX() && Math.round(ty) == getScrollY())) {
            scrollTo(Math.round(tx), Math.round(ty));
            return;
        }
        glide(tx, ty, GLIDE * Math.max(0.01f, VeinMotion.scale()), false);
    }
    private void glide(float x, float y, float secs, boolean eases) {
        gliding = true;
        gEases = eases;
        gFromX = getScrollX(); gFromY = getScrollY(); gToX = x; gToY = y;
        gSecs = Math.max(0.01f, secs);
        gBegan = System.nanoTime();
        postInvalidateOnAnimation();
    }
    private void retarget(float x, float y) {
        float e = glided();
        float tx = Math.max(minX(), Math.min(maxX(), x)), ty = Math.max(minY(), Math.min(maxY(), y));
        if (e < 0.999f) { gFromX = (getScrollX() - tx * e) / (1 - e); gFromY = (getScrollY() - ty * e) / (1 - e); }
        gToX = tx; gToY = ty;
    }
    private float glided() {
        float t = Math.min(1, (System.nanoTime() - gBegan) / 1e9f / gSecs);
        if (gEases) { float u = 1 - t; return 1 - u * u * u; }
        float u = 2 - 2 * t;
        return t < 0.5f ? 4 * t * t * t : 1 - u * u * u / 2;
    }
    private void stopAll() {
        gliding = false;
        if (!scroller.isFinished()) scroller.abortAnimation();
    }
    @Override public void computeScroll() {
        if (gliding) {
            float e = glided();
            scrollTo(Math.round(gFromX + (gToX - gFromX) * e), Math.round(gFromY + (gToY - gFromY) * e));
            if (e >= 1) gliding = false; else postInvalidateOnAnimation();
        }
        if (scroller.computeScrollOffset()) {
            int x = scroller.getCurrX(), y = scroller.getCurrY();
            int cx = Math.max(minX(), Math.min(maxX(), x)), cy = Math.max(minY(), Math.min(maxY(), y));
            if (cy != y && (flags & STIFF) == 0 && flung) { (y < cy ? top : bottom).onAbsorb((int) scroller.getCurrVelocity()); scroller.abortAnimation(); }
            if (cx != x && (flags & STIFF) == 0 && flung) { (x < cx ? left : right).onAbsorb((int) scroller.getCurrVelocity()); scroller.abortAnimation(); }
            scrollTo(cx, cy);
            if (!scroller.isFinished()) postInvalidateOnAnimation();
        }
    }

    // ---- Stops: pages, or every `snap` pixels from where `align` says

    private float[] stops(boolean across) {
        if (zooms) return new float[] {0, 0};
        float all = across ? getWidth() : getHeight();
        if ((flags & PAGING) != 0) return new float[] {all, 0};
        float lead = align == 1 ? (all - snap) / 2 : align == 2 ? all - snap : 0;
        return new float[] {snap, lead};
    }
    private float stopAt(float p, float step, float lead, boolean across) {
        float k = (p + lead) / step, end = across ? maxX() : maxY();
        if (p <= (across ? minX() : minY()) + 0.5f) return (float) Math.floor(k + 0.01f);
        if (p >= end - 0.5f) return (float) Math.ceil(k - 0.01f);
        return Math.round(k);
    }
    /** Where a fling that would end at `to` rests: the nearest stop, and with one stop at a time no further than one. */
    private float rest(float to, float began, boolean across) {
        float[] s = stops(across);
        if (s[0] <= 0) return to;
        float p = across ? mirrored(to) : to, b = across ? mirrored(began) : began;
        float k = stopAt(p, s[0], s[1], across);
        if ((flags & (ONE_STOP | PAGING)) != 0) { float from = stopAt(b, s[0], s[1], across); k = Math.max(from - 1, Math.min(from + 1, k)); }
        float at = k * s[0] - s[1];
        if (across) at = mirrored(at);
        return Math.max(across ? minX() : minY(), Math.min(across ? maxX() : maxY(), at));
    }

    // ---- A finger

    private boolean pulls() { return asks != null || (flags & REFRESH) != 0; }
    private boolean pullable() { return pulls() && getScrollY() <= minY() + 1; }
    /** The way a finger that went dx, dy goes, or 0 while it is not clear. */
    private int way(float dx, float dy) {
        if (Math.hypot(dx, dy) < slop) return 0;
        boolean across = Math.abs(dx) > Math.abs(dy);
        if ((flags & LOCKED) != 0) return 0;
        if (VeinGesture.claims(across)) return 0;
        if (across && wide()) return tall() ? 3 : 1;
        if (!across && (tall() || pullable() || ((flags & STIFF) == 0 && !wide()))) return wide() ? 3 : 2;
        return 0;
    }
    /** A scroll view inside, under where the finger went down, can go the way it goes, or be pulled to refresh: that
     *  one takes the drag, and gives what it has no room for to this one. */
    private boolean inner(float dx, float dy) {
        boolean across = Math.abs(dx) > Math.abs(dy), below = false;
        for (View v : VeinGesture.path(downWX, downWY)) {
            if (v == this) { below = true; continue; }
            VeinGestureScroll s = below ? of(v) : null;
            if (s == null || (s.flags & LOCKED) != 0) continue;
            if (across ? s.canScrollHorizontally(dx < 0 ? 1 : -1) : s.canScrollVertically(dy < 0 ? 1 : -1) || dy > 0 && s.pullable()) return true;
        }
        return false;
    }
    private void begin(int w) {
        ways = w;
        dragging = true;
        beganX = getScrollX(); beganY = getScrollY();
        pulling = false;
        ViewParent p = getParent();
        if (p != null) p.requestDisallowInterceptTouchEvent(true);
        VeinGesture.taken();
        Swipe.close(true);
        if (dismiss == 1) dismissKeyboard();
    }
    @Override public boolean onInterceptTouchEvent(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN) {
            downX = lastX = e.getX(); downY = lastY = e.getY();
            int[] at = new int[2];
            getLocationInWindow(at);
            downWX = at[0] + downX; downWY = at[1] + downY;
            dragging = swiping = pinching = lifting = liftNow = false;
            if (speed != null) speed.recycle();
            speed = VelocityTracker.obtain();
            speed.addMovement(e);
            boolean moving = gliding || !scroller.isFinished();
            stopAll();
            if (pullBack != null && pullBack.isRunning() && !spinning) pullBack.cancel();
            if (lifts) postLift();
            // A press that stops a scroll presses nothing.
            if (moving && (flags & LOCKED) == 0) { begin(3); return true; }
            return false;
        }
        if (speed != null) speed.addMovement(e);
        if (a == MotionEvent.ACTION_POINTER_DOWN && zooms && (zFlags & Z_USER) != 0 && e.getPointerCount() == 2) { pinch(e, true); return true; }
        if (a == MotionEvent.ACTION_MOVE) {
            if (liftNow || dragging || swiping || pinching) return true;
            float dx = e.getX() - downX, dy = e.getY() - downY;
            if (Math.hypot(dx, dy) > slop) unpostLift();
            if (Math.abs(dx) > slop && Math.abs(dx) > 1.5f * Math.abs(dy) && Swipe.row(this, downX, downY) != null && !VeinGesture.claims(true)) {
                swiping = true;
                ViewParent p = getParent();
                if (p != null) p.requestDisallowInterceptTouchEvent(true);
                VeinGesture.taken();
                Swipe.begin(this, Swipe.row(this, downX, downY));
                lastX = e.getX();
                return true;
            }
            int w = way(dx, dy);
            if (w != 0 && inner(dx, dy)) w = 0;
            if (w != 0) { begin(w); lastX = e.getX(); lastY = e.getY(); return true; }
            return false;
        }
        if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
            unpostLift();
            // Lifted and let go without moving: it goes back where it was.
            if (lifting) { lifting = false; liftNow = false; stopEdge(); Lift.end(this, false); return true; }
        }
        return liftNow;
    }
    @Override public boolean onTouchEvent(MotionEvent e) {
        int a = e.getActionMasked();
        if (speed == null) speed = VelocityTracker.obtain();
        if (a != MotionEvent.ACTION_DOWN || !dragging) speed.addMovement(e);
        switch (a) {
            case MotionEvent.ACTION_DOWN:
                downX = lastX = e.getX(); downY = lastY = e.getY();
                if (!dragging) { stopAll(); if (lifts) postLift(); }
                return (flags & LOCKED) == 0 || zooms;
            case MotionEvent.ACTION_POINTER_DOWN:
                if (zooms && (zFlags & Z_USER) != 0 && e.getPointerCount() == 2) pinch(e, true);
                return true;
            case MotionEvent.ACTION_MOVE: {
                float x = e.getX(), y = e.getY();
                if (pinching && e.getPointerCount() >= 2) { pinch(e, false); return true; }
                if (lifting) { Lift.move(this, x, y); edgeCheck(x, y); return true; }
                if (swiping) { Swipe.by(x - lastX); lastX = x; return true; }
                if (!dragging) {
                    float dx = x - downX, dy = y - downY;
                    if (Math.hypot(dx, dy) > slop) unpostLift();
                    int w = way(dx, dy);
                    if (w == 0) return true;
                    begin(w);
                    lastX = x; lastY = y;
                }
                drag(lastX - x, lastY - y, x, y);
                lastX = x; lastY = y;
                if (dismiss == 2) interactiveKeyboard(e);
                return true;
            }
            case MotionEvent.ACTION_POINTER_UP:
                if (pinching) { pinching = false; settleZoom(e); dragging = false; }
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL: {
                unpostLift();
                float vx = 0, vy = 0;
                if (a == MotionEvent.ACTION_UP && speed != null) { speed.computeCurrentVelocity(1000, maxFling); vx = speed.getXVelocity(); vy = speed.getYVelocity(); }
                if (lifting) { lifting = false; liftNow = false; stopEdge(); Lift.end(this, a == MotionEvent.ACTION_UP); }
                else if (swiping) { swiping = false; Swipe.end(a == MotionEvent.ACTION_UP ? vx : 0); }
                else if (pinching) { pinching = false; settleZoom(null); }
                else if (dragging) release(vx, vy);
                dragging = false;
                if (speed != null) { speed.recycle(); speed = null; }
                return true;
            }
        }
        return true;
    }

    /** The finger moved the content by dx, dy pixels: what this one has no room for goes to the edges, a pull, or the
     *  scroll view around that scrolls the same way. */
    private void drag(float dx, float dy, float fx, float fy) {
        int x = getScrollX(), y = getScrollY();
        if ((ways & 1) == 0) dx = 0;
        if ((ways & 2) == 0) dy = 0;
        // A stretched edge goes back first.
        if (Build.VERSION.SDK_INT >= 31) {
            if (dy > 0 && top.getDistance() > 0) dy -= unpull(top, dy, getHeight(), fx / Math.max(1, getWidth()));
            if (dy < 0 && bottom.getDistance() > 0) dy += unpull(bottom, -dy, getHeight(), 1 - fx / Math.max(1, getWidth()));
            if (dx > 0 && left.getDistance() > 0) dx -= unpull(left, dx, getWidth(), 1 - fy / Math.max(1, getHeight()));
            if (dx < 0 && right.getDistance() > 0) dx += unpull(right, -dx, getWidth(), fy / Math.max(1, getHeight()));
        }
        if (pull > 0 && dy > 0) { float back = Math.min(pull, dy); pull -= back; dy -= back; invalidate(); }
        float ny = y + dy, nx = x + dx;
        if (ny < minY()) {
            float over = minY() - ny;
            if (pulls()) { pull += over * 0.5f; invalidate(); }
            else if (!handOff(0, -over)) edge(top, over, getHeight(), fx / Math.max(1, getWidth()));
            ny = minY();
        } else if (ny > maxY()) {
            float over = ny - maxY();
            if (!handOff(0, over)) edge(bottom, over, getHeight(), 1 - fx / Math.max(1, getWidth()));
            ny = maxY();
        }
        if (nx < minX()) {
            float over = minX() - nx;
            if (!handOff(-over, 0)) edge(left, over, getWidth(), 1 - fy / Math.max(1, getHeight()));
            nx = minX();
        } else if (nx > maxX()) {
            float over = nx - maxX();
            if (!handOff(over, 0)) edge(right, over, getWidth(), fy / Math.max(1, getHeight()));
            nx = maxX();
        }
        scrollTo(Math.round(nx), Math.round(ny));
    }
    private void edge(EdgeEffect e, float over, float size, float at) {
        if ((flags & STIFF) != 0 || size <= 0) return;
        if (Build.VERSION.SDK_INT >= 31) e.onPullDistance(over / size, at); else e.onPull(over / size, at);
        postInvalidateOnAnimation();
    }
    private float unpull(EdgeEffect e, float by, float size, float at) {
        if (size <= 0 || Build.VERSION.SDK_INT < 31) return 0;
        float took = -e.onPullDistance(-by / size, at) * size;
        postInvalidateOnAnimation();
        return Math.min(by, took);
    }
    /** A drag past this view's edge moves the scroll view around it that scrolls that way, as far as it goes. */
    private boolean handOff(float dx, float dy) {
        for (ViewParent p = getParent(); p instanceof View; p = p.getParent()) {
            if (!(p instanceof VeinGestureScroll)) continue;
            VeinGestureScroll o = (VeinGestureScroll) p;
            if ((o.flags & LOCKED) != 0) continue;
            if (dy != 0 && !o.tall()) continue;
            if (dx != 0 && !o.wide()) continue;
            int x = Math.max(o.minX(), Math.min(o.maxX(), Math.round(o.getScrollX() + dx))), y = Math.max(o.minY(), Math.min(o.maxY(), Math.round(o.getScrollY() + dy)));
            if (x == o.getScrollX() && y == o.getScrollY()) return false;
            o.scrollTo(x, y);
            return true;
        }
        return false;
    }
    private void release(float vx, float vy) {
        top.onRelease(); bottom.onRelease(); left.onRelease(); right.onRelease();
        if (pull > 0) { letPull(); }
        float fx = (ways & 1) != 0 ? -vx : 0, fy = (ways & 2) != 0 ? -vy : 0;
        boolean stops = (flags & PAGING) != 0 || snap > 0;
        if (stops && !zooms) {
            float tx = getScrollX(), ty = getScrollY();
            if ((ways & 1) != 0) tx = rest(natural(getScrollX(), fx, minX(), maxX()), beganX, true);
            if ((ways & 2) != 0) ty = rest(natural(getScrollY(), fy, minY(), maxY()), beganY, false);
            glide(tx, ty, 0.3f * Math.max(0.01f, VeinMotion.scale() > 0 ? VeinMotion.scale() : 1), true);
            return;
        }
        if (Math.abs(fx) < minFling) fx = 0;
        if (Math.abs(fy) < minFling) fy = 0;
        if (fx == 0 && fy == 0) return;
        friction();
        flung = true;
        scroller.fling(getScrollX(), getScrollY(), Math.round(fx), Math.round(fy), minX(), maxX(), minY(), maxY());
        postInvalidateOnAnimation();
    }
    /** Where a fling of this speed would end. */
    private float natural(int from, float v, int lo, int hi) {
        if (Math.abs(v) < minFling) return from;
        friction();
        scroller.fling(from, 0, Math.round(v), 0, Integer.MIN_VALUE / 2, Integer.MAX_VALUE / 2, 0, 0);
        int to = scroller.getFinalX();
        scroller.abortAnimation();
        return to;
    }
    /** The deceleration the app asked for: the share of its speed it keeps each millisecond, as on iOS. */
    private void friction() {
        float keep = rate > 0 ? Math.min(0.9999f, rate) : snap > 0 ? 0.99f : 0.998f;
        float f = ViewConfiguration.getScrollFriction() * (float) (Math.log(keep) / Math.log(0.998));
        scroller.setFriction(Math.max(0.001f, Math.min(1f, f)));
    }

    // ---- Zoom

    private void pinch(MotionEvent e, boolean first) {
        float s = (float) Math.hypot(e.getX(1) - e.getX(0), e.getY(1) - e.getY(0));
        float fx = (e.getX(0) + e.getX(1)) / 2, fy = (e.getY(0) + e.getY(1)) / 2;
        if (first) {
            pinching = true;
            dragging = false;
            span0 = Math.max(1, s);
            zoom0 = zoom;
            lastX = fx; lastY = fy;
            ViewParent p = getParent();
            if (p != null) p.requestDisallowInterceptTouchEvent(true);
            VeinGesture.taken();
            return;
        }
        float to = zoom0 * s / span0;
        if ((zFlags & Z_BOUNCES) != 0) to = resisted(to);
        else to = Math.max(zLow, Math.min(zHigh, to));
        // The two fingers move what is between them, too.
        scrollBy(Math.round(lastX - fx), Math.round(lastY - fy));
        lastX = fx; lastY = fy;
        setZoom(to, fx, fy);
    }
    private float resisted(float s) {
        if (s < zLow) return zLow * (float) Math.pow(s / zLow, 0.35);
        if (s > zHigh) return zHigh * (float) Math.pow(s / zHigh, 0.35);
        return s;
    }
    /** The scale is `to` with the point fx, fy of the view where it stays. */
    private void setZoom(float to, float fx, float fy) {
        float cx = (getScrollX() + fx - content.getTranslationX()) / zoom, cy = (getScrollY() + fy - content.getTranslationY()) / zoom;
        zoom = to;
        content.setScaleX(to);
        content.setScaleY(to);
        seat();
        int x = Math.round(cx * to + content.getTranslationX() - fx), y = Math.round(cy * to + content.getTranslationY() - fy);
        super.scrollTo(Math.max(minX(), Math.min(maxX(), x)), Math.max(minY(), Math.min(maxY(), y)));
        tell();
    }
    private void settleZoom(MotionEvent e) {
        float to = Math.max(zLow, Math.min(zHigh, zoom));
        if (to != zoom) zoomTo(to, getWidth() / 2f, getHeight() / 2f, true);
    }
    private ValueAnimator zooming;
    void zoomTo(float to, float fx, float fy, boolean animated) {
        if (!zooms) return;
        float goal = Math.max(zLow, Math.min(zHigh, to));
        if (zooming != null) zooming.cancel();
        if (!animated || VeinMotion.scale() == 0 || !isAttachedToWindow()) { setZoom(goal, fx, fy); return; }
        float from = zoom;
        ValueAnimator a = ValueAnimator.ofFloat(0, 1);
        a.setDuration(300);
        a.addUpdateListener(x -> setZoom(from + (goal - from) * (float) x.getAnimatedValue(), fx, fy));
        zooming = a;
        a.start();
    }
    /** Zooms to `to` with the content's point cx, cy (unscaled pixels) in the middle. */
    private void zoomAround(float to, float cx, float cy, boolean animated) {
        float goal = Math.max(zLow, Math.min(zHigh, to));
        if (zooming != null) zooming.cancel();
        float from = zoom, sx = getScrollX(), sy = getScrollY();
        Runnable at = null;
        if (!animated || VeinMotion.scale() == 0) { put(goal, cx, cy); return; }
        float startCx = (sx + getWidth() / 2f - content.getTranslationX()) / from, startCy = (sy + getHeight() / 2f - content.getTranslationY()) / from;
        ValueAnimator a = ValueAnimator.ofFloat(0, 1);
        a.setDuration(300);
        a.addUpdateListener(x -> { float t = (float) x.getAnimatedValue(); put(from + (goal - from) * t, startCx + (cx - startCx) * t, startCy + (cy - startCy) * t); });
        zooming = a;
        a.start();
    }
    private void put(float z, float cx, float cy) {
        zoom = z;
        content.setScaleX(z); content.setScaleY(z);
        seat();
        int x = Math.round(cx * z + content.getTranslationX() - getWidth() / 2f), y = Math.round(cy * z + content.getTranslationY() - getHeight() / 2f);
        super.scrollTo(Math.max(minX(), Math.min(maxX(), x)), Math.max(minY(), Math.min(maxY(), y)));
        tell();
    }

    // ---- Pulling to refresh, with a spinner as Material has it

    private float restAt() { return 64 * dp(); }
    private void letPull() {
        boolean fires = pull >= restAt() && !spinning;
        if (fires) {
            performHapticFeedback(HapticFeedbackConstants.CONTEXT_CLICK);
            if (asks != null) {
                asks.run();
                // An app that did not become busy is done.
                postDelayed(() -> { if (asks != null && !asksBusy && (flags & REFRESHING) == 0) spin(false); }, 500);
            } else Vein.event(this, 16, ON_REFRESH, 0, null);
            spinning = true;
        }
        animatePull(spinning ? restAt() : 0);
    }
    /** Another part has it pulled to refresh: `told` when it was, null for no longer; `color` of the ring, 0 for its own. */
    void refresh(Runnable told, boolean busy, int color) {
        asks = told; asksBusy = told != null && busy; asksColor = color;
        if (asksBusy) spin(true);
        else if (spinning && (flags & REFRESHING) == 0) spin(false);
        invalidate();
    }
    private void spin(boolean on) {
        if (on == spinning && (on ? pull >= restAt() - 1 : pull <= 0)) return;
        spinning = on;
        animatePull(on ? restAt() : 0);
    }
    private void animatePull(float to) {
        if (pullBack != null) pullBack.cancel();
        float from = pull;
        if (from == to) { invalidate(); return; }
        ValueAnimator a = ValueAnimator.ofFloat(from, to);
        a.setDuration(200);
        a.addUpdateListener(x -> { pull = (float) x.getAnimatedValue(); invalidate(); });
        pullBack = a;
        a.start();
    }
    private void drawSpinner(Canvas c) {
        if (pull <= 0 && !spinning) return;
        float d = dp(), r = 20 * d;
        float y = Math.min(pull, restAt() * 1.6f) - r * 1.1f + inT;
        float cx = getWidth() / 2f;
        float share = Math.min(1, pull / restAt());
        boolean dark = VeinMotion.dark();
        ink.setStyle(Paint.Style.FILL);
        ink.setColor(dark ? 0xFF2B2930 : 0xFFF7F2FA);
        ink.setShadowLayer(3 * d, 0, d, 0x40000000);
        c.drawCircle(cx, y, r * Math.max(0.2f, share), ink);
        ink.clearShadowLayer();
        ink.setStyle(Paint.Style.STROKE);
        ink.setStrokeWidth(3 * d);
        ink.setStrokeCap(Paint.Cap.ROUND);
        ink.setColor(asksColor != 0 ? asksColor : dark ? 0xFFD0BCFF : 0xFF6750A4);
        float a = 9 * d;
        RectF o = new RectF(cx - a, y - a, cx + a, y + a);
        if (spinning) {
            long t = System.currentTimeMillis();
            float turn = (t % 1332) / 1332f * 360, sweep = 30 + 240 * (float) Math.abs(Math.sin(t / 700.0));
            c.drawArc(o, turn, sweep, false, ink);
            postInvalidateOnAnimation();
        } else c.drawArc(o, -90, 300 * share, false, ink);
    }

    // ---- Drawing: the edges' stretch, the spinner and the bars that show where it is

    @Override public void draw(Canvas c) {
        super.draw(c);
        int w = getWidth(), h = getHeight(), x = getScrollX(), y = getScrollY();
        boolean more = false;
        if (!top.isFinished()) { int s = c.save(); c.translate(x, Math.min(y, minY())); top.setSize(w, h); more |= top.draw(c); c.restoreToCount(s); }
        if (!bottom.isFinished()) { int s = c.save(); c.translate(x - w, Math.max(y, maxY()) + h); c.rotate(180, w, 0); bottom.setSize(w, h); more |= bottom.draw(c); c.restoreToCount(s); }
        if (!left.isFinished()) { int s = c.save(); c.rotate(270); c.translate(-h - y, Math.min(x, minX())); left.setSize(h, w); more |= left.draw(c); c.restoreToCount(s); }
        if (!right.isFinished()) { int s = c.save(); c.rotate(90); c.translate(y, -(Math.max(x, maxX()) + w)); right.setSize(h, w); more |= right.draw(c); c.restoreToCount(s); }
        if (more) postInvalidateOnAnimation();
    }
    // A view draws its foreground, here its border, where it has scrolled to; it belongs at its edges, as its fill does.
    @Override public void onDrawForeground(Canvas c) {
        int s = c.save();
        c.translate(getScrollX(), getScrollY());
        super.onDrawForeground(c);
        c.restoreToCount(s);
    }
    @Override protected void dispatchDraw(Canvas c) {
        // Its parents let children draw past their edges, and a ViewGroup without padding clips nothing itself: what
        // scrolled out would show over what is beside it.
        int s = c.save();
        c.clipRect(getScrollX(), getScrollY(), getScrollX() + getWidth(), getScrollY() + getHeight());
        super.dispatchDraw(c);
        c.translate(getScrollX(), getScrollY());
        drawSpinner(c);
        drawBars(c);
        c.restoreToCount(s);
    }
    private void drawBars(Canvas c) {
        if ((flags & BARE) != 0 || shown == 0) return;
        long since = System.currentTimeMillis() - shown;
        boolean moving = dragging || gliding || !scroller.isFinished();
        if (moving) since = 0;
        if (since > 1500) return;
        float alpha = since < 1000 ? 1 : 1 - (since - 1000) / 500f;
        float d = dp(), t = 3 * d, m = 2 * d;
        ink.setStyle(Paint.Style.FILL);
        ink.setColor(((int) (alpha * 0x66) << 24) | (VeinMotion.dark() ? 0xFFFFFF : 0x000000));
        if (tall()) {
            float h = getHeight(), all = contentH() + inT + inB, len = Math.max(24 * d, h * h / all), at = (getScrollY() - minY()) / Math.max(1, (float) (maxY() - minY())) * (h - len - 2 * m);
            float bx = rtl ? m : getWidth() - m - t;
            c.drawRoundRect(new RectF(bx, m + at, bx + t, m + at + len), t, t, ink);
        }
        if (wide()) {
            float w = getWidth(), all = contentW() + inL + inR, len = Math.max(24 * d, w * w / all), at = (getScrollX() - minX()) / Math.max(1, (float) (maxX() - minX())) * (w - len - 2 * m);
            c.drawRoundRect(new RectF(m + at, getHeight() - m - t, m + at + len, getHeight() - m), t, t, ink);
        }
        postInvalidateDelayed(since < 1000 ? 1000 - since : 16);
    }

    // ---- The wheel of a mouse or a touchpad, and the keys that scroll

    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_SCROLL && (flags & LOCKED) == 0) {
            float step = 64 * dp();
            float dy = -e.getAxisValue(MotionEvent.AXIS_VSCROLL) * step, dx = e.getAxisValue(MotionEvent.AXIS_HSCROLL) * step;
            if ((e.getMetaState() & KeyEvent.META_SHIFT_ON) != 0 && dx == 0) { dx = dy; dy = 0; }
            int x = Math.max(minX(), Math.min(maxX(), Math.round(getScrollX() + (wide() ? dx : 0)))), y = Math.max(minY(), Math.min(maxY(), Math.round(getScrollY() + (tall() ? dy : 0))));
            if (x != getScrollX() || y != getScrollY()) { stopAll(); scrollTo(x, y); return true; }
        }
        return super.onGenericMotionEvent(e);
    }
    /** Page up and down, Home and End, and the arrows when no field has the keys: the scroll view around the focus, or
     *  the largest one shown. */
    static boolean key(KeyEvent e, View focused) {
        int k = e.getKeyCode();
        if (focused instanceof EditText) return false;
        boolean page = k == KeyEvent.KEYCODE_PAGE_UP || k == KeyEvent.KEYCODE_PAGE_DOWN, ends = k == KeyEvent.KEYCODE_MOVE_HOME || k == KeyEvent.KEYCODE_MOVE_END;
        boolean arrows = k == KeyEvent.KEYCODE_DPAD_UP || k == KeyEvent.KEYCODE_DPAD_DOWN;
        if (!page && !ends && !arrows && k != KeyEvent.KEYCODE_SPACE) return false;
        VeinGestureScroll s = null;
        if (focused != null) for (ViewParent p = focused.getParent(); p instanceof View && s == null; p = p.getParent()) if (p instanceof VeinGestureScroll && ((VeinGestureScroll) p).tall()) s = (VeinGestureScroll) p;
        if (s == null) s = largest();
        if (s == null || (s.flags & LOCKED) != 0) return false;
        if (arrows && focused != null && focused != s) return false; // the arrows move the focus
        float h = s.getHeight(), y = s.getScrollY();
        boolean back = k == KeyEvent.KEYCODE_PAGE_UP || k == KeyEvent.KEYCODE_DPAD_UP || (k == KeyEvent.KEYCODE_SPACE && e.isShiftPressed());
        float to = ends ? (k == KeyEvent.KEYCODE_MOVE_HOME ? s.minY() : s.maxY()) : arrows ? y + (back ? -40 : 40) * dp() : y + (back ? -0.9f : 0.9f) * h;
        s.go(s.getScrollX(), to, true);
        if (ends) Vein.event(s, 16, ON_KEY_END, k == KeyEvent.KEYCODE_MOVE_END ? 1 : 0, null);
        return true;
    }
    private static VeinGestureScroll largest() {
        if (Vein.activity == null) return null;
        VeinGestureScroll[] best = {null};
        float[] most = {0};
        find(Vein.activity.getWindow().getDecorView(), best, most);
        return best[0];
    }
    private static void find(View v, VeinGestureScroll[] best, float[] most) {
        if (v.getVisibility() != VISIBLE) return;
        if (v instanceof VeinGestureScroll && ((VeinGestureScroll) v).tall()) { float a = v.getWidth() * (float) v.getHeight(); if (a > most[0]) { most[0] = a; best[0] = (VeinGestureScroll) v; } }
        if (v instanceof ViewGroup) { ViewGroup g = (ViewGroup) v; for (int i = 0; i < g.getChildCount(); i++) find(g.getChildAt(i), best, most); }
    }
    /** What gets the focus by the keyboard comes into sight. */
    @Override public void requestChildFocus(View child, View focused) {
        super.requestChildFocus(child, focused);
        if (focused == null || isInTouchMode()) return;
        android.graphics.Rect r = new android.graphics.Rect();
        focused.getDrawingRect(r);
        offsetDescendantRectToMyCoords(focused, r);
        int y = getScrollY(), x = getScrollX();
        if (r.top < y + inT) y = r.top - inT; else if (r.bottom > y + getHeight() - inB) y = r.bottom - getHeight() + inB;
        if (r.left < x + inL) x = r.left - inL; else if (r.right > x + getWidth() - inR) x = r.right - getWidth() + inR;
        if (x != getScrollX() || y != getScrollY()) go(x, y, true);
    }

    // ---- The keyboard on the screen

    private void dismissKeyboard() {
        View f = VeinGesture.focused();
        if (!(f instanceof EditText) || !VeinGesture.within(f, this)) return;
        InputMethodManager m = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (m != null) m.hideSoftInputFromWindow(f.getWindowToken(), 0);
    }
    /** A finger that drags down into the keyboard takes it away. */
    private void interactiveKeyboard(MotionEvent e) {
        if (Build.VERSION.SDK_INT < 30 || e.getY() <= lastY) return;
        WindowInsets in = getRootWindowInsets();
        if (in == null || !in.isVisible(WindowInsets.Type.ime())) return;
        int[] at = new int[2];
        getLocationInWindow(at);
        View root = getRootView();
        int ime = root.getHeight() - in.getInsets(WindowInsets.Type.ime()).bottom;
        if (at[1] + e.getY() >= ime) dismissKeyboard();
    }
    /**
     * The keyboard came or grew to `keyTop` pixels from the window's top: the view with the focus comes into sight above
     * it, by the scroll views around it, as on Apple. The safe area, which the page leaves room for, grew already; this
     * runs after the layout that follows. All of the view when it fits, else a field's caret, or the top of another.
     */
    static void aboveKeyboard(int keyTop) {
        View f = VeinGesture.focused();
        if (f == null || f.getWindowToken() == null) return;
        android.graphics.Rect r = new android.graphics.Rect();
        f.getDrawingRect(r);
        if (f instanceof EditText && r.height() > keyTop / 3) f.getFocusedRect(r);
        int[] at = new int[2];
        f.getLocationInWindow(at);
        r.offset(at[0] - f.getScrollX(), at[1] - f.getScrollY());
        int margin = Math.round(8 * dp());
        for (ViewParent p = f.getParent(); p instanceof View; p = p.getParent()) {
            if (!(p instanceof VeinGestureScroll)) continue;
            VeinGestureScroll s = (VeinGestureScroll) p;
            if (!s.tall()) continue;
            int[] sat = new int[2];
            s.getLocationInWindow(sat);
            int top = sat[1] + s.inT, bottom = Math.min(sat[1] + s.getHeight() - s.inB, keyTop) - margin;
            if (bottom <= top) continue;
            int by = r.height() > bottom - top ? r.top - top : r.bottom > bottom ? r.bottom - bottom : 0;
            if (by <= 0) return;
            int y = Math.min(s.maxY(), s.getScrollY() + by);
            if (y <= s.getScrollY()) continue;
            r.offset(0, -(y - s.getScrollY()));
            s.go(s.getScrollX(), y, true);
            if (r.bottom <= bottom) return;
        }
    }
    /** When the phone turns or the room above the keyboard changes, what is typed in stays in sight. */
    private void keepTyping() {
        View f = VeinGesture.focused();
        if (!(f instanceof EditText) || !VeinGesture.within(f, this)) return;
        post(() -> {
            android.graphics.Rect r = new android.graphics.Rect();
            f.getDrawingRect(r);
            if (!VeinGesture.within(f, this)) return;
            offsetDescendantRectToMyCoords(f, r);
            if (r.bottom > getScrollY() + getHeight() - inB) go(getScrollX(), r.bottom - getHeight() + inB, false);
        });
    }

    // ---- Headers that stick (facet 211)

    private final ArrayList<View> stickies = new ArrayList<>();
    private final WeakHashMap<View, Boolean> across = new WeakHashMap<>();
    private ViewTreeObserver.OnPreDrawListener pinning;
    static void sticky(View row, boolean on, boolean side) {
        if (row == null) return;
        VeinGestureScroll s = null;
        for (ViewParent p = row.getParent(); p instanceof View; p = p.getParent()) if (p instanceof VeinGestureScroll) { s = (VeinGestureScroll) p; break; }
        if (s == null) { if (on) row.post(() -> sticky(row, true, side)); return; }
        if (!on) {
            s.stickies.remove(row);
            VeinMotion.State st = VeinMotion.state(row);
            st.shiftX = 0; st.shiftY = 0;
            VeinMotion.place(row, st);
            row.setTranslationZ(0);
        } else if (!s.stickies.contains(row)) s.stickies.add(row);
        s.across.put(row, side);
        if (!s.stickies.isEmpty() && s.pinning == null) {
            VeinGestureScroll me = s;
            s.pinning = () -> { me.pin(); return true; };
            if (s.isAttachedToWindow()) s.getViewTreeObserver().addOnPreDrawListener(s.pinning);
        } else if (s.stickies.isEmpty() && s.pinning != null) {
            if (s.isAttachedToWindow()) s.getViewTreeObserver().removeOnPreDrawListener(s.pinning);
            s.pinning = null;
        }
        s.pin();
    }
    // The window's observer is shared: one left on it after the list went would keep the list and all in it.
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); if (pinning != null) getViewTreeObserver().addOnPreDrawListener(pinning); }
    @Override protected void onDetachedFromWindow() { if (pinning != null) getViewTreeObserver().removeOnPreDrawListener(pinning); super.onDetachedFromWindow(); }
    /** Each header sticks to the start of what shows, between its own place and the next header's. */
    private void pin() {
        if (stickies.isEmpty()) return;
        ArrayList<View> all = new ArrayList<>();
        for (View v : stickies) if (v.getParent() == content && v.getVisibility() == VISIBLE) all.add(v);
        Collections.sort(all, (a, b) -> Float.compare(natural(a), natural(b)));
        float z = z();
        for (int i = 0; i < all.size(); i++) {
            View v = all.get(i);
            boolean sideways = Boolean.TRUE.equals(across.get(v));
            float topNow = sideways ? (getScrollX() + inL - content.getTranslationX()) / z : (getScrollY() + inT - content.getTranslationY()) / z;
            float own = natural(v), size = sideways ? v.getWidth() : v.getHeight();
            float next = i + 1 < all.size() ? natural(all.get(i + 1)) : Float.MAX_VALUE;
            float at = Math.max(own, Math.min(topNow, next - size));
            VeinMotion.State st = VeinMotion.state(v);
            float shift = at - own;
            if (sideways ? st.shiftX != shift : st.shiftY != shift) {
                if (sideways) st.shiftX = shift; else st.shiftY = shift;
                VeinMotion.place(v, st);
            }
            v.setTranslationZ(shift != 0 ? 0.01f : 0);
        }
    }
    private float natural(View v) { return Boolean.TRUE.equals(across.get(v)) ? v.getLeft() : v.getTop(); }

    // ---- The rows of a list's content

    /** The row under a point of the view, in the content: one of its boxes. */
    View rowAt(float x, float y) {
        float cx = (x + getScrollX() - content.getTranslationX()) / z(), cy = (y + getScrollY() - content.getTranslationY()) / z();
        for (int i = content.getChildCount() - 1; i >= 0; i--) {
            View v = content.getChildAt(i);
            if (v.getVisibility() != VISIBLE || !(v instanceof VeinBox) || ((VeinBox) v).slot == 0 || Swipe.isPanel(v)) continue;
            float l = v.getLeft() + v.getTranslationX(), t = v.getTop() + v.getTranslationY();
            if (cx >= l && cx < l + v.getWidth() && cy >= t && cy < t + v.getHeight()) return v;
        }
        return null;
    }

    // ---- Lifting a row to another place (facet 210)

    private void postLift() {
        unpostLift();
        lift = () -> {
            lift = null;
            if (dragging || swiping || pinching) return;
            View row = rowAt(downX, downY);
            if (row == null || stickies.contains(row) || !Lift.begin(this, row, downX, downY)) return;
            lifting = true;
            liftNow = true;
            performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
            ViewParent p = getParent();
            if (p != null) p.requestDisallowInterceptTouchEvent(true);
            VeinGesture.taken();
        };
        postDelayed(lift, 400);
    }
    private void unpostLift() { if (lift != null) { removeCallbacks(lift); lift = null; } }

    /** The row that is lifted, where that began, and where the rows were. */
    private static final class Lift {
        static VeinGestureScroll in;
        static View row;
        static float x0, y0;
        static final WeakHashMap<View, float[]> homes = new WeakHashMap<>();
        static final WeakHashMap<View, ValueAnimator> moving = new WeakHashMap<>();

        static boolean begin(VeinGestureScroll s, View r, float x, float y) {
            Swipe.close(false);
            in = s; row = r; x0 = x; y0 = y;
            homes.clear();
            for (int i = 0; i < s.content.getChildCount(); i++) {
                View v = s.content.getChildAt(i);
                if (v instanceof VeinBox && ((VeinBox) v).slot != 0) homes.put(v, new float[] {v.getLeft(), v.getTop(), v.getWidth(), v.getHeight()});
            }
            r.setTranslationZ(8 * dp());
            return true;
        }
        static void move(VeinGestureScroll s, float x, float y) {
            if (row == null || s != in) return;
            boolean side = s.side;
            float[] h = homes.get(row);
            if (h == null) return;
            float d = (side ? x - x0 : y - y0) / s.z();
            float size = side ? h[2] : h[3];
            float from = (side ? h[0] : h[1]) + size / 2, to = from + d;
            shift(row, side, d, false);
            for (View v : homes.keySet()) {
                if (v == null || v == row || s.stickies.contains(v)) continue;
                float[] o = homes.get(v);
                float mid = (side ? o[0] : o[1]) + (side ? o[2] : o[3]) / 2;
                float by = d > 0 && mid > from && mid < to ? -size : d < 0 && mid < from && mid > to ? size : 0;
                shift(v, side, by, true);
            }
        }
        static void shift(View v, boolean side, float by, boolean animated) {
            VeinMotion.State st = VeinMotion.state(v);
            float now = side ? st.shiftX : st.shiftY;
            if (now == by) return;
            ValueAnimator was = moving.remove(v);
            if (was != null) was.cancel();
            if (!animated || VeinMotion.scale() == 0) { if (side) st.shiftX = by; else st.shiftY = by; VeinMotion.place(v, st); return; }
            ValueAnimator a = ValueAnimator.ofFloat(now, by);
            a.setDuration(200);
            a.addUpdateListener(x -> { float f = (float) x.getAnimatedValue(); if (side) st.shiftX = f; else st.shiftY = f; VeinMotion.place(v, st); });
            moving.put(v, a);
            a.start();
        }
        /** Let go: dropped, Blood hears where its middle is (x, y), and every row goes back to where Blood has it. */
        static void end(VeinGestureScroll s, boolean drop) {
            View r = row;
            row = null;
            if (r == null) return;
            float[] h = homes.get(r);
            VeinMotion.State rs = VeinMotion.state(r);
            float x = (h == null ? r.getLeft() : h[0]) + rs.shiftX + r.getWidth() / 2f, y = (h == null ? r.getTop() : h[1]) + rs.shiftY + r.getHeight() / 2f;
            for (ValueAnimator a : moving.values()) if (a != null) a.cancel();
            moving.clear();
            for (View v : homes.keySet()) { if (v == null) continue; VeinMotion.State st = VeinMotion.state(v); st.shiftX = 0; st.shiftY = 0; VeinMotion.place(v, st); }
            homes.clear();
            r.setTranslationZ(0);
            if (!drop) return;
            if (s.rtl) x = Math.max(s.cw, s.getWidth()) - x;
            float d = dp();
            ByteBuffer b = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN);
            b.putFloat(x / d).putFloat(y / d);
            Vein.event(r, 16, ON_MOVE, 0, b.array());
        }
    }
    /** Near an edge the list scrolls on by itself, and the row with it. */
    private float edgeBy;
    private boolean edging;
    private float liftX, liftY;
    private final Choreographer.FrameCallback edgeTick = new Choreographer.FrameCallback() {
        @Override public void doFrame(long nanos) {
            if (!edging || !lifting) { edging = false; return; }
            int x = getScrollX(), y = getScrollY();
            int to = side ? Math.max(minX(), Math.min(maxX(), Math.round(x + edgeBy))) : Math.max(minY(), Math.min(maxY(), Math.round(y + edgeBy)));
            int d = to - (side ? x : y);
            if (d != 0) {
                if (side) scrollTo(to, y); else scrollTo(x, to);
                if (side) Lift.x0 -= d; else Lift.y0 -= d;
                Lift.move(VeinGestureScroll.this, liftX, liftY);
            }
            Choreographer.getInstance().postFrameCallback(this);
        }
    };
    private void edgeCheck(float x, float y) {
        liftX = x; liftY = y;
        float p = side ? x : y, all = side ? getWidth() : getHeight(), m = 40 * dp();
        edgeBy = p < m ? -6 * dp() : p > all - m ? 6 * dp() : 0;
        if (edgeBy == 0) { stopEdge(); return; }
        if (edging) return;
        edging = true;
        Choreographer.getInstance().postFrameCallback(edgeTick);
    }
    private void stopEdge() { edging = false; Choreographer.getInstance().removeFrameCallback(edgeTick); }

    // ---- Swipe actions (facet 212)

    /** The actions of a row: how many at its start and at its end, and each as its button shows it. */
    /** `ticket`: the row's node's (`Vein.ticket`). */
    private static final class Acts { long ticket; int lead, trail; ArrayList<Act> all = new ArrayList<>(); }
    private static final class Act { boolean full; int colorL, colorD; String title, symbol; }
    private static final WeakHashMap<View, Acts> acts = new WeakHashMap<>();
    static final float ACTION_W = 74;

    // ---- For TalkBack and Switch Access (A8): a row's swipe actions and moving a row, as actions of the row

    private static final String[] NO_TITLES = new String[0];
    /** The titles of the swipe actions of `v`, the row that has them; none for another view. */
    static String[] swipeTitles(View v) {
        Acts a = v == null ? null : acts.get(v);
        if (a == null) return NO_TITLES;
        String[] out = new String[a.all.size()];
        for (int i = 0; i < out.length; i++) out[i] = a.all.get(i).title;
        return out;
    }
    /** Does the row's swipe action `i`, as its button would. */
    static boolean swipe(View v, int i) {
        Acts a = v == null ? null : acts.get(v);
        if (a == null || i < 0 || i >= a.all.size() || !Vein.live(a.ticket)) return false;
        if (Swipe.row != null && Swipe.acting(Swipe.row) == v) Swipe.close(true);
        Vein.later(a.ticket, 16, ON_SWIPE, i, null);
        return true;
    }
    /** The list that lifts its rows and has `v` as one, or null. */
    private static VeinGestureScroll lifting(View v) {
        if (!(v instanceof VeinBox) || ((VeinBox) v).slot == 0 || !(v.getParent() instanceof View)) return null;
        ViewParent p = v.getParent().getParent();
        VeinGestureScroll s = p instanceof VeinGestureScroll ? (VeinGestureScroll) p : null;
        return s != null && s.lifts && v.getParent() == s.content && !s.stickies.contains(v) ? s : null;
    }
    /** The rows of a list that lifts them, in their order. */
    private static ArrayList<View> rows(VeinGestureScroll s) {
        ArrayList<View> out = new ArrayList<>();
        for (int i = 0; i < s.content.getChildCount(); i++) {
            View k = s.content.getChildAt(i);
            if (k instanceof VeinBox && ((VeinBox) k).slot != 0 && k.getVisibility() == VISIBLE && !s.stickies.contains(k) && !Swipe.isPanel(k)) out.add(k);
        }
        out.sort((a, b) -> s.side ? Integer.compare(a.getLeft(), b.getLeft()) : Integer.compare(a.getTop(), b.getTop()));
        if (s.side && s.rtl) java.util.Collections.reverse(out);
        return out;
    }
    /** How row `v` can move: 1 back, 2 on, 4 when the list runs sideways; 0 when it cannot. */
    static int moves(View v) {
        VeinGestureScroll s = lifting(v);
        if (s == null) return 0;
        ArrayList<View> all = rows(s);
        int i = all.indexOf(v);
        if (i < 0) return 0;
        return (i > 0 ? 1 : 0) | (i < all.size() - 1 ? 2 : 0) | (s.side ? 4 : 0);
    }
    /** Moves row `v` one place back (-1) or on (1): Blood hears its middle just past the middle of the row it passes, as
     *  if it was lifted there. */
    static boolean move(View v, int by) {
        VeinGestureScroll s = lifting(v);
        if (s == null) return false;
        ArrayList<View> all = rows(s);
        int i = all.indexOf(v), j = i + by;
        if (i < 0 || j < 0 || j >= all.size()) return false;
        View o = all.get(j);
        float x = o.getLeft() + o.getWidth() / 2f, y = o.getTop() + o.getHeight() / 2f;
        if (s.side) x += (s.rtl ? -by : by); else y += by;
        if (s.rtl) x = Math.max(s.cw, s.getWidth()) - x;
        float d = dp();
        ByteBuffer b = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN);
        b.putFloat(x / d).putFloat(y / d);
        Vein.event(v, 16, ON_MOVE, 0, b.array());
        return true;
    }

    /** Facet 212: count, then for each whether it trails, its color light and dark, whether it is the full swipe's, and
     *  its title ("symbol|title" with a symbol). */
    static void actions(View v, int slot, byte[] bytes) {
        if (v == null) return;
        boolean open = Swipe.row != null && Swipe.acting(Swipe.row) == v;
        if (bytes == null || bytes.length < 4) { if (open) Swipe.close(false); acts.remove(v); return; }
        ByteBuffer b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        int n = b.getInt();
        Acts a = new Acts();
        a.ticket = Vein.ticket(slot);
        ArrayList<Act> lead = new ArrayList<>(), trail = new ArrayList<>();
        for (int i = 0; i < n && b.remaining() >= 20; i++) {
            Act x = new Act();
            boolean t = b.getInt() == 1;
            x.colorL = b.getInt(); x.colorD = b.getInt();
            x.full = b.getInt() != 0;
            int len = b.getInt();
            byte[] s = new byte[Math.max(0, Math.min(len, b.remaining()))];
            b.get(s);
            while (b.position() % 4 != 0 && b.remaining() > 0) b.get();
            String all = new String(s, StandardCharsets.UTF_8);
            int bar = all.indexOf('|');
            x.title = bar >= 0 ? all.substring(bar + 1) : all;
            x.symbol = bar >= 0 ? all.substring(0, bar) : null;
            (t ? trail : lead).add(x);
        }
        a.lead = lead.size(); a.trail = trail.size();
        a.all.addAll(lead); a.all.addAll(trail);
        if (open) Swipe.close(false);
        acts.put(v, a);
    }

    /** The one row that is open or being swiped: `tx` is how far it is moved from the side the list starts. */
    /** The row whose actions show closes at once: how far it moved aside is in pixels. */
    static void closeRow() { Swipe.close(false); }
    private static final class Swipe {
        static VeinGestureScroll in;
        static View row;
        static VeinBox panel;
        static float tx;
        static boolean busy, flips;
        static ValueAnimator going;

        /** The view that has the actions of a row: they go on what is described in it, which fills it. */
        static View acting(View r) {
            View v = r;
            while (v != null) {
                if (acts.containsKey(v)) return v;
                ViewGroup g = Vein.inside(v);
                v = g != null && g != Vein.root && g.getChildCount() == 1 ? g.getChildAt(0) : null;
            }
            return null;
        }
        static boolean isPanel(View v) { return v == panel && v != null; }
        static View row(VeinGestureScroll s, float x, float y) {
            View r = s.rowAt(x, y);
            return r != null && acting(r) != null ? r : null;
        }
        static Acts actsOf(View r) { View a = acting(r); return a == null ? null : acts.get(a); }
        static void begin(VeinGestureScroll s, View r) {
            if (going != null) { going.cancel(); going = null; }
            if (row != r) {
                close(true);
                in = s; row = r; tx = 0;
                flips = s.rtl;
                Acts a = actsOf(r);
                panel = new VeinBox(s.getContext(), 0);
                panel.setClipChildren(true);
                if (a != null) for (int i = 0; i < a.all.size(); i++) panel.addView(button(s.getContext(), a.all.get(i), i));
                s.content.addView(panel, Math.max(0, s.content.indexOfChild(r)));
                VeinBox.place(panel, r.getLeft(), r.getTop(), r.getRight(), r.getBottom());
            }
            busy = true;
        }
        static TextView button(Context c, Act a, int i) {
            TextView b = new TextView(c);
            b.setText(a.title);
            b.setTextColor(0xFFFFFFFF);
            b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
            b.setGravity(Gravity.CENTER);
            b.setSingleLine(true);
            b.setEllipsize(TextUtils.TruncateAt.END);
            int pad = Math.round(8 * dp());
            b.setPadding(pad, 0, pad, 0);
            b.setBackgroundColor(VeinMotion.pick(a.colorL, a.colorD));
            b.setTag(i);
            b.setOnClickListener(v -> used(i));
            android.graphics.drawable.Drawable d = VeinImageSymbol.drawable(a.symbol, 0xFFFFFFFF);
            if (d != null) {
                d.setBounds(0, 0, Math.round(24 * dp()), Math.round(24 * dp()));
                b.setCompoundDrawables(null, d, null, null);
                b.setGravity(Gravity.CENTER_HORIZONTAL | Gravity.TOP);
                b.setContentDescription(a.title);
            }
            return b;
        }
        /** A symbol over its title in the middle of a row, or alone in one too low for both. */
        static void sit(TextView b, Act a, float h) {
            if (b.getCompoundDrawables()[1] == null) return;
            boolean both = !a.title.isEmpty() && h >= 56 * dp();
            if (!b.getText().toString().equals(both ? a.title : "")) b.setText(both ? a.title : "");
            int top = Math.max(0, Math.round((h - 24 * dp() - (both ? b.getLineHeight() : 0)) / 2));
            if (b.getPaddingTop() != top) b.setPadding(b.getPaddingLeft(), top, b.getPaddingRight(), 0);
        }
        static void used(int i) {
            Acts a = row == null ? null : actsOf(row);
            if (a != null) Vein.later(a.ticket, 16, ON_SWIPE, i, null);
            close(true);
        }
        static void shift(View r, float by) {
            if (r == null) return;
            VeinMotion.State st = VeinMotion.state(r);
            st.shiftX = by;
            VeinMotion.place(r, st);
        }
        /** The actions under the row, as wide as it is moved off its place. */
        static void lay() {
            Acts a = row == null ? null : actsOf(row);
            if (a == null || panel == null) return;
            VeinBox.place(panel, row.getLeft(), row.getTop(), row.getRight(), row.getBottom());
            int n = tx > 0 ? a.lead : a.trail;
            float each = n > 0 ? Math.abs(tx) / n : 0, w = row.getWidth(), h = row.getHeight();
            for (int k = 0; k < panel.getChildCount(); k++) {
                View b = panel.getChildAt(k);
                int i = (int) b.getTag();
                boolean lead = i < a.lead;
                boolean hidden = lead != (tx > 0) || tx == 0;
                b.setVisibility(hidden ? INVISIBLE : VISIBLE);
                if (hidden) continue;
                int j = lead ? i : i - a.lead;
                float x = lead != flips ? j * each : w - (j + 1) * each;
                if (b instanceof TextView) sit((TextView) b, a.all.get(i), h);
                VeinBox.place(b, Math.round(x), 0, Math.round(x + each), Math.round(h));
            }
        }
        static void by(float dx) {
            Acts a = row == null ? null : actsOf(row);
            if (a == null) return;
            float t = tx + (flips ? -dx : dx), w = row.getWidth();
            if (a.lead == 0) t = Math.min(t, 0);
            if (a.trail == 0) t = Math.max(t, 0);
            int n = t > 0 ? a.lead : a.trail;
            boolean full = n > 0 && a.all.get(t > 0 ? 0 : a.lead).full;
            float room = n * ACTION_W * dp(), past = Math.abs(t) - room;
            if (past > 0 && !full) t = Math.signum(t) * (room + past * 0.3f);
            tx = Math.max(-w, Math.min(w, t));
            shift(row, flips ? -tx : tx);
            lay();
        }
        /** The finger is lifted: the edge's action when swiped far enough, open on its actions, or closed. */
        static void end(float velocity) {
            busy = false;
            Acts a = row == null ? null : actsOf(row);
            if (a == null) return;
            float out = flips ? -1 : 1, fast = velocity * out / dp(), w = row.getWidth();
            int n = tx > 0 ? a.lead : a.trail, edge = tx > 0 ? 0 : a.lead;
            boolean full = n > 0 && a.all.get(edge).full;
            if (full && Math.abs(tx) > w * 0.55f) {
                long ticket = a.ticket;
                animate(tx > 0 ? w : -w, () -> { Vein.later(ticket, 16, ON_SWIPE, edge, null); close(false); });
                return;
            }
            boolean open = n > 0 && (Math.abs(tx) > n * ACTION_W * dp() * 0.5f || (Math.abs(fast) > 400 && (fast > 0) == (tx > 0)));
            if (!open) { close(true); return; }
            animate((tx > 0 ? 1 : -1) * n * ACTION_W * dp(), null);
        }
        static void animate(float to, Runnable then) {
            if (going != null) going.cancel();
            View r = row;
            if (VeinMotion.scale() == 0 || r == null) { tx = to; shift(r, flips ? -to : to); lay(); if (then != null) then.run(); return; }
            ValueAnimator a = ValueAnimator.ofFloat(tx, to);
            a.setDuration(250);
            a.addUpdateListener(x -> { if (row != r) return; tx = (float) x.getAnimatedValue(); shift(r, flips ? -tx : tx); lay(); });
            a.addListener(new android.animation.AnimatorListenerAdapter() {
                boolean cancelled;
                @Override public void onAnimationCancel(android.animation.Animator x) { cancelled = true; }
                @Override public void onAnimationEnd(android.animation.Animator x) { if (!cancelled && then != null) then.run(); }
            });
            going = a;
            a.start();
        }
        static void close(boolean animated) {
            View r = row;
            VeinBox p = panel;
            if (r == null && p == null) return;
            row = null; panel = null; busy = false;
            if (going != null) { going.cancel(); going = null; }
            float from = tx;
            tx = 0;
            Runnable gone = () -> { if (p != null && p.getParent() instanceof ViewGroup) ((ViewGroup) p.getParent()).removeView(p); };
            if (!animated || VeinMotion.scale() == 0 || r == null) { shift(r, 0); gone.run(); return; }
            ValueAnimator a = ValueAnimator.ofFloat(flips ? -from : from, 0);
            a.setDuration(250);
            a.addUpdateListener(x -> shift(r, (float) x.getAnimatedValue()));
            a.addListener(new android.animation.AnimatorListenerAdapter() { @Override public void onAnimationEnd(android.animation.Animator x) { gone.run(); } });
            a.start();
        }
        /** A scroll elsewhere closes the row that is open. */
        static void scrolled(VeinGestureScroll s) { if (!busy && row != null) close(true); }
    }
    /** A press on `v` closes the actions that are open, unless it is on one of them. True when it does nothing else:
     *  it is in the same list. */
    static boolean pressed(View v) {
        if (Swipe.row == null || Swipe.busy || v == null) return false;
        if (Swipe.panel != null && VeinGesture.within(v, Swipe.panel)) return false;
        View list = (View) Swipe.row.getParent();
        boolean same = list != null && VeinGesture.within(v, list);
        Swipe.close(true);
        return same;
    }
    static boolean pressedAt(View under) { return pressed(under); }
}
