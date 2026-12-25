package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;
import java.util.ArrayList;

/**
 * The ground of a form, and a section of it: a rounded group with a line between its rows that begins `side` in from
 * its start. Both hold the app's rows, so they are boxes; the node's own fill, when it has one, goes over theirs.
 */
public final class VeinControlForm extends VeinBox implements VeinControlLook {
    static final int FORM = 0, SECTION = 1;

    private final int mode;
    private final Paint line = new Paint();
    private int light, dark;
    private float side;
    private int bg, hover, border, flags;
    private float borderPx, radiusPx;

    private VeinControlForm(Context c, int mode, int slot) {
        super(c, slot);
        this.mode = mode;
        VeinControl.looks(this);
        if (mode == SECTION) { radiusPx = VeinControl.dp(16); clip(true); }
    }
    public static View make(int mode, int slot) { return new VeinControlForm(Vein.context, mode, slot); }
    /** Its fill in both looks, and how far in the lines begin, in points. */
    public void set(int light, int dark, float side) { this.light = light; this.dark = dark; this.side = VeinControl.dp(side); look(); }

    @Override public void look() {
        line.setColor(VeinControl.alpha(VeinControl.label(VeinControl.themed()), 0.12f));
        super.paint(bg != 0 ? bg : VeinControl.pick(light, dark), hover, border, borderPx, radiusPx, flags);
        invalidate();
    }
    @Override void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) {
        this.bg = bg; this.hover = hover; this.border = border; this.borderPx = borderPx; this.flags = flags;
        if (mode == FORM || radiusPx > 0) this.radiusPx = radiusPx;
        look();
    }

    @Override protected void dispatchDraw(Canvas c) {
        super.dispatchDraw(c);
        if (mode != SECTION) return;
        ArrayList<View> rows = new ArrayList<>();
        for (int i = 0; i < getChildCount(); i++) { View k = getChildAt(i); if (k.getVisibility() == VISIBLE && k.getHeight() > 0) rows.add(k); }
        rows.sort((a, b) -> Integer.compare(a.getBottom(), b.getBottom()));
        float hair = Math.max(1, VeinControl.px(1));
        boolean rtl = getLayoutDirection() == LAYOUT_DIRECTION_RTL;
        for (int i = 0; i + 1 < rows.size(); i++) {
            float y = rows.get(i).getBottom();
            c.drawRect(rtl ? 0 : side, y - hair, rtl ? getWidth() - side : getWidth(), y, line);
        }
    }
}
