package io.github.atresnjo.vein;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;

/** A page of a stack (`navpage`): what its bar shows while it is on top, how it comes and goes, and its content. */
final class VeinNavPage extends VeinNavRoom {
    static final int LARGE = 1, HIDDEN = 2, CLEAR_FLAG = 4, CLEAR_AT_TOP_FLAG = 8, NO_BACK = 32, HIDES_TABS = 64;
    static final int SHOWN = 0, NO_BAR = 1, CLEAR = 2, CLEAR_AT_TOP = 3;
    static final int M_DEFAULT = 0, M_SLIDE = 1, M_FADE = 2, M_SHARED = 3, M_NONE = 4;

    /** Bar background, title and tint, each light and dark. */
    int[] colors = new int[6];
    String title = "", backTitle = "";
    int orient;

    VeinNavPage(Context c, int slot) { super(c, slot); }

    void set(int index, int flags, int[] colors, String title, String back, int orient) {
        this.index = index; this.flags = flags; this.colors = colors;
        this.title = title == null ? "" : title; this.backTitle = back == null ? "" : back; this.orient = orient;
        VeinNavStack s = stack();
        if (s != null) s.barChanged();
    }
    VeinNavStack stack() {
        View up = getParent() instanceof View ? (View) getParent().getParent() : null;
        return up instanceof VeinNavStack ? (VeinNavStack) up : null;
    }
    int bar() { return (flags & HIDDEN) != 0 ? NO_BAR : (flags & CLEAR_FLAG) != 0 ? CLEAR : (flags & CLEAR_AT_TOP_FLAG) != 0 ? CLEAR_AT_TOP : SHOWN; }
    int move() { return (flags >> 8) & 7; }

    /** The items of its own bar, in order, and those of the toolbars in it. */
    void items(ArrayList<VeinNavItem> top, ArrayList<VeinNavItem> bottom) {
        walk(content, top, bottom);
        top.sort((a, b) -> Integer.compare(a.index, b.index));
    }
    private void walk(ViewGroup g, ArrayList<VeinNavItem> top, ArrayList<VeinNavItem> bottom) {
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (k instanceof VeinNavItem) { VeinNavItem it = (VeinNavItem) k; if (!it.gone && it.owner == this) top.add(it); }
            else if (k instanceof VeinNavToolbar) { VeinNavToolbar t = (VeinNavToolbar) k; if (!t.gone) bottom.addAll(t.items()); }
            else if (k instanceof VeinNavPage || k instanceof VeinNavStack) continue; // pages of a stack inside have bars of their own
            else if (k instanceof ViewGroup) walk(k instanceof Vein.Holder ? ((Vein.Holder) k).inside() : (ViewGroup) k, top, bottom);
        }
    }

    /** The scroll view at its top that shows the most, which a bar clear at the top follows. */
    View followed() {
        View best = null;
        long most = 0;
        ArrayList<View> todo = new ArrayList<>();
        todo.add(content);
        int[] at = new int[2], me = new int[2];
        VeinNav.laidAt(this, me);
        while (!todo.isEmpty()) {
            View v = todo.remove(todo.size() - 1);
            if (v.getVisibility() != VISIBLE) continue;
            if (v instanceof VeinScroll) {
                VeinNav.laidAt(v, at);
                long area = (long) v.getWidth() * v.getHeight();
                if (at[1] - me[1] <= VeinNav.dp(1) && area > most) { most = area; best = v; }
                continue;
            }
            if (v instanceof VeinNavStack) continue;
            if (v instanceof ViewGroup) for (int i = 0; i < ((ViewGroup) v).getChildCount(); i++) todo.add(((ViewGroup) v).getChildAt(i));
        }
        return best;
    }
    private java.lang.ref.WeakReference<View> follows = new java.lang.ref.WeakReference<>(null);
    /** Finds the scroll view again: the page's content changed. */
    void refollow() { follows = new java.lang.ref.WeakReference<>(followed()); looked = true; }
    private boolean looked;
    /** Whether that scroll view is scrolled from its top. */
    boolean scrolled() {
        View s = follows.get();
        if ((s == null && !looked) || (s != null && s.getWindowToken() == null)) { refollow(); s = follows.get(); }
        if (!(s instanceof ViewGroup) || ((ViewGroup) s).getChildCount() == 0) return false;
        return ((ViewGroup) s).getChildAt(0).getScrollY() > 0;
    }
}
