package io.github.atresnjo.vein;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.ForegroundColorSpan;
import android.view.Gravity;
import android.view.Menu;
import android.view.MenuItem;
import android.view.SubMenu;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.SearchView;
import android.widget.TextView;
import android.widget.Toolbar;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.function.IntConsumer;

/**
 * Bars: the top app bar of a stack (the system's Toolbar), the bottom bar of a page or a toolbar of its own, segments,
 * and the menus of items and of native/menus' bytes.
 */
final class VeinNavBar {
    private VeinNavBar() {}

    // ---- The top app bar

    /** Material's top app bar over a stack's pages: 64 dp, or 112 dp with a large title, below what the window covers. */
    static final class Top extends ViewGroup {
        final VeinNavStack stack;
        Toolbar tb;
        final TextView big;
        boolean large;
        int inset, bg;
        private String built = null;
        private boolean wasDark;
        private float madeAt;

        Top(Context c, VeinNavStack stack) {
            super(c);
            this.stack = stack;
            big = new TextView(c);
            big.setSingleLine(true);
            big.setEllipsize(TextUtils.TruncateAt.END);
            big.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
            addView(big);
            make();
        }
        private void make() {
            if (tb != null) removeView(tb);
            wasDark = VeinNav.dark(); madeAt = Vein.density;
            big.setTextSize(24);
            tb = new Toolbar(VeinNav.themed());
            tb.setPopupTheme(VeinNav.popupTheme());
            tb.setContentInsetsRelative(VeinNav.dp(16), 0);
            tb.setContentInsetStartWithNavigation(VeinNav.dp(56));
            addView(tb);
            built = null;
        }
        int height() { return inset + VeinNav.dp(large ? 112 : 64); }

        @Override protected void onMeasure(int w, int h) { setMeasuredDimension(MeasureSpec.getSize(w), height()); }
        @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
            int w = r - l, bar = VeinNav.dp(64);
            VeinNav.place(tb, 0, inset, w, inset + bar);
            VeinNav.place(big, VeinNav.dp(16), inset + bar, w - VeinNav.dp(16), inset + VeinNav.dp(112) - VeinNav.dp(8));
        }
        @Override protected void onConfigurationChanged(android.content.res.Configuration c) {
            super.onConfigurationChanged(c);
            if (VeinNav.dark() != wasDark || Vein.density != madeAt) { make(); stack.barChanged(); }
        }
        @Override public boolean onTouchEvent(android.view.MotionEvent e) { return true; } // what is under the bar is not pressed through it

        /** The bar as page `p` wants it, with its items; `back` when there is a page below. */
        void show(VeinNavPage p, ArrayList<VeinNavItem> items, boolean back, boolean scrolled) {
            int[] c = p.colors;
            int tint = VeinNav.color(c[4], c[5], VeinNav.color(stack.tintL, stack.tintD, VeinNav.onSurfaceVariant()));
            int fg = VeinNav.color(c[2], c[3], VeinNav.onSurface());
            int mode = p.bar();
            bg = mode == VeinNavPage.CLEAR || (mode == VeinNavPage.CLEAR_AT_TOP && !scrolled) ? 0
                : VeinNav.color(c[0], c[1], scrolled ? VeinNav.surfaceMid() : VeinNav.surface());
            setBackgroundColor(bg);
            large = (p.flags & VeinNavPage.LARGE) != 0;
            tb.setTitleTextColor(fg);
            big.setTextColor(fg);
            big.setVisibility(large ? VISIBLE : GONE);
            big.setText(p.title);
            tb.setTitle(large ? "" : p.title);
            VeinNavItem lead = null;
            for (VeinNavItem i : items) if (i.place == 1 && i.kind == VeinNavItem.BUTTON && VeinNavIcons.has(VeinNavItem.parts(i.title)[0])) { lead = i; break; }
            if (back && (p.flags & VeinNavPage.NO_BACK) == 0) {
                tb.setNavigationIcon(VeinNavIcons.make(VeinNavIcons.BACK, tint));
                tb.setNavigationContentDescription(p.backTitle.isEmpty() ? "Back" : p.backTitle);
                tb.setNavigationOnClickListener(v -> stack.backPressed());
                lead = null;
            } else if (lead != null) {
                final VeinNavItem it = lead;
                String[] parts = VeinNavItem.parts(it.title);
                tb.setNavigationIcon(VeinNavIcons.named(parts[0], tint));
                tb.setNavigationContentDescription(parts[2]);
                tb.setNavigationOnClickListener(v -> { if (it.on()) it.chose(0); });
            } else tb.setNavigationIcon(null);
            Drawable more = VeinNavIcons.make(VeinNavIcons.MORE, tint);
            tb.setOverflowIcon(more);
            // Segments in the title's place.
            View title = null;
            for (VeinNavItem i : items) if (i.kind == VeinNavItem.SEGMENTS && i.place == 2) title = segments(getContext(), i);
            for (int k = tb.getChildCount() - 1; k >= 0; k--) if (tb.getChildAt(k) instanceof Segments) tb.removeViewAt(k);
            if (title != null) {
                Toolbar.LayoutParams lp = new Toolbar.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, VeinNav.dp(40), Gravity.CENTER);
                tb.addView(title, lp);
                tb.setTitle("");
            }
            String key = signature(items, lead, tint);
            if (key.equals(built)) return;
            built = key;
            Menu m = tb.getMenu();
            m.clear();
            int order = 0;
            for (VeinNavItem i : items) {
                if (i == lead || i.place == 2 && i.kind == VeinNavItem.SEGMENTS) continue;
                order = add(m, i, order, tint);
            }
            requestLayout();
        }
        private String signature(ArrayList<VeinNavItem> items, VeinNavItem lead, int tint) {
            StringBuilder s = new StringBuilder().append(tint).append(lead == null ? 0 : lead.slot).append(';');
            for (VeinNavItem i : items) {
                s.append(i.slot).append(',').append(i.kind).append(',').append(i.place).append(',').append(i.flags).append(',').append(i.title).append(',').append(i.badge)
                    .append(',').append(i.hint).append(',').append(java.util.Arrays.hashCode(i.entries)).append(',').append(i.value).append(',').append(String.join("\n", i.titles)).append(';');
            }
            return s.toString();
        }
        private int add(Menu m, VeinNavItem i, int order, int tint) {
            String[] parts = VeinNavItem.parts(i.title);
            Drawable icon = VeinNavIcons.named(parts[0], tint);
            String text = parts[1].isEmpty() ? parts[2] : parts[1];
            switch (i.kind) {
                case VeinNavItem.BUTTON: {
                    MenuItem it = m.add(0, Menu.NONE, order++, badged(text, i));
                    if (icon != null) it.setIcon(icon);
                    it.setShowAsAction(icon != null || (i.flags & VeinNavItem.PROMINENT) != 0 ? MenuItem.SHOW_AS_ACTION_ALWAYS : MenuItem.SHOW_AS_ACTION_IF_ROOM);
                    it.setEnabled(i.on());
                    it.setContentDescription(parts[2]);
                    it.setOnMenuItemClickListener(x -> { i.chose(0); return true; });
                    break;
                }
                case VeinNavItem.MENU: {
                    SubMenu s = m.addSubMenu(0, Menu.NONE, order++, text);
                    s.getItem().setIcon(icon != null ? icon : VeinNavIcons.make(VeinNavIcons.MORE, tint));
                    s.getItem().setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
                    s.getItem().setEnabled(i.on());
                    s.getItem().setContentDescription(parts[2]);
                    entries(s, i.entries, i::chose);
                    break;
                }
                case VeinNavItem.SEGMENTS: {
                    MenuItem it = m.add(0, Menu.NONE, order++, "");
                    it.setActionView(segments(getContext(), i));
                    it.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
                    break;
                }
                case VeinNavItem.SEARCH: {
                    MenuItem it = m.add(0, Menu.NONE, order++, i.hint.isEmpty() ? "Search" : i.hint);
                    it.setIcon(VeinNavIcons.make(VeinNavIcons.SEARCH, tint));
                    SearchView sv = search(i);
                    if (sv.getParent() instanceof ViewGroup) ((ViewGroup) sv.getParent()).removeView(sv);
                    it.setActionView(sv);
                    boolean always = (i.flags & VeinNavItem.ALWAYS) != 0;
                    it.setShowAsAction(always ? MenuItem.SHOW_AS_ACTION_ALWAYS : MenuItem.SHOW_AS_ACTION_IF_ROOM | MenuItem.SHOW_AS_ACTION_COLLAPSE_ACTION_VIEW);
                    boolean typing = sv.hasFocus();
                    if (always) sv.setIconified(false);
                    else if (!i.title.isEmpty()) it.expandActionView();
                    // Both take the focus and bring up the keyboard; a field that is only shown open leaves them be.
                    if (!typing) sv.clearFocus();
                    break;
                }
                default: break; // room between items, and the Mac's sidebar items
            }
            return order;
        }
    }

    /** A badge on a title: its words, or a dot. */
    static CharSequence badged(String text, VeinNavItem i) {
        if ((i.flags & VeinNavItem.BADGE) == 0) return text;
        String b = i.badge.isEmpty() ? "●" : i.badge;
        SpannableString s = new SpannableString(text + "  " + b);
        s.setSpan(new ForegroundColorSpan(VeinNav.error()), text.length() + 2, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        return s;
    }

    /** The search field of an item, made once. Each change and Return go to the app. */
    static SearchView search(VeinNavItem i) {
        if (i.search != null) return i.search;
        SearchView sv = new SearchView(VeinNav.themed());
        sv.setQueryHint(i.hint.isEmpty() ? null : i.hint);
        sv.setMaxWidth(Integer.MAX_VALUE);
        i.setting = true;
        sv.setQuery(i.title, false);
        i.setting = false;
        sv.setOnQueryTextListener(new SearchView.OnQueryTextListener() {
            @Override public boolean onQueryTextChange(String s) {
                if (!i.setting) VeinNav.emit(i, VeinNav.ON_NAV_SEARCH, 0, s.getBytes(StandardCharsets.UTF_8));
                return true;
            }
            @Override public boolean onQueryTextSubmit(String s) { VeinNav.emit(i, VeinNav.ON_NAV_SEARCH, 1, null); return true; }
        });
        sv.setEnabled(i.on());
        i.search = sv;
        return sv;
    }

    // ---- Segments

    /** Material's segmented buttons: the chosen one filled. A press asks the app, whose value decides. */
    static final class Segments extends LinearLayout {
        Segments(Context c) { super(c); setOrientation(HORIZONTAL); }
    }
    static Segments segments(Context c, VeinNavItem i) {
        Segments s = new Segments(c);
        int n = i.titles.length;
        float r = VeinNav.dp(20);
        for (int k = 0; k < n; k++) {
            String[] parts = VeinNavItem.parts(i.titles[k]);
            boolean on = k == i.value;
            int fg = on ? VeinNav.onSecondaryContainer() : VeinNav.onSurface();
            GradientDrawable g = new GradientDrawable();
            g.setColor(on ? VeinNav.secondaryContainer() : 0);
            g.setStroke(Math.max(1, VeinNav.dp(1)), VeinNav.pick(0xFF79747E, 0xFF938F99));
            boolean first = k == 0, last = k == n - 1;
            g.setCornerRadii(new float[] {first ? r : 0, first ? r : 0, last ? r : 0, last ? r : 0, last ? r : 0, last ? r : 0, first ? r : 0, first ? r : 0});
            View cell;
            Drawable icon = VeinNavIcons.named(parts[0], fg);
            if (icon != null && parts[1].isEmpty()) {
                ImageView im = new ImageView(c);
                im.setImageDrawable(icon);
                im.setScaleType(ImageView.ScaleType.CENTER);
                cell = im;
            } else {
                TextView t = new TextView(c);
                t.setText(parts[1].isEmpty() ? parts[2] : parts[1]);
                t.setTextColor(fg);
                t.setTextSize(14);
                t.setSingleLine(true);
                t.setGravity(Gravity.CENTER);
                cell = t;
            }
            cell.setPadding(VeinNav.dp(12), 0, VeinNav.dp(12), 0);
            cell.setMinimumWidth(VeinNav.dp(48));
            cell.setBackground(new RippleDrawable(ColorStateList.valueOf(0x1F000000), g, null));
            cell.setContentDescription(parts[2]);
            cell.setSelected(on);
            cell.setEnabled(i.on());
            final int which = k;
            cell.setOnClickListener(v -> i.chose(which));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, VeinNav.dp(40));
            if (k > 0) lp.leftMargin = -Math.max(1, VeinNav.dp(1));
            s.addView(cell, lp);
        }
        return s;
    }

    // ---- The bottom bar

    /** A row of items: the bottom app bar of a page, or a toolbar outside a stack. */
    static final class Row extends LinearLayout {
        private String built;
        Row(Context c) {
            super(c);
            setOrientation(HORIZONTAL);
            setGravity(Gravity.CENTER_VERTICAL);
            setPadding(VeinNav.dp(4), 0, VeinNav.dp(4), 0);
        }
        @Override public boolean onTouchEvent(android.view.MotionEvent e) { return true; }
        void show(ArrayList<VeinNavItem> items, int tint, int bottom) {
            setPadding(VeinNav.dp(4), 0, VeinNav.dp(4), bottom);
            StringBuilder key = new StringBuilder().append(tint).append(';').append(VeinNav.dark()).append(Vein.density).append(';');
            for (VeinNavItem i : items) key.append(i.slot).append(',').append(i.kind).append(',').append(i.flags).append(',').append(i.title).append(',').append(i.value).append(',').append(i.badge).append(';');
            if (key.toString().equals(built)) return;
            built = key.toString();
            removeAllViews();
            Context c = getContext();
            for (VeinNavItem i : items) {
                View v;
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, VeinNav.dp(48));
                switch (i.kind) {
                    case VeinNavItem.FLEXIBLE: v = new View(c); lp = new LinearLayout.LayoutParams(0, 1, 1); break;
                    case VeinNavItem.SPACE: v = new View(c); lp = new LinearLayout.LayoutParams(VeinNav.dp(8), 1); break;
                    case VeinNavItem.SEGMENTS: v = segments(c, i); lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, VeinNav.dp(40)); break;
                    case VeinNavItem.SEARCH: {
                        SearchView sv = search(i);
                        boolean typing = sv.hasFocus();
                        if (sv.getParent() instanceof ViewGroup) ((ViewGroup) sv.getParent()).removeView(sv);
                        sv.setIconified(false);
                        if (!typing) sv.clearFocus(); // as above: open, without the keyboard
                        v = sv;
                        lp = new LinearLayout.LayoutParams(0, VeinNav.dp(48), 1);
                        break;
                    }
                    case VeinNavItem.BUTTON: case VeinNavItem.MENU: v = button(c, i, tint); break;
                    default: continue;
                }
                addView(v, lp);
            }
        }
    }
    /** An item's button: its glyph, or its title in the tint. A menu's opens its entries. */
    static View button(Context c, VeinNavItem i, int tint) {
        String[] parts = VeinNavItem.parts(i.title);
        Drawable icon = VeinNavIcons.named(parts[0], tint);
        View v;
        if (icon != null) {
            ImageView im = new ImageView(c);
            im.setImageDrawable(icon);
            im.setScaleType(ImageView.ScaleType.CENTER);
            im.setMinimumWidth(VeinNav.dp(48));
            v = im;
        } else {
            TextView t = new TextView(c);
            t.setText(badged(parts[1].isEmpty() ? parts[2] : parts[1], i));
            t.setTextColor(tint);
            t.setTextSize(14);
            t.setTypeface(android.graphics.Typeface.create(android.graphics.Typeface.DEFAULT, (i.flags & VeinNavItem.PROMINENT) != 0 ? 700 : 500, false));
            t.setGravity(Gravity.CENTER);
            t.setPadding(VeinNav.dp(12), 0, VeinNav.dp(12), 0);
            v = t;
        }
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(0x1F000000), null, null));
        v.setContentDescription(parts[2]);
        v.setEnabled(i.on());
        v.setAlpha(i.on() ? 1f : 0.38f);
        if (i.kind == VeinNavItem.MENU) v.setOnClickListener(b -> popup(b, i.entries, i::chose));
        else v.setOnClickListener(b -> i.chose(0));
        return v;
    }

    // ---- Menus

    /** The entries of native/menus' bytes under `anchor`, in a PopupMenu in the look of light or dark. */
    static void popup(View anchor, byte[] entries, IntConsumer chose) {
        if (entries == null || anchor.getWindowToken() == null) return;
        PopupMenu p = new PopupMenu(new android.view.ContextThemeWrapper(Vein.context, VeinNav.popupTheme()), anchor);
        entries(p.getMenu(), entries, chose);
        if (android.os.Build.VERSION.SDK_INT >= 29) p.setForceShowIcon(true);
        p.show();
    }

    /** Reads native/menus' bytes into a menu: kind (1 item, 2 submenu, 3 its end, 4 line, 5 section), id, flags, title,
     *  subtitle. Android shows one level of submenus: one inside another becomes a section of it. */
    static void entries(Menu m, byte[] b, IntConsumer chose) {
        if (b == null) return;
        ByteBuffer r = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
        ArrayList<Menu> menus = new ArrayList<>();
        ArrayList<int[]> sections = new ArrayList<>(); // group, exclusive
        Menu cur = m;
        int group = 1, order = 0;
        m.setGroupDividerEnabled(true);
        while (r.remaining() >= 12) {
            int kind = r.getInt(), id = r.getInt(), flags = r.getInt();
            String title = str(r), sub = str(r);
            String[] parts = VeinNavItem.parts(title);
            String text = parts[1].isEmpty() ? parts[2] : parts[1];
            switch (kind) {
                case 1: {
                    CharSequence t = text;
                    if (!sub.isEmpty() || (flags & 8) != 0) {
                        SpannableString s = new SpannableString(sub.isEmpty() ? text : text + " · " + sub);
                        if ((flags & 8) != 0) s.setSpan(new ForegroundColorSpan(VeinNav.error()), 0, text.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                        if (!sub.isEmpty()) s.setSpan(new ForegroundColorSpan(VeinNav.onSurfaceVariant()), text.length(), s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                        t = s;
                    }
                    MenuItem it = cur.add(group, Menu.NONE, order++, t);
                    Drawable icon = VeinNavIcons.named(parts[0], (flags & 8) != 0 ? VeinNav.error() : VeinNav.onSurfaceVariant());
                    if (icon != null) it.setIcon(icon);
                    if ((flags & 3) != 0) { it.setCheckable(true); it.setChecked(true); }
                    it.setEnabled((flags & 4) == 0);
                    final int which = id;
                    it.setOnMenuItemClickListener(x -> { chose.accept(which); return true; });
                    break;
                }
                case 2:
                    if (cur instanceof SubMenu) { sections.add(new int[] {++group, 0}); menus.add(cur); header(cur, group, text, order++); }
                    else {
                        SubMenu s = cur.addSubMenu(group, Menu.NONE, order++, text);
                        Drawable icon = VeinNavIcons.named(parts[0], VeinNav.onSurfaceVariant());
                        if (icon != null) s.getItem().setIcon(icon);
                        s.getItem().setEnabled((flags & 4) == 0);
                        s.setGroupDividerEnabled(true);
                        menus.add(cur);
                        sections.add(new int[] {group, 0});
                        cur = s;
                        group++;
                    }
                    break;
                case 5:
                    group++;
                    menus.add(cur);
                    sections.add(new int[] {group, (flags & 16) != 0 ? 1 : 0});
                    if (!text.isEmpty()) header(cur, group, text, order++);
                    break;
                case 3:
                    if (menus.isEmpty()) break;
                    int[] sec = sections.remove(sections.size() - 1);
                    if (sec[1] == 1) cur.setGroupCheckable(sec[0], true, true);
                    cur = menus.remove(menus.size() - 1);
                    group++;
                    break;
                case 4: group++; break;
            }
        }
    }
    private static void header(Menu m, int group, String text, int order) {
        SpannableString s = new SpannableString(text);
        s.setSpan(new ForegroundColorSpan(VeinNav.onSurfaceVariant()), 0, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        m.add(group, Menu.NONE, order, s).setEnabled(false);
    }
    static String str(ByteBuffer r) {
        if (r.remaining() < 4) return "";
        int n = r.getInt();
        if (n < 0 || n > r.remaining()) { r.position(r.limit()); return ""; }
        String s = new String(r.array(), r.position(), n, StandardCharsets.UTF_8);
        r.position(Math.min(r.limit(), r.position() + ((n + 3) & ~3)));
        return s;
    }
}
