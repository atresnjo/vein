package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.os.Bundle;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityNodeInfo;

/** A dot for each page, which Android has no widget for. A press on either side of the row asks for the page there. */
public final class VeinControlPages extends VeinControl {
    private int count, at;
    private boolean off;

    private VeinControlPages(Context c, int slot) { super(c, slot); }
    public static View make(int mode, int slot) {
        VeinControlPages v = new VeinControlPages(Vein.context, slot);
        v.ready();
        return v;
    }
    public void set(int count, int at, boolean off, int tintLight, int tintDark) {
        this.count = count; this.at = at; this.off = off;
        tint(tintLight, tintDark);
        again();
    }
    @Override View build(Context c) { return new Dots(c); }
    @Override void show() {
        inner.setEnabled(!off);
        inner.setContentDescription(count > 0 ? (at + 1) + " / " + count : null);
        inner.invalidate();
    }
    private boolean go(int by) {
        int to = at + by;
        if (off || to < 0 || to >= count) return false;
        emit(ON_CHOOSE, to, null);
        hush(this::show);
        return true;
    }
    @Override int drags(float x, float y) { return off ? 0 : 1; }
    @Override long fit(int maxW) { return pack(Math.min(maxW, px(16) * count + px(16)), px(28)); }

    private final class Dots extends View {
        private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int full, faint;
        Dots(Context c) { super(c); full = label(c); faint = alpha(label(c), 0.3f); setFocusable(true); setClickable(true); }

        @Override protected void onDraw(Canvas c) {
            float gap = count > 0 ? Math.min(dp(16), getWidth() / (float) count) : 0, r = Math.min(dp(4), gap * 0.3f);
            boolean rtl = getLayoutDirection() == LAYOUT_DIRECTION_RTL;
            float x = getWidth() / 2f - gap * (count - 1) / 2f;
            int tint = tint() != 0 ? tint() : full;
            for (int i = 0; i < count; i++) {
                int page = rtl ? count - 1 - i : i;
                int k = page == at ? tint : faint;
                ink.setColor(off ? alpha(k, 0.5f) : k);
                c.drawCircle(x + i * gap, getHeight() / 2f, r, ink);
            }
        }
        private float downX, downY;
        @Override public boolean onTouchEvent(MotionEvent e) {
            if (off) return false;
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN) { downX = e.getX(); downY = e.getY(); }
            if (e.getActionMasked() == MotionEvent.ACTION_UP) {
                float dx = e.getX() - downX;
                int slop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
                // A press on the right half and a swipe to the left both go on; from right to left the other way round.
                boolean right = Math.abs(dx) > slop * 2 ? dx < 0 : e.getX() > getWidth() / 2f;
                if (Math.abs(dx) <= slop * 2 && Math.abs(e.getY() - downY) > slop * 2) return true;
                if (go(right == (getLayoutDirection() != LAYOUT_DIRECTION_RTL) ? 1 : -1)) playSoundEffect(android.view.SoundEffectConstants.CLICK);
            }
            return true;
        }
        @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
            super.onInitializeAccessibilityNodeInfo(info);
            if (off) return;
            if (at + 1 < count) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
            if (at > 0) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
        }
        @Override public boolean performAccessibilityAction(int action, Bundle args) {
            if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD) return go(1);
            if (action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) return go(-1);
            return super.performAccessibilityAction(action, args);
        }
    }
}
