package io.github.atresnjo.vein;

import android.content.Context;
import android.view.View;
import android.view.ViewParent;

/** `refresh`: takes no room, and has the scroll view it is in pulled to refresh, as that does for itself. */
public final class VeinControlRefresh extends View implements VeinControlLook {
    private boolean busy;
    private int light, dark;
    private VeinGestureScroll scroll;

    private VeinControlRefresh(Context c) { super(c); VeinControl.looks(this); }
    public static View make(int mode, int slot) { return new VeinControlRefresh(Vein.context); }
    public void set(boolean busy, int light, int dark) { this.busy = busy; this.light = light; this.dark = dark; look(); }

    @Override public void look() { if (scroll != null) scroll.refresh(this::pulled, busy, VeinControl.pick(light, dark)); }
    private void pulled() { Vein.event(this, VeinControl.EV_CUSTOM, VeinControl.ON_REFRESH, 1, null); }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        ViewParent p = getParent();
        while (p != null && !(p instanceof VeinGestureScroll)) p = p.getParent();
        scroll = (VeinGestureScroll) p;
        look();
    }
    @Override protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        if (scroll != null) scroll.refresh(null, false, 0);
        scroll = null;
    }
}
