package io.github.atresnjo.vein;

import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.PopupMenu;
import java.lang.ref.WeakReference;
import java.util.ArrayList;

/**
 * Context menus and commands. A node's menu entries are kept among its children; a long press on it, or the mouse's
 * other button, opens them in a PopupMenu at the finger, in the look of light or dark. Commands are the shortcuts of a
 * hardware keyboard: Android has no menu bar. Escape on such a keyboard does what the back gesture does to overlays,
 * sheets and windows.
 */
final class VeinMenu {
    private VeinMenu() {}

    /** Where a menu opens: a spot of one pixel in the overlays' layer, which PopupMenu hangs from. */
    static final class Spot extends View {
        int x, y;
        Spot(android.content.Context c) { super(c); setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO); }
    }

    // ---- Context menus

    private static final View.OnLongClickListener OPENS = v -> open(v);

    /** An entry of `owner`'s menu, the root for none. */
    static View item(int slot, View owner) {
        VeinMenuItem m = new VeinMenuItem(Vein.context, slot, false);
        View o = owner == null ? Vein.root : owner;
        ViewGroup g = Vein.inside(o);
        if (g != null) g.addView(m);
        if (o != null) {
            o.setOnLongClickListener(OPENS);
            o.setOnContextClickListener(VeinMenu::open);
        }
        return m;
    }
    /** The entries of `owner`, in order. */
    static ArrayList<VeinMenuItem> items(View owner) {
        ArrayList<VeinMenuItem> out = new ArrayList<>();
        ViewGroup g = Vein.inside(owner);
        if (g == null) return out;
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (k instanceof VeinMenuItem && !((VeinMenuItem) k).command && Vein.known(k)) out.add((VeinMenuItem) k);
        }
        return out;
    }
    private static boolean open(View owner) {
        ArrayList<VeinMenuItem> all = items(owner);
        if (all.isEmpty()) return false;
        at(VeinNavLayer.touchX, VeinNavLayer.touchY, m -> {
            int group = 0, order = 0;
            m.setGroupDividerEnabled(true);
            for (VeinMenuItem i : all) {
                if (i.title.equals("-") || i.title.isEmpty()) { group++; continue; }
                String[] parts = VeinNavItem.parts(i.title);
                String text = parts[1].isEmpty() ? parts[2] : parts[1];
                boolean ruins = text.startsWith("Delete") || text.startsWith("Remove");
                CharSequence t = text;
                if (ruins) {
                    SpannableString s = new SpannableString(text);
                    s.setSpan(new ForegroundColorSpan(VeinNav.error()), 0, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    t = s;
                }
                MenuItem it = m.add(group, Menu.NONE, order++, t);
                android.graphics.drawable.Drawable icon = VeinNavIcons.named(parts[0], ruins ? VeinNav.error() : VeinNav.onSurfaceVariant());
                if (icon != null) it.setIcon(icon);
                it.setOnMenuItemClickListener(x -> { VeinNav.tell(VeinNav.EV_TAP, i); return true; });
            }
        });
        return true;
    }

    interface Fill { void into(Menu m); }
    /** A PopupMenu at a point of the window, in pixels. */
    static void at(float x, float y, Fill fill) {
        VeinNavLayer l = VeinNavLayer.overlays();
        if (l == null || l.getWindowToken() == null) return;
        Spot s = new Spot(Vein.context);
        int[] me = new int[2];
        l.getLocationInWindow(me);
        s.x = Math.round(x - me[0]); s.y = Math.round(y - me[1]);
        l.addView(s);
        s.layout(s.x, s.y, s.x + 1, s.y + 1);
        PopupMenu p = new PopupMenu(new ContextThemeWrapper(Vein.context, VeinNav.popupTheme()), s, Gravity.NO_GRAVITY);
        fill.into(p.getMenu());
        if (android.os.Build.VERSION.SDK_INT >= 29) p.setForceShowIcon(true);
        p.setOnDismissListener(x2 -> l.removeView(s));
        p.show();
    }

    // ---- Commands and keys

    private static final ArrayList<WeakReference<VeinMenuItem>> commands = new ArrayList<>();
    private static WeakReference<View> heard = new WeakReference<>(null);

    static View command(int slot) {
        VeinMenuItem c = new VeinMenuItem(Vein.context, slot, true);
        commands.add(new WeakReference<>(c));
        listen();
        return c;
    }
    /** `OP_TEXT` of a command: its title, and "menu\nshortcut". */
    static void commandSet(VeinMenuItem c, String title, String data) {
        c.title = title == null ? "" : title;
        String d = data == null ? "" : data;
        int nl = d.indexOf('\n');
        c.menu = nl < 0 ? d : d.substring(0, nl);
        c.keys = nl < 0 ? "" : d.substring(nl + 1);
    }
    /** Hears the keys nothing focused took, in the window of the activity there is now. */
    static void listen() {
        if (Vein.activity == null) return;
        View decor = Vein.activity.getWindow().getDecorView();
        if (heard.get() == decor) return;
        heard = new WeakReference<>(decor);
        decor.addOnUnhandledKeyEventListener((v, e) -> key(e));
    }
    private static boolean key(KeyEvent e) {
        if (e.getAction() != KeyEvent.ACTION_DOWN) return false;
        if (e.getKeyCode() == KeyEvent.KEYCODE_ESCAPE && !e.hasModifiers(KeyEvent.META_SHIFT_ON | KeyEvent.META_CTRL_ON | KeyEvent.META_ALT_ON | KeyEvent.META_META_ON)) {
            return e.getRepeatCount() == 0 && VeinNavBack.escape();
        }
        if (e.getRepeatCount() > 0) return false;
        View focused = Vein.activity == null ? null : Vein.activity.getCurrentFocus();
        boolean typing = focused != null && focused.onCheckIsTextEditor();
        for (int i = commands.size() - 1; i >= 0; i--) {
            VeinMenuItem c = commands.get(i).get();
            if (c == null || !Vein.known(c)) { commands.remove(i); continue; }
            if (c.keys.isEmpty() || !matches(c.keys, e, typing)) continue;
            VeinNav.tell(VeinNav.EV_TAP, c);
            return true;
        }
        return false;
    }
    /** Whether a shortcut such as "cmd+shift+p" or "up" is this key. Command is Ctrl or Meta here. One with no
     *  modifier, or only Shift, never steals from typing. */
    static boolean matches(String keys, KeyEvent e, boolean typing) {
        String[] parts = keys.toLowerCase(java.util.Locale.ROOT).split("\\+");
        boolean cmd = false, ctrl = false, shift = false, alt = false;
        String key = "";
        for (String p : parts) {
            switch (p) {
                case "cmd": case "command": case "meta": case "super": cmd = true; break;
                case "ctrl": case "control": ctrl = true; break;
                case "shift": shift = true; break;
                case "alt": case "opt": case "option": alt = true; break;
                default: key = p;
            }
        }
        if (key.isEmpty() && keys.endsWith("+")) key = "+";
        if (typing && !cmd && !ctrl && !alt) return false;
        boolean hasCtrl = e.isCtrlPressed(), hasMeta = e.isMetaPressed();
        if (cmd ? !(hasCtrl || hasMeta) : (hasMeta || (hasCtrl && !ctrl))) return false;
        if (ctrl && !hasCtrl) return false;
        if (shift != e.isShiftPressed() || alt != e.isAltPressed()) return false;
        int code = e.getKeyCode();
        switch (key) {
            case "up": return code == KeyEvent.KEYCODE_DPAD_UP;
            case "down": return code == KeyEvent.KEYCODE_DPAD_DOWN;
            case "left": return code == KeyEvent.KEYCODE_DPAD_LEFT;
            case "right": return code == KeyEvent.KEYCODE_DPAD_RIGHT;
            case "return": case "enter": return code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_NUMPAD_ENTER;
            case "esc": case "escape": return code == KeyEvent.KEYCODE_ESCAPE;
            case "tab": return code == KeyEvent.KEYCODE_TAB;
            case "space": return code == KeyEvent.KEYCODE_SPACE;
            case "delete": case "backspace": return code == KeyEvent.KEYCODE_DEL;
            case "forwarddelete": return code == KeyEvent.KEYCODE_FORWARD_DEL;
            case "home": return code == KeyEvent.KEYCODE_MOVE_HOME;
            case "end": return code == KeyEvent.KEYCODE_MOVE_END;
            case "pageup": return code == KeyEvent.KEYCODE_PAGE_UP;
            case "pagedown": return code == KeyEvent.KEYCODE_PAGE_DOWN;
        }
        if (key.length() > 1 && key.charAt(0) == 'f') {
            try { int n = Integer.parseInt(key.substring(1)); if (n >= 1 && n <= 12) return code == KeyEvent.KEYCODE_F1 + n - 1; } catch (NumberFormatException ignored) {}
        }
        if (key.length() != 1) return false;
        int ch = e.getUnicodeChar(0);
        return ch != 0 && Character.toLowerCase((char) ch) == key.charAt(0);
    }
}
