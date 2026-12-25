package io.github.atresnjo.vein;

import android.content.Context;
import android.view.View;
import android.view.ViewParent;
import android.widget.SearchView;

/**
 * An item of a bar (`navitem`): a button, a menu, segments, a search field or room between items. Its node is a view
 * that is never seen; the page or toolbar it is in shows it in its bar, in the order of the items' places.
 */
final class VeinNavItem extends View {
    static final int BUTTON = 0, MENU = 1, SEGMENTS = 2, SEARCH = 3, FLEXIBLE = 4, SPACE = 5, SIDEBAR = 6, TRACKING = 7;
    static final int DISABLED = 1, PROMINENT = 2, ALONE = 4, BADGE = 8, ALWAYS = 16;

    final int slot;
    int index, kind, place, flags, value;
    String title = "", badge = "", hint = "";
    byte[] entries;
    String[] titles = new String[0];
    boolean gone;
    /** Its search field, kept while it is shown, so that what is typed and the keyboard stay. */
    SearchView search;
    boolean setting;
    /** The bar it is in: its page, or a toolbar. */
    View owner;

    VeinNavItem(Context c, int slot) {
        super(c);
        this.slot = slot;
        setVisibility(GONE);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    }

    void set(int index, int kind, int place, int flags, int value, String title, String badge, String hint, byte[] entries, String titles) {
        this.index = index; this.kind = kind; this.place = place; this.flags = flags; this.value = value;
        this.title = title == null ? "" : title; this.badge = badge == null ? "" : badge; this.hint = hint == null ? "" : hint;
        this.entries = entries;
        this.titles = titles == null || titles.isEmpty() ? new String[0] : titles.split("\n", -1);
        if (search != null && !search.getQuery().toString().equals(this.title)) {
            setting = true;
            search.setQuery(this.title, false);
            setting = false;
        }
        find();
        VeinNavToolbar.dirty(owner);
    }
    void gone() { gone = true; VeinNavToolbar.dirty(owner); }

    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); find(); VeinNavToolbar.dirty(owner); }

    /** The page or toolbar around it. */
    private void find() {
        for (ViewParent p = getParent(); p instanceof View; p = p.getParent()) {
            if (p instanceof VeinNavToolbar || p instanceof VeinNavPage) { owner = (View) p; return; }
        }
    }
    boolean on() { return (flags & DISABLED) == 0; }
    /** What it shows a choice of: a segment or a menu's entry. */
    void chose(int n) { VeinNav.emit(this, VeinNav.ON_NAV_ITEM, n, null); }

    /** "symbol|Title", "symbol#Label|" or a title: the symbol, the title and what TalkBack says. */
    static String[] parts(String s) {
        if (s == null) s = "";
        int bar = s.indexOf('|');
        if (bar < 0) return new String[] {"", s, s};
        String sym = s.substring(0, bar), text = s.substring(bar + 1), label = text;
        int hash = sym.indexOf('#');
        if (hash >= 0) { label = sym.substring(hash + 1); sym = sym.substring(0, hash); }
        return new String[] {sym, text, label.isEmpty() ? sym : label};
    }
}
