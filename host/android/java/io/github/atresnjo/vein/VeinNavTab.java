package io.github.atresnjo.vein;

import android.content.Context;

/** A tab of tabs (`navtab`): its title, its symbol and its badge; what is in it stays while another tab shows. */
final class VeinNavTab extends VeinNavRoom {
    static final int BADGE = 1, SEARCH = 2, DISABLED = 4;
    String title = "", symbol = "", badge = "";

    VeinNavTab(Context c, int slot) { super(c, slot); }

    void set(int index, int flags, String title, String symbol, String badge) {
        this.index = index; this.flags = flags;
        this.title = title == null ? "" : title; this.symbol = symbol == null ? "" : symbol; this.badge = badge == null ? "" : badge;
        if (getParent() != null && getParent().getParent() instanceof VeinNavTabs) ((VeinNavTabs) getParent().getParent()).invalidateBar();
        VeinNav.changed();
    }
    boolean on() { return (flags & DISABLED) == 0; }
}
