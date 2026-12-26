package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ScrollView;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * A scroll view of a node: the system's own, so flinging and the stretch at the ends are Android's. What it scrolls
 * is `content`, a box as large as OP_CONTENT says, which holds the node's children. It scrolls down, or sideways
 * when its content is only wider; scrolling both ways is for later. Each scroll is EV_SCROLL in points: the top
 * and the height seen, and in the body the left and the width.
 */
public class VeinScroll extends FrameLayout {
    final int slot;
    final VeinBox content;
    private FrameLayout inner;
    private boolean sideways;
    private int contentW, contentH;
    private final GradientDrawable fill = new GradientDrawable(), edge = new GradientDrawable();

    VeinScroll(Context c, int slot) {
        super(c);
        this.slot = slot;
        content = new VeinBox(c, 0);
        inner = down(c);
        inner.addView(content);
        addView(inner, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    }
    private FrameLayout down(Context c) {
        ScrollView s = new ScrollView(c) {
            @Override protected void onScrollChanged(int x, int y, int ox, int oy) { super.onScrollChanged(x, y, ox, oy); scrolled(); }
        };
        s.setFillViewport(false);
        return s;
    }
    private FrameLayout across(Context c) {
        HorizontalScrollView s = new HorizontalScrollView(c) {
            @Override protected void onScrollChanged(int x, int y, int ox, int oy) { super.onScrollChanged(x, y, ox, oy); scrolled(); }
        };
        s.setFillViewport(false);
        return s;
    }

    void paint(int bg, int border, float borderPx, float radiusPx) { VeinBox.decorate(this, fill, edge, bg, border, borderPx, radiusPx, 0); }

    /** The size of what it scrolls, in pixels. */
    void content(int w, int h) {
        contentW = w; contentH = h;
        boolean wide = w > getWidth() + 1 && h <= getHeight() + 1;
        if (wide != sideways && getWidth() > 0) {
            sideways = wide;
            inner.removeView(content);
            removeView(inner);
            inner = wide ? across(getContext()) : down(getContext());
            inner.addView(content);
            addView(inner, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        }
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(w, h);
        content.setLayoutParams(p);
        content.measure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY));
        content.layout(0, 0, w, h);
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        if (contentW > 0 || contentH > 0) post(() -> content(contentW, contentH));
    }

    void scrollTo(int y, boolean animated) {
        if (sideways) return;
        ScrollView s = (ScrollView) inner;
        if (animated) s.smoothScrollTo(0, y); else s.scrollTo(0, y);
    }

    private void scrolled() {
        float d = Vein.density;
        ByteBuffer b = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN);
        b.putFloat(inner.getScrollX() / d).putFloat(getWidth() / d);
        Vein.event(this, Vein.EV_SCROLL, inner.getScrollY() / d, getHeight() / d, b.array());
    }
}
