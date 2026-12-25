package io.github.atresnjo.vein;

import android.content.Context;

/** A column of a split view (`navcolumn`): 0 the sidebar, 1 the content between, 2 the detail. */
final class VeinNavColumn extends VeinNavRoom {
    VeinNavColumn(Context c, int slot) { super(c, slot); }
    void set(int index) { this.index = index; VeinNav.changed(); }
}
