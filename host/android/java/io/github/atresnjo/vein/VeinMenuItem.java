package io.github.atresnjo.vein;

import android.content.Context;
import android.view.View;

/**
 * An entry of a context menu (`View.menu_item`) or a command (`View.command`): a view that is never seen, among the
 * children of what owns the menu, so that it keeps its place among them.
 */
final class VeinMenuItem extends View {
    final int slot;
    final boolean command;
    String title = "";
    /** A command's menu and shortcut: "cmd+shift+p". */
    String menu = "", keys = "";

    VeinMenuItem(Context c, int slot, boolean command) {
        super(c);
        this.slot = slot;
        this.command = command;
        setVisibility(GONE);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    }
}
