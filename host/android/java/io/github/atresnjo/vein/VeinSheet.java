package io.github.atresnjo.vein;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * A sheet (`View.sheet`, vein/sheet.blood): Material's bottom sheet, which rests at the heights the app gives and follows
 * the finger between them, with its drag handle, its corners and the scrim behind it. Swiping it down, a press on the
 * scrim and the back gesture close it, or ask the app when it blocks. It covers the whole screen when asked, and on a
 * large screen stands in the middle as a form. The room inside is told to the app; the keyboard makes it smaller.
 */
final class VeinSheet extends ViewGroup implements Vein.Holder, VeinNavLayer.Leaves, VeinGesture.Covers {
    static final int GRABBER = 1, BLOCK = 2, COVER = 4, FORM = 8, EXPANDS = 16;
    static final int FIT = 0, MEDIUM = 1, LARGE = 2, HEIGHT = 3, FRACTION = 4;

    final int slot;
    final Panel panel;
    final VeinBox content;
    private boolean own;
    private int count = 1;
    private int[] kinds = {FIT};
    private float[] values = {0};
    private int wantAt = -1, selected, undimmed = -1, flags = GRABBER | EXPANDS;
    private float radius;
    /** The content's size as Blood laid it out, in pixels. */
    private int cw, ch;
    /** How far it came in, 0 to 1; how high the panel shows now, with what is under the navigation bar. */
    private float enter, cur = -1, dim = 1;
    private boolean entered, closed, going;
    /** What the layer waits for while the sheet goes on its way out after the user closed it. */
    private Runnable left;
    private ValueAnimator moving, coming;
    private int toldW = -1, toldH = -1;
    private float toldD;
    private final Paint scrim = new Paint();

    private VeinSheet(Context c, int slot) {
        super(c);
        this.slot = slot;
        content = new VeinBox(c, slot);
        panel = new Panel(c);
        panel.addView(content);
        addView(panel);
        setWillNotDraw(false);
        setClipChildren(false);
    }
    static VeinSheet make(int slot) {
        VeinSheet s = new VeinSheet(Vein.context, slot);
        VeinNavLayer l = VeinNavLayer.sheets();
        if (l != null) l.addView(s);
        return s;
    }

    @Override public ViewGroup inside() { return content; }
    @Override public void frame(int l, int t, int r, int b) {
        cw = r - l; ch = b - t;
        if (getWidth() > 0) { lay(); requestLayout(); }
    }

    /** Facet 150, or null without one: detent count, each detent's kind and value, at, undimmed, radius, flags. */
    void set(byte[] facet) {
        own = facet != null;
        if (facet == null) { count = 1; kinds = new int[] {FIT}; values = new float[] {0}; flags = GRABBER | EXPANDS; undimmed = -1; radius = 0; lay(); return; }
        ByteBuffer r = ByteBuffer.wrap(facet).order(ByteOrder.LITTLE_ENDIAN);
        int n = r.remaining() >= 4 ? Math.min(4, r.getInt()) : 0;
        if (n <= 0) { count = 1; kinds = new int[] {FIT}; values = new float[] {0}; }
        else {
            count = n; kinds = new int[n]; values = new float[n];
            for (int i = 0; i < n && r.remaining() >= 8; i++) { kinds[i] = r.getInt(); values[i] = r.getFloat(); }
        }
        int at = r.remaining() >= 4 ? r.getInt() : 0;
        undimmed = r.remaining() >= 4 ? r.getInt() : -1;
        radius = r.remaining() >= 4 ? r.getFloat() : 0;
        flags = r.remaining() >= 4 ? r.getInt() : GRABBER;
        if (at != wantAt) {
            wantAt = at;
            if (at >= 0 && at < count && at != selected) { selected = at; if (entered) go(height(selected)); }
        }
        if (selected >= count) selected = count - 1;
        lay();
        requestLayout();
    }
    private boolean cover() { return (flags & COVER) != 0; }
    private boolean form() { return (flags & FORM) != 0 && getWidth() >= VeinNav.dp(600) && !cover(); }

    // ---- Where it is

    private int[] safe = new int[4];
    private int panelW, panelX, full, roomX;
    /** The panel's height at detent `k`, with what is under the navigation bar or the keyboard. */
    float height(int k) {
        int H = getHeight();
        if (cover()) return H;
        int kind = k < count ? kinds[k] : FIT;
        float v = k < count ? values[k] : 0, h;
        switch (kind) {
            case MEDIUM: h = H * 0.5f; break;
            case LARGE: h = full; break;
            case HEIGHT: h = v * Vein.density + safe[3]; break;
            case FRACTION: h = full * v; break;
            default: h = ch + safe[3];
        }
        return Math.max(0, Math.min(full, h));
    }
    private void lay() {
        int W = getWidth(), H = getHeight();
        if (W <= 0 || H <= 0) return;
        safe = VeinNav.windowSafe();
        boolean cover = cover(), form = form();
        // Blood lays a sheet without the facet out as wide as the window: only one that hears its room is narrower.
        panelW = cover ? W : form ? Math.min(W - VeinNav.dp(48), VeinNav.dp(560)) : own ? Math.min(W, VeinNav.dp(640)) : W;
        panelX = (W - panelW) / 2;
        full = cover ? H : form ? H - safe[1] - safe[3] - VeinNav.dp(48) : H - safe[1] - VeinNav.dp(12);
        boolean edge = panelW == W;
        roomX = edge ? safe[0] : 0;
        int roomW = edge ? W - safe[0] - safe[2] : panelW;
        int roomH = cover ? H - safe[1] - safe[3] : full - safe[3];
        float d = Vein.density;
        if (own && (roomW != toldW || roomH != toldH || d != toldD) && roomW > 0) {
            toldW = roomW; toldH = roomH; toldD = d;
            VeinNav.emitLater(this, VeinNav.ON_SHEET_SIZE, 0, VeinNav.floats(roomW / d, roomH / d));
        }
        int panelH = form ? Math.round(Math.min(full, height(selected))) : full;
        int top = form ? (H - panelH) / 2 : H - full;
        VeinNav.place(panel, panelX, top, panelX + panelW, top + panelH);
        int cy = cover ? safe[1] : 0;
        VeinNav.place(content, roomX, cy, roomX + cw, cy + ch);
        if (!entered && !closed && (ch > 0 || kinds[0] != FIT)) appear();
        if (moving == null && entered) cur = height(selected);
        apply();
    }
    @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { lay(); }

    private void apply() {
        if (cur < 0) cur = height(selected);
        float shownH = form() ? panel.getHeight() : cur;
        float hidden = form() ? 0 : full - cur;
        float away = (1 - enter) * (form() ? VeinNav.dp(48) : shownH + VeinNav.dp(24));
        panel.setTranslationY(hidden + away);
        if (form()) panel.setAlpha(enter);
        float was = dim;
        dim = undimmed >= 0 && selected <= undimmed && !cover() ? 0 : 1;
        if (was != dim) VeinAccess.modal();
        invalidate();
    }
    @Override protected void onDraw(Canvas c) {
        if (dim * enter <= 0) return;
        scrim.setColor(VeinNav.SCRIM);
        scrim.setAlpha(Math.round(0x52 * dim * enter));
        c.drawRect(0, 0, getWidth(), getHeight(), scrim);
    }

    // ---- Coming, moving, going

    private void appear() {
        entered = true;
        cur = height(selected);
        if (VeinNav.calm()) { enter = 1; apply(); return; }
        coming = ValueAnimator.ofFloat(0, 1);
        coming.setDuration(cover() ? 350 : 400);
        coming.setInterpolator(VeinNav.EMPHASIZED);
        coming.addUpdateListener(a -> { enter = (float) a.getAnimatedValue(); apply(); });
        coming.start();
    }
    /** To the height `to`, from where it is. */
    private void go(float to) {
        if (moving != null) moving.cancel();
        ValueAnimator a = ValueAnimator.ofFloat(cur, to);
        a.setDuration(300);
        a.setInterpolator(VeinNav.EMPHASIZED);
        a.addUpdateListener(x -> { cur = (float) x.getAnimatedValue(); apply(); });
        a.addListener(new AnimatorListenerAdapter() { @Override public void onAnimationEnd(Animator x) { if (moving == a) moving = null; } });
        moving = a;
        a.start();
    }
    private void out(Runnable then) {
        if (coming != null) coming.cancel();
        if (moving != null) { moving.cancel(); moving = null; }
        if (VeinNav.calm() || getWindowToken() == null) { enter = 0; apply(); if (then != null) then.run(); return; }
        ValueAnimator a = ValueAnimator.ofFloat(enter, 0);
        a.setDuration(220);
        a.setInterpolator(VeinNav.ACCELERATE);
        a.addUpdateListener(x -> { enter = (float) x.getAnimatedValue(); apply(); if (getParent() == null && VeinNavLayer.sheets != null) VeinNavLayer.sheets.invalidate(); });
        a.addListener(new AnimatorListenerAdapter() { @Override public void onAnimationEnd(Animator x) { if (then != null) then.run(); } });
        a.start();
    }
    /** The user closes it: it goes, and the app hears so and stops describing it. */
    void dismiss() {
        if (closed) return;
        closed = true;
        View f = findFocus();
        if (f != null) f.clearFocus();
        going = true;
        out(() -> {
            going = false;
            setVisibility(GONE);
            Runnable l = left;
            left = null;
            if (l != null) l.run();
        });
        VeinNav.tell(VeinNav.EV_CLOSE, this);
        VeinNavBack.update();
    }
    private void ask(int why) { VeinNav.emit(this, VeinNav.ON_SHEET_ASK, why, null); }
    /** Swiped, pressed beside, or the back gesture: it closes, or asks when it blocks. */
    void tryClose(int why) {
        if (closed) return;
        if ((flags & BLOCK) != 0) { ask(why); go(height(selected)); return; }
        dismiss();
    }
    boolean open() { return !closed && getParent() != null; }
    /** Open and dimming what is behind: TalkBack stays in it (A8's `VeinAccess.modal`). */
    boolean modal() { return open() && dim > 0; }
    @Override public boolean leave(Runnable done) {
        if (going) { left = done; return true; }
        if (closed || !entered) return false;
        closed = true;
        VeinAccess.modal();
        out(done);
        return true;
    }

    // ---- The back gesture's preview

    void preview(float p) { panel.setScaleX(1 - 0.05f * p); panel.setScaleY(1 - 0.05f * p); }
    void previewCancel() { panel.animate().scaleX(1).scaleY(1).setDuration(200).start(); }

    // ---- Touches

    private boolean outsideDown;
    private boolean inPanel(float x, float y) {
        float top = panel.getTop() + panel.getTranslationY();
        return x >= panel.getLeft() && x < panel.getRight() && y >= top && y < top + panel.getHeight();
    }
    @Override public boolean covers(float x, float y) { return !closed && (dim > 0 || inPanel(x, y)); }
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (closed) return false;
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN) outsideDown = !inPanel(e.getX(), e.getY());
        if (!outsideDown) return super.dispatchTouchEvent(e);
        if (dim <= 0) return false; // what is behind an undimmed sheet takes touches
        if (a == MotionEvent.ACTION_UP && !inPanel(e.getX(), e.getY())) tryClose(VeinNav.GONE_OUTSIDE);
        return true;
    }

    /** The sheet itself: its color and corners, the drag handle, and the finger that moves it. */
    final class Panel extends ViewGroup {
        private final Paint ground = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF box = new RectF();
        private float y0, x0, from;
        private boolean dragging;
        private VelocityTracker speed;
        private final int slop;

        Panel(Context c) {
            super(c);
            setWillNotDraw(false);
            slop = ViewConfiguration.get(c).getScaledTouchSlop();
            setOutlineProvider(new ViewOutlineProvider() {
                @Override public void getOutline(View v, Outline o) {
                    float r = corner();
                    if (form()) o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), r);
                    else o.setRoundRect(0, 0, v.getWidth(), v.getHeight() + Math.round(r), r);
                }
            });
            setClipToOutline(true);
        }
        float corner() { return cover() ? 0 : radius > 0 ? radius * Vein.density : VeinNav.dp(28); }
        @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
        @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {}
        @Override protected void onDraw(Canvas c) {
            int color = VeinNav.surfaceLow();
            Drawable bg = content.getBackground();
            if (bg instanceof GradientDrawable && ((GradientDrawable) bg).getColor() != null) {
                int own = ((GradientDrawable) bg).getColor().getDefaultColor();
                if ((own >>> 24) == 255) color = own;
            }
            ground.setColor(color);
            c.drawRect(0, 0, getWidth(), getHeight(), ground);
        }
        @Override protected void dispatchDraw(Canvas c) {
            super.dispatchDraw(c);
            if ((flags & GRABBER) == 0 || cover() || count < 1) return;
            float w = VeinNav.dp(32), h = VeinNav.dp(4), y = VeinNav.dp(10);
            box.set(getWidth() / 2f - w / 2, y, getWidth() / 2f + w / 2, y + h);
            ground.setColor((VeinNav.onSurfaceVariant() & 0x00FFFFFF) | 0x66000000);
            c.drawRoundRect(box, h / 2, h / 2, ground);
        }

        private boolean movable() { return !cover() && !form(); }
        /** Whether what is under the finger can still scroll up, which it does before the sheet moves. */
        private boolean scrollsUp(ViewGroup g, float x, float y) {
            for (int i = g.getChildCount() - 1; i >= 0; i--) {
                View k = g.getChildAt(i);
                if (k.getVisibility() != VISIBLE) continue;
                float kx = x - k.getLeft() + g.getScrollX() - k.getTranslationX(), ky = y - k.getTop() + g.getScrollY() - k.getTranslationY();
                if (kx < 0 || ky < 0 || kx >= k.getWidth() || ky >= k.getHeight()) continue;
                if (k.canScrollVertically(-1)) return true;
                if (k instanceof ViewGroup && scrollsUp((ViewGroup) k, kx, ky)) return true;
            }
            return false;
        }
        @Override public boolean onInterceptTouchEvent(MotionEvent e) {
            if (!movable()) return false;
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    y0 = e.getRawY(); x0 = e.getRawX(); dragging = false;
                    if (speed != null) speed.recycle();
                    speed = VelocityTracker.obtain();
                    speed.addMovement(e);
                    return false;
                case MotionEvent.ACTION_MOVE: {
                    if (speed != null) speed.addMovement(e);
                    float dy = e.getRawY() - y0, dx = e.getRawX() - x0;
                    if (Math.abs(dy) < slop || Math.abs(dy) < Math.abs(dx) || VeinGesture.claims(false)) return false;
                    boolean down = dy > 0;
                    boolean grows = !down && (flags & EXPANDS) != 0 && selected < count - 1;
                    if ((down && !scrollsUp(this, e.getX(), e.getY())) || grows) start(e);
                    return dragging;
                }
            }
            return false;
        }
        private void start(MotionEvent e) {
            dragging = true;
            from = cur;
            y0 = e.getRawY();
            if (moving != null) { moving.cancel(); moving = null; }
            getParent().requestDisallowInterceptTouchEvent(true);
            VeinGesture.taken();
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            if (!movable()) return true;
            if (speed == null) speed = VelocityTracker.obtain();
            speed.addMovement(e);
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: y0 = e.getRawY(); x0 = e.getRawX(); return true;
                case MotionEvent.ACTION_MOVE: {
                    if (!dragging) {
                        if (Math.abs(e.getRawY() - y0) < slop) return true;
                        start(e);
                    }
                    float h = from - (e.getRawY() - y0);
                    // Past the top it gives way by a quarter.
                    if (h > full) h = full + (h - full) / 4;
                    cur = Math.max(0, h);
                    apply();
                    return true;
                }
                case MotionEvent.ACTION_UP: case MotionEvent.ACTION_CANCEL: {
                    if (!dragging) return true;
                    dragging = false;
                    speed.computeCurrentVelocity(1000);
                    release(speed.getYVelocity());
                    return true;
                }
            }
            return true;
        }
        /** Let go: to the nearest height the throw reaches, or away below the smallest. */
        private void release(float vy) {
            float aim = cur - vy * 0.12f, least = height(0);
            if (aim < least * 0.5f || (vy > VeinNav.dp(1800) && cur < least)) { tryClose(VeinNav.GONE_SWIPE); return; }
            int best = 0;
            for (int k = 1; k < count; k++) if (Math.abs(height(k) - aim) < Math.abs(height(best) - aim)) best = k;
            if (best != selected) {
                selected = best;
                if (own) VeinNav.emit(this, VeinNav.ON_SHEET_DETENT, best, null);
            }
            go(height(selected));
        }
    }
}
