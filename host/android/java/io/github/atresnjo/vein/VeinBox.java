// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Outline;
import android.graphics.drawable.GradientDrawable;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;

/**
 * A box of Vein: its children are where the host's layout put them, in frames of pixels, and Android lays out
 * nothing. It is filled, edged and rounded by OP_PAINT, and hears presses when its flags ask for them.
 */
public class VeinBox extends ViewGroup {
    final int slot;
    private final GradientDrawable fill = new GradientDrawable(), edge = new GradientDrawable();
    private int bg, hover, flags;
    private float radius;
    private boolean clips, down, inside;
    private long lastUp;
    private float downX, downY;

    VeinBox(Context c, int slot) {
        super(c);
        this.slot = slot;
        setClipChildren(false);
        setClipToPadding(false);
        setWillNotDraw(true);
    }

    /** Where a child is in its parent, in pixels: what OP_FRAME says. */
    static final class Frame extends ViewGroup.LayoutParams {
        int l, t, r, b;
        Frame() { super(0, 0); }
    }

    /** Puts a view at once where it goes, without waiting for a layout pass. */
    static void place(View v, int l, int t, int r, int b) {
        Frame f = v.getLayoutParams() instanceof Frame ? (Frame) v.getLayoutParams() : new Frame();
        f.l = l; f.t = t; f.r = Math.max(l, r); f.b = Math.max(t, b);
        f.width = f.r - f.l; f.height = f.b - f.t;
        if (v.getLayoutParams() != f) v.setLayoutParams(f);
        v.measure(MeasureSpec.makeMeasureSpec(f.width, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(f.height, MeasureSpec.EXACTLY));
        v.layout(f.l, f.t, f.r, f.b);
    }

    @Override protected void onMeasure(int w, int h) {
        LayoutParams own = getLayoutParams();
        int mw = MeasureSpec.getMode(w) != MeasureSpec.EXACTLY && own != null && own.width >= 0 ? own.width : MeasureSpec.getSize(w);
        int mh = MeasureSpec.getMode(h) != MeasureSpec.EXACTLY && own != null && own.height >= 0 ? own.height : MeasureSpec.getSize(h);
        setMeasuredDimension(mw, mh);
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (!(k.getLayoutParams() instanceof Frame)) continue;
            Frame f = (Frame) k.getLayoutParams();
            k.measure(MeasureSpec.makeMeasureSpec(f.width, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(f.height, MeasureSpec.EXACTLY));
        }
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (k.getLayoutParams() instanceof Frame) { Frame f = (Frame) k.getLayoutParams(); k.layout(f.l, f.t, f.r, f.b); }
            else if (this == Vein.root) k.layout(0, 0, r - l, b - t);
        }
    }
    @Override protected LayoutParams generateDefaultLayoutParams() { return new Frame(); }
    @Override protected boolean checkLayoutParams(LayoutParams p) { return p instanceof Frame; }
    @Override public boolean shouldDelayChildPressedState() { return false; }
    @Override public boolean dispatchTouchEvent(MotionEvent e) { VeinGesture.dispatching(this, e); return super.dispatchTouchEvent(e); }
    /** A box that takes typed characters by itself brings up the keyboard on the screen: `VeinFieldKeys`. */
    @Override public boolean onCheckIsTextEditor() { return VeinFieldKeys.typing(this); }
    @Override public android.view.inputmethod.InputConnection onCreateInputConnection(android.view.inputmethod.EditorInfo info) { return VeinFieldKeys.connect(this, info); }

    /** Fill, hover color, border, corners and flags: colors are 0xAARRGGBB, 0 is clear. */
    void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) {
        this.bg = bg; this.hover = hover; this.flags = flags; this.radius = radiusPx;
        decorate(this, fill, edge, down && hover != 0 ? hover : bg, border, borderPx, radiusPx, flags);
        outline();
        setClickable((flags & (Vein.F_TAP | Vein.F_DOUBLE | Vein.F_PRESS)) != 0);
    }
    /** The fill under the children and the border above them, as on Apple; a shadow is VeinDrawDecor's to draw. */
    static void decorate(View v, GradientDrawable fill, GradientDrawable edge, int bg, int border, float borderPx, float radiusPx, int flags) {
        if ((flags & Vein.F_SHADOW) != 0) VeinDrawDecor.ensure(v);
        if (VeinDrawDecor.paint(v, bg, border, borderPx, radiusPx, flags)) return;
        fill.setColor(bg);
        fill.setCornerRadius(radiusPx);
        v.setBackground(bg != 0 || (flags & Vein.F_SHADOW) != 0 ? fill : null);
        if (border != 0 && borderPx > 0) {
            edge.setColor(0);
            edge.setStroke(Math.max(1, Math.round(borderPx)), border);
            edge.setCornerRadius(radiusPx);
            v.setForeground(edge);
        } else v.setForeground(null);
    }
    /** Facet 206. */
    void clip(boolean on) { clips = on; outline(); }
    /** What is in a box is cut at its rounded corners unless it casts a shadow, and at its edges when it clips. */
    private void outline() {
        if (VeinDrawDecor.outline(this, clips)) return;
        final float r = radius;
        boolean cut = clips || (r > 0 && (flags & Vein.F_SHADOW) == 0);
        setOutlineProvider(new ViewOutlineProvider() {
            @Override public void getOutline(View v, Outline o) { o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), r); }
        });
        setClipToOutline(cut);
    }

    /** Corners of their own and clips that are no outline, and shadows outside of it: VeinDrawDecor. */
    @Override protected void dispatchDraw(android.graphics.Canvas c) { if (!VeinDrawDecor.children(this, c)) super.dispatchDraw(c); }
    final void drawChildren(android.graphics.Canvas c) { super.dispatchDraw(c); }
    @Override public boolean hasOverlappingRendering() { return !VeinDrawDecor.shadowed(this) && super.hasOverlappingRendering(); }

    // ---- Presses: a tap counts on release inside, a double tap when two come soon enough.

    @Override public boolean onTouchEvent(MotionEvent e) {
        if ((flags & (Vein.F_TAP | Vein.F_DOUBLE | Vein.F_PRESS)) == 0) return super.onTouchEvent(e);
        int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX = e.getX(); downY = e.getY(); inside = true; press(true);
                // A box with a context menu (a part's long click listener) opens it after a long press, or at once by the
                // mouse's other button; the tap is off then.
                if (isLongClickable() && e.isButtonPressed(MotionEvent.BUTTON_SECONDARY)) { held.run(); return true; }
                if (isLongClickable()) postDelayed(held, ViewConfiguration.getLongPressTimeout());
                return true;
            case MotionEvent.ACTION_MOVE:
                inside = e.getX() > -slop && e.getY() > -slop && e.getX() < getWidth() + slop && e.getY() < getHeight() + slop;
                if (Math.abs(e.getX() - downX) > slop || Math.abs(e.getY() - downY) > slop) removeCallbacks(held);
                press(inside);
                return true;
            case MotionEvent.ACTION_UP:
                removeCallbacks(held);
                press(false);
                if (!inside) return true;
                long now = e.getEventTime();
                boolean twice = (flags & Vein.F_DOUBLE) != 0 && now - lastUp < ViewConfiguration.getDoubleTapTimeout();
                lastUp = twice ? 0 : now;
                if (twice) Vein.event(this, Vein.EV_DOUBLE, 0, 0, null);
                else if ((flags & (Vein.F_TAP | Vein.F_PRESS)) != 0) Vein.event(this, Vein.EV_TAP, 0, 0, null);
                return true;
            case MotionEvent.ACTION_CANCEL:
                removeCallbacks(held);
                press(false);
                return true;
        }
        return true;
    }
    private final Runnable held = () -> { inside = false; press(false); performLongClick(downX, downY); };
    private void press(boolean on) {
        if (on == down) return;
        down = on;
        if (hover == 0 || VeinDrawDecor.press(this, on ? hover : bg)) return;
        fill.setColor(on ? hover : bg);
        if (getBackground() != fill) setBackground(fill);
    }
}
