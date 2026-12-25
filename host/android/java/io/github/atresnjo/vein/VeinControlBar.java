package io.github.atresnjo.vein;

import android.content.Context;
import android.os.Build;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import java.util.ArrayList;

/**
 * `keyboard_bar`: what the app shows on top of the keyboard while a field of its container is typed in. The node's own
 * view takes no part in the picture; its children are in `box`, which stands over the app and its sheets, on the
 * keyboard, or at the bottom of the screen when the keys are real ones. Of several bars the nearest one around the field
 * is shown. While it is, the safe area and the keyboard's height are higher by it.
 */
public final class VeinControlBar extends VeinBox implements Vein.Holder, VeinControlLook, ViewTreeObserver.OnPreDrawListener {
    private static final ArrayList<VeinControlBar> ALL = new ArrayList<>();
    private final VeinBox box;
    private int light, dark;
    /** The fill the app gave it, or 0. */
    private int own;

    private VeinControlBar(Context c, int slot) {
        super(c, slot);
        // A press beside what is in the bar is not for the page behind it.
        box = new VeinBox(c, 0) {
            @Override public boolean onTouchEvent(android.view.MotionEvent e) { return true; }
            @Override void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) {
                own = bg;
                super.paint(bg != 0 ? bg : VeinControl.pick(light, dark), hover, border, borderPx, radiusPx, flags);
            }
        };
        VeinControl.looks(this);
    }
    public static View make(int mode, int slot) { return new VeinControlBar(Vein.context, slot); }
    /** The bar's own fill in both looks. */
    public void set(int light, int dark) { this.light = light; this.dark = dark; look(); }
    @Override public ViewGroup inside() { return box; }
    @Override public void frame(int l, int t, int r, int b) { VeinBox.place(this, l, t, r, b); }
    @Override public void look() { if (own == 0) box.paint(0, 0, 0, 0, 0, 0); }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        ALL.add(this);
        getViewTreeObserver().addOnPreDrawListener(this);
    }
    @Override protected void onDetachedFromWindow() {
        getViewTreeObserver().removeOnPreDrawListener(this);
        ALL.remove(this);
        super.onDetachedFromWindow();
        // Not while Android goes through the views it detaches.
        Vein.main.post(() -> { if (!isAttachedToWindow()) hide(); arrange(); });
    }
    @Override public boolean onPreDraw() { if (!ALL.isEmpty() && ALL.get(0) == this) arrange(); return true; }

    private void hide() { if (box.getParent() instanceof ViewGroup) ((ViewGroup) box.getParent()).removeView(box); }
    /** Shows the bar that belongs to what is typed in now, where the keyboard ends. */
    private static void arrange() {
        VeinBox root = Vein.root;
        if (root == null || !(root.getParent() instanceof FrameLayout)) return;
        FrameLayout window = (FrameLayout) root.getParent();
        int bottom = ALL.isEmpty() ? -1 : bottom(root);
        View f = bottom < 0 ? null : window.findFocus();
        VeinControlBar now = f != null && f.onCheckIsTextEditor() ? near(f) : null;
        int high = now == null ? 0 : now.getHeight();
        for (VeinControlBar b : ALL) if (b != now) b.hide();
        if (now != null) {
            FrameLayout.LayoutParams p = now.box.getLayoutParams() instanceof FrameLayout.LayoutParams ? (FrameLayout.LayoutParams) now.box.getLayoutParams() : null;
            if (now.box.getParent() != window || p == null || p.height != high || p.bottomMargin != bottom) {
                p = new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, high, Gravity.BOTTOM);
                p.bottomMargin = bottom;
                if (now.box.getParent() == window) now.box.setLayoutParams(p);
                else {
                    now.hide();
                    // Over the sheets, under the overlays: those watch where every touch goes down.
                    int over = window.indexOfChild(VeinNavLayer.overlays());
                    window.addView(now.box, over < 0 ? window.getChildCount() : over, p);
                }
            }
        }
        if (Vein.above == high) return;
        Vein.above = high;
        // The app lays itself out for the new room, but not in the middle of a drawing.
        Vein.main.post(() -> { if (Vein.activity != null) Vein.activity.room(); VeinFieldKeys.measure(0); VeinNav.changed(); });
    }
    private static VeinControlBar near(View f) {
        for (ViewParent p = f.getParent(); p instanceof ViewGroup; p = p.getParent()) {
            for (VeinControlBar b : ALL) if (b.box == p) return b;
            for (VeinControlBar b : ALL) if (b.getParent() == p) return b;
        }
        return null;
    }
    /** How far over the bottom of the window the bar stands: on the keyboard, over the bars with real keys; -1 for nowhere. */
    private static int bottom(View root) {
        WindowInsets in = root.getRootWindowInsets();
        if (in == null) return -1;
        int keys, bars;
        if (Build.VERSION.SDK_INT >= 30) { keys = in.getInsets(WindowInsets.Type.ime()).bottom; bars = in.getInsets(WindowInsets.Type.systemBars()).bottom; }
        else { bars = in.getStableInsetBottom(); keys = in.getSystemWindowInsetBottom() > bars ? in.getSystemWindowInsetBottom() : 0; }
        if (keys > 0) return Math.max(keys, bars);
        android.content.res.Configuration c = root.getResources().getConfiguration();
        boolean real = c.keyboard == android.content.res.Configuration.KEYBOARD_QWERTY && c.hardKeyboardHidden == android.content.res.Configuration.HARDKEYBOARDHIDDEN_NO;
        return real ? bars : -1;
    }
}
