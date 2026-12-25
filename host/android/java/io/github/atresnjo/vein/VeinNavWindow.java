package io.github.atresnjo.vein;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.widget.Toolbar;

/**
 * Another window (`View.window`): Android shows the app in one window, so it is a full screen page over everything,
 * with its title and a button that closes it in a top app bar, as on an iPhone. Closing asks the app; the room under
 * the bar is told to it.
 */
final class VeinNavWindow extends ViewGroup implements Vein.Holder, VeinNavLayer.Leaves {
    final int slot;
    final VeinBox content;
    private Toolbar bar;
    private String title = "";
    private int cw, ch, toldW = -1, toldH = -1;
    private float enter, toldD, barD;
    private boolean entered, leaving, wasDark;

    private VeinNavWindow(Context c, int slot) {
        super(c);
        this.slot = slot;
        content = new VeinBox(c, slot);
        addView(content);
        makeBar();
        setWillNotDraw(false);
    }
    static VeinNavWindow make(int slot) {
        VeinNavWindow w = new VeinNavWindow(Vein.context, slot);
        VeinNavLayer l = VeinNavLayer.sheets();
        if (l != null) l.addView(w);
        return w;
    }
    private void makeBar() {
        if (bar != null) removeView(bar);
        wasDark = VeinNav.dark(); barD = Vein.density;
        bar = new Toolbar(VeinNav.themed());
        bar.setPopupTheme(VeinNav.popupTheme());
        bar.setTitle(title);
        bar.setTitleTextColor(VeinNav.onSurface());
        bar.setNavigationIcon(VeinNavIcons.make(VeinNavIcons.CLOSE, VeinNav.onSurfaceVariant()));
        bar.setNavigationContentDescription("Close");
        bar.setNavigationOnClickListener(v -> askClose());
        addView(bar);
    }
    @Override public ViewGroup inside() { return content; }
    @Override public void frame(int l, int t, int r, int b) { cw = r - l; ch = b - t; lay(); }

    /** Facet 17's title; the window's size and what the user may do with it are the Mac's and iPad's. */
    void set(String title, int flags) {
        this.title = title == null ? "" : title;
        bar.setTitle(this.title);
    }
    void askClose() { if (!leaving) VeinNav.emit(this, VeinNav.ON_WINDOW, 1, null); }

    @Override protected void onConfigurationChanged(android.content.res.Configuration c) {
        super.onConfigurationChanged(c);
        if (VeinNav.dark() != wasDark || Vein.density != barD) { makeBar(); lay(); invalidate(); }
    }
    @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { lay(); }
    private void lay() {
        int W = getWidth(), H = getHeight();
        if (W <= 0) return;
        int[] s = VeinNav.windowSafe();
        int top = s[1] + VeinNav.dp(64);
        VeinNav.place(bar, s[0], s[1], W - s[2], top);
        VeinNav.place(content, s[0], top, s[0] + cw, top + ch);
        int roomW = W - s[0] - s[2], roomH = Math.max(0, H - top - s[3]);
        float d = Vein.density;
        if (roomW != toldW || roomH != toldH || d != toldD) {
            toldW = roomW; toldH = roomH; toldD = d;
            VeinNav.emitLater(this, VeinNav.ON_WINDOW, 0, VeinNav.floats(roomW / d, roomH / d));
        }
        if (!entered) {
            entered = true;
            if (VeinNav.calm()) enter = 1;
            else {
                ValueAnimator a = ValueAnimator.ofFloat(0, 1);
                a.setDuration(350);
                a.setInterpolator(VeinNav.EMPHASIZED);
                a.addUpdateListener(x -> { enter = (float) x.getAnimatedValue(); apply(); });
                a.start();
            }
        }
        apply();
    }
    private void apply() {
        setTranslationY((1 - enter) * getHeight() * 0.08f);
        setAlpha(enter);
        if (getParent() == null && VeinNavLayer.sheets != null) VeinNavLayer.sheets.invalidate();
    }
    @Override protected void onDraw(Canvas c) { c.drawColor(VeinNav.surface()); }
    @Override public boolean dispatchTouchEvent(MotionEvent e) { if (!leaving) super.dispatchTouchEvent(e); return true; }
    @Override public boolean leave(Runnable done) {
        leaving = true;
        VeinAccess.modal();
        if (VeinNav.calm() || !entered) return false;
        ValueAnimator a = ValueAnimator.ofFloat(enter, 0);
        a.setDuration(220);
        a.setInterpolator(VeinNav.ACCELERATE);
        a.addUpdateListener(x -> { enter = (float) x.getAnimatedValue(); apply(); });
        a.addListener(new android.animation.AnimatorListenerAdapter() { @Override public void onAnimationEnd(android.animation.Animator x) { done.run(); } });
        a.start();
        return true;
    }
    boolean open() { return !leaving && getParent() != null; }
}
