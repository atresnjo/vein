package io.github.atresnjo.vein;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import java.lang.ref.WeakReference;
import java.util.ArrayList;

/**
 * A toolbar (`navtoolbar`): in a page, its items go to the stack's bottom bar; outside one it is a bar of its own,
 * a row of the items. Its items are its children, never seen themselves.
 */
final class VeinNavToolbar extends ViewGroup implements Vein.Holder {
    final int slot;
    private final ViewGroup held;
    private final VeinNavBar.Row row;
    boolean gone, dirty;
    private static final ArrayList<WeakReference<VeinNavToolbar>> all = new ArrayList<>();

    VeinNavToolbar(Context c, int slot) {
        super(c);
        this.slot = slot;
        held = new ViewGroup(c) {
            @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {}
            @Override protected void onMeasure(int w, int h) { setMeasuredDimension(0, 0); }
        };
        held.setVisibility(GONE);
        row = new VeinNavBar.Row(c);
        addView(held);
        addView(row);
        all.add(new WeakReference<>(this));
    }
    @Override public ViewGroup inside() { return held; }
    @Override public void frame(int l, int t, int r, int b) { VeinBox.place(this, l, t, r, b); }
    @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h)); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { VeinNav.place(row, 0, 0, r - l, b - t); }

    VeinNavPage page() {
        for (ViewParent p = getParent(); p instanceof View; p = p.getParent()) if (p instanceof VeinNavPage) return (VeinNavPage) p;
        return null;
    }
    ArrayList<VeinNavItem> items() {
        ArrayList<VeinNavItem> out = new ArrayList<>();
        for (int i = 0; i < held.getChildCount(); i++) {
            View k = held.getChildAt(i);
            if (k instanceof VeinNavItem && !((VeinNavItem) k).gone) out.add((VeinNavItem) k);
        }
        out.sort((a, b) -> Integer.compare(a.index, b.index));
        return out;
    }

    /** An item of `owner` changed: its bar takes it once the batch is applied. */
    static void dirty(View owner) {
        if (owner instanceof VeinNavToolbar) {
            VeinNavToolbar t = (VeinNavToolbar) owner;
            t.dirty = true;
            VeinNavPage p = t.page();
            if (p != null && p.stack() != null) p.stack().barChanged();
        } else if (owner instanceof VeinNavPage) {
            VeinNavStack s = ((VeinNavPage) owner).stack();
            if (s != null) s.barChanged();
        }
        VeinNav.changed();
    }
    static void settleAll() {
        for (int i = all.size() - 1; i >= 0; i--) {
            VeinNavToolbar t = all.get(i).get();
            if (t == null || t.gone) { all.remove(i); continue; }
            if (!t.dirty) continue;
            t.dirty = false;
            boolean own = t.page() == null;
            t.row.setVisibility(own ? VISIBLE : GONE);
            if (own) {
                t.row.setBackgroundColor(VeinNav.surfaceMid());
                t.row.show(t.items(), VeinNav.onSurfaceVariant(), 0);
            }
        }
    }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); dirty(this); }
    @Override protected void onConfigurationChanged(android.content.res.Configuration c) { super.onConfigurationChanged(c); dirty(this); }
}
