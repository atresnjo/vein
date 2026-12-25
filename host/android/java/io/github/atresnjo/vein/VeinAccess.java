package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction;
import android.widget.EditText;
import android.widget.TextView;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.WeakHashMap;

/**
 * What TalkBack, Switch Access and other assistive technology learn of the app's views (part A8). The host hands it
 * the facets of vein/access.blood as they were written (host/android/access/access.blood); it keeps what was said of
 * each view and answers Android's questions as the delegate of the view (`View.AccessibilityDelegate`), when Android
 * asks. As host/shared/access.blood does on Apple's systems: a box that is pressed is a button, the words inside a box
 * speak for it when nobody gave a label, a view with a role and a label is one element that hides what is in it.
 *
 * Every box, text and scroll view of Vein has this delegate (`adopt`, from `Vein.make` and `Vein.mark`), and every view
 * that gets one of these facets. The system's own widgets (A1's fields, A2's controls) speak for themselves: they only
 * get what the app said beside it, a label, a hint, a heading, actions, and keep their own role and states. A label of
 * a control goes to its widget, `VeinControl.inner`.
 */
final class VeinAccess extends View.AccessibilityDelegate {
    static final VeinAccess ONE = new VeinAccess();
    private VeinAccess() {}

    // ---- Roles, in the order of `Role` in vein/facet.blood

    static final int R_NONE = 0, R_BUTTON = 1, R_LINK = 2, R_CHECKBOX = 3, R_RADIO = 4, R_RADIO_GROUP = 5, R_SWITCH = 6, R_SLIDER = 7,
        R_TAB = 8, R_TAB_LIST = 9, R_TAB_PANEL = 10, R_MENU = 11, R_MENU_ITEM = 12, R_MENU_CHECK = 13, R_MENU_RADIO = 14,
        R_LIST_BOX = 15, R_OPTION = 16, R_COMBO = 17, R_DIALOG = 18, R_ALERT_DIALOG = 19, R_ALERT = 20, R_STATUS = 21,
        R_TOOLTIP = 22, R_TREE = 23, R_TREE_ITEM = 24, R_TABLE = 25, R_ROW = 26, R_CELL = 27, R_COLUMN_HEADER = 28,
        R_IMAGE = 29, R_HEADING = 30, R_FIELD = 31, R_SEARCH = 32, R_PROGRESS = 33, R_SPIN = 34, R_SCROLL_BAR = 35,
        R_SEPARATOR = 36, R_TOOLBAR = 37, R_GROUP = 38, R_LIST = 39, R_LIST_ITEM = 40, R_TEXT = 41, R_GRID = 42;
    static long b(int r) { return 1L << r; }
    static boolean in(int role, long set) { return (b(role) & set) != 0; }
    /** Read as one element with all that is in them. */
    static final long PRESSED = b(R_BUTTON) | b(R_LINK) | b(R_CHECKBOX) | b(R_RADIO) | b(R_SWITCH) | b(R_TAB) | b(R_MENU_ITEM)
        | b(R_MENU_CHECK) | b(R_MENU_RADIO) | b(R_OPTION) | b(R_TREE_ITEM);
    static final long RANGED = b(R_SLIDER) | b(R_PROGRESS) | b(R_SPIN) | b(R_SCROLL_BAR) | b(R_SEPARATOR);
    static final long TYPED = b(R_FIELD) | b(R_SEARCH) | b(R_COMBO);
    /** Hold elements. */
    static final long HOLDING = b(R_RADIO_GROUP) | b(R_TAB_LIST) | b(R_TAB_PANEL) | b(R_MENU) | b(R_LIST_BOX) | b(R_DIALOG)
        | b(R_ALERT_DIALOG) | b(R_TREE) | b(R_TABLE) | b(R_ROW) | b(R_TOOLBAR) | b(R_GROUP) | b(R_LIST) | b(R_GRID);
    static final long TABLES = b(R_TABLE) | b(R_GRID);
    static final long LISTS = b(R_LIST) | b(R_LIST_BOX) | b(R_TREE) | b(R_MENU) | b(R_TAB_LIST) | b(R_RADIO_GROUP);
    static final long CELLS = b(R_CELL) | b(R_COLUMN_HEADER);
    /** What a list holds, one after the other. */
    static final long ITEMS = b(R_LIST_ITEM) | b(R_OPTION) | b(R_TREE_ITEM) | b(R_MENU_ITEM) | b(R_MENU_CHECK) | b(R_MENU_RADIO) | b(R_TAB) | b(R_RADIO);

    static final int SELECTED = 1, DISABLED = 2, BUSY = 4, HIDDEN = 8, FROM_RIGHT = 16;
    static final int LIVE_AUTO = 0, LIVE_OFF = 1, LIVE_POLITE = 2, LIVE_NOW = 3;
    static final int EV_TAP = 2, EV_REPLY = 8, EV_DOUBLE = 13, EV_CUSTOM = 16;
    static final int ON_STEP = 2800, ON_ACTION = 2801;
    /** Ids of the actions of our own: not Android's, nor of the app's resources. */
    static final int ACT = 0x56410000, LINK = 0x56410100, SWIPE = 0x56410200, MOVE_BACK = 0x56410300, MOVE_ON = 0x56410301, INSIDE = 0x56410400;
    private static final String ROLE_WORDS = "AccessibilityNodeInfo.roleDescription";

    /** What was said of a node's view: the facets, as they came. `heard` is what its live region said last, `told` the
     *  active item read last, `about` the words of what explains it. */
    static final class Said {
        int slot, role, checked, expanded, flags, level, live, current, rows, cols, row = -1, col = -1;
        float min, max, now;
        String label = "", hint = "", value = "", more = "", test, about = "", heard;
        boolean one, popup, invalid, steps, pane;
        String[] actions = new String[0];
        long tag, active, controls, aboutTag, told;
        int hidFrom = -2;
        WeakReference<View> view;
    }
    private static final WeakHashMap<View, Said> said = new WeakHashMap<>();
    private static final HashMap<Long, WeakReference<View>> tags = new HashMap<>();
    private static final HashSet<Said> live = new HashSet<>(), linked = new HashSet<>();
    private static final HashSet<String> announced = new HashSet<>();
    private static WeakReference<View> focusedNow = new WeakReference<>(null);
    private static boolean scheduled, begun;

    // ---- Who has it

    /** Gives `v` this delegate: every box, text and scroll view of Vein, and the widget of a control. A view that has a
     *  delegate of another part's keeps it (from Android 10, where that can be known). */
    static void adopt(View v) {
        if (v == null) return;
        if (Build.VERSION.SDK_INT >= 29) {
            View.AccessibilityDelegate had = v.getAccessibilityDelegate();
            if (had == ONE) return;
            if (had != null) return;
        }
        v.setAccessibilityDelegate(ONE);
    }
    /** A view of a part that is no node, whose press does what `what` says: TalkBack says "double tap to" it. */
    static void pressSays(View v, String what) {
        if (v == null || empty(what)) return;
        v.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info) {
                super.onInitializeAccessibilityNodeInfo(host, info);
                if (!host.isClickable()) return;
                info.removeAction(AccessibilityAction.ACTION_CLICK);
                info.addAction(new AccessibilityAction(AccessibilityNodeInfo.ACTION_CLICK, what));
            }
        });
    }
    /** Vein's own views, whose roles and words this decides. */
    static boolean own(View v) { return v instanceof VeinBox || v instanceof VeinText || v instanceof VeinScroll; }
    /** What was said of the view: of its own node, or of the control whose widget it is. */
    static Said of(View v) {
        if (v == null) return null;
        Said s = said.get(v);
        if (s == null && v.getParent() instanceof VeinControl && ((VeinControl) v.getParent()).inner == v) s = said.get((View) v.getParent());
        return s;
    }
    /** The view that speaks for a node's view: a control's widget, or itself. */
    static View speaker(View v) {
        if (v instanceof VeinControl && ((VeinControl) v).inner != null) return ((VeinControl) v).inner;
        return v;
    }
    static AccessibilityManager manager() {
        Context c = Vein.context != null ? Vein.context : Vein.activity;
        return c == null ? null : (AccessibilityManager) c.getSystemService(Context.ACCESSIBILITY_SERVICE);
    }
    static boolean on() { AccessibilityManager m = manager(); return m != null && m.isEnabled(); }
    /** TalkBack or another screen reader runs: touches explore. */
    static boolean reading() { AccessibilityManager m = manager(); return m != null && m.isEnabled() && m.isTouchExplorationEnabled(); }

    // ---- What the host says

    /** A facet of vein/access.blood for the node's view; empty bytes when the node lost it. */
    static void facet(View v, int slot, int id, byte[] bytes) {
        if (v == null) return;
        boolean has = bytes != null && bytes.length > 0;
        Said s = said.get(v);
        if (s == null) {
            if (!has) return;
            s = new Said();
            s.slot = slot;
            s.view = new WeakReference<>(v);
            said.put(v, s);
        }
        adopt(v);
        if (v instanceof VeinControl) adopt(speaker(v));
        In r = new In(bytes);
        switch (id) {
            case 2: {
                int was = s.flags;
                s.role = has ? r.i() : 0; s.checked = r.i(); s.expanded = r.i(); s.flags = r.i(); s.level = r.i();
                s.min = r.f(); s.max = r.f(); s.now = r.f();
                s.label = r.s(); s.hint = r.s(); s.value = r.s();
                if (s.role > R_GRID) s.role = R_NONE;
                if (((was ^ s.flags) & HIDDEN) != 0) hide(v, s);
                // A3's symbols are left out, unless the app named one itself.
                if (v instanceof VeinImageSymbol && (s.flags & HIDDEN) == 0)
                    v.setImportantForAccessibility(s.label.isEmpty() ? View.IMPORTANT_FOR_ACCESSIBILITY_NO : View.IMPORTANT_FOR_ACCESSIBILITY_YES);
                break;
            }
            case 180: s.one = r.z(); s.live = r.i(); s.current = r.i(); s.popup = r.z(); s.invalid = r.z(); break;
            case 181: s.rows = r.i(); s.cols = r.i(); break;
            case 182: s.row = has ? r.i() : -1; s.col = has ? r.i() : -1; break;
            case 183: s.steps = has && r.z(); break;
            case 184: {
                int n = r.i();
                ArrayList<String> all = new ArrayList<>();
                while (n-- > 0 && r.more()) all.add(r.s());
                s.actions = all.toArray(new String[0]);
                break;
            }
            case 185: {
                long was = s.tag;
                s.tag = r.id();
                if (was != 0 && was != s.tag) { WeakReference<View> w = tags.get(was); if (w != null && w.get() == v) tags.remove(was); }
                if (s.tag != 0) tags.put(s.tag, new WeakReference<>(v));
                break;
            }
            case 186: s.active = r.id(); s.controls = r.id(); s.aboutTag = r.id(); break;
            case 187: s.more = r.s(); break;
            case 188: s.test = has ? r.s() : null; break;
            default: break;
        }
        if (s.live > LIVE_OFF || (s.live == LIVE_AUTO && in(s.role, b(R_ALERT) | b(R_STATUS)))) live.add(s); else { live.remove(s); s.heard = null; }
        if (s.active != 0 || s.controls != 0 || s.aboutTag != 0) linked.add(s); else if (linked.remove(s)) { s.about = ""; s.told = 0; }
        changed(speaker(v));
    }

    /** The node's view and all in it are left out, or no longer; what it was before stays for afterwards. */
    private static void hide(View v, Said s) {
        if ((s.flags & HIDDEN) != 0) {
            if (s.hidFrom == -2) s.hidFrom = v.getImportantForAccessibility();
            v.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        } else if (s.hidFrom != -2) {
            v.setImportantForAccessibility(s.hidFrom);
            s.hidFrom = -2;
        }
    }

    /** What a view says changed, or its words did (A1's texts tell it): Android hears it, and live regions and
     *  linked views are looked at again after the batch. */
    static void changed(View v) {
        if (v == null || !on()) { schedule(); return; }
        ViewParent p = v.getParent();
        if (p != null && v.isAttachedToWindow()) {
            try { p.notifySubtreeAccessibilityStateChanged(v, v, AccessibilityEvent.CONTENT_CHANGE_TYPE_UNDEFINED); } catch (RuntimeException e) { /* a parent that is going */ }
        }
        schedule();
    }
    private static void schedule() {
        if (scheduled) return;
        scheduled = true;
        Vein.main.post(VeinAccess::settle);
    }

    /** A view of a part is leaving by its exit (A6's `VeinMotion.leaving`): nothing in it is read while it goes. */
    static void leaving(View v) { if (v != null) v.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS); }

    // ---- The bytes of the facets

    private static final class In {
        private final ByteBuffer b;
        In(byte[] bytes) { b = ByteBuffer.wrap(bytes == null ? new byte[0] : bytes).order(ByteOrder.LITTLE_ENDIAN); }
        boolean more() { return b.remaining() >= 4; }
        int i() { return b.remaining() >= 4 ? b.getInt() : 0; }
        boolean z() { return i() != 0; }
        float f() { return b.remaining() >= 4 ? b.getFloat() : 0; }
        long id() { long low = i() & 0xFFFFFFFFL; return low | ((long) i() << 32); }
        String s() {
            int n = i();
            if (n <= 0 || n > b.remaining()) return "";
            byte[] s = new byte[n];
            b.get(s);
            int pad = (4 - n % 4) % 4;
            b.position(Math.min(b.limit(), b.position() + pad));
            return new String(s, StandardCharsets.UTF_8);
        }
    }

    // ---- Words, as host/shared/access.blood finds them

    static boolean taps(View v) { return v instanceof VeinBox && v.isClickable(); }
    static boolean empty(CharSequence s) { return s == null || s.length() == 0; }
    /** The text a view shows by itself: a text's words, a label of the system's; null for other views. */
    static CharSequence textIn(View v) {
        if (v instanceof VeinText) return VeinAccessText.words((VeinText) v);
        if (v instanceof TextView && !(v instanceof EditText)) { CharSequence t = ((TextView) v).getText(); return t == null ? "" : t; }
        return null;
    }
    static boolean hiddenHere(View v) {
        if (v.getVisibility() != View.VISIBLE || v.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS) return true;
        if (VeinMotion.deaf(v)) return true;
        Said s = of(v);
        return s != null && (s.flags & HIDDEN) != 0;
    }
    /** Whether `v` or a view around it leaves or turns its back: then it is not read. */
    static boolean gone(View v) {
        for (View c = v; c != null; ) {
            if (VeinMotion.deaf(c)) return true;
            if (c instanceof VeinSheet && !((VeinSheet) c).open()) return true;
            if (c instanceof VeinNavWindow && !((VeinNavWindow) c).open()) return true;
            ViewParent p = c.getParent();
            c = p instanceof View ? (View) p : null;
        }
        return false;
    }
    static int roleOf(View v) {
        Said s = of(v);
        if (s != null && s.role != 0) return s.role;
        if (textIn(v) != null && own(v)) return R_TEXT;
        if (taps(v)) return R_BUTTON;
        if (s == null || !(s.label.length() > 0 || s.one || s.actions.length > 0)) return R_NONE;
        return R_GROUP;
    }
    static boolean folds(View v) {
        Said s = of(v);
        int role = s == null ? R_NONE : s.role;
        return (s != null && s.one) || in(roleOf(v), PRESSED) || (taps(v) && !in(role, HOLDING | CELLS));
    }
    /** One of the system's controls, or a control of A2: it speaks for itself. */
    static boolean isNative(View v) {
        if (own(v)) return false;
        return v instanceof VeinControl || v instanceof EditText || v.isClickable() || (v.isFocusable() && !(v instanceof ViewGroup));
    }
    static boolean isControl(View v) {
        Said s = of(v);
        return in(roleOf(v), PRESSED | TYPED) || taps(v) || (s != null && s.steps) || isNative(v);
    }
    private static void gather(View v, boolean all, ArrayList<CharSequence> out) {
        if (!(v instanceof ViewGroup)) return;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (hiddenHere(k)) continue;
            if (isControl(k) && !all) continue;
            Said s = of(k);
            CharSequence text = s != null && s.label.length() > 0 ? s.label : textIn(k);
            if (text == null && isNative(k)) {
                View w = speaker(k);
                text = w.getContentDescription() != null ? w.getContentDescription() : w instanceof TextView ? ((TextView) w).getText() : "";
            }
            if (text == null) gather(k, all, out);
            else if (text.length() > 0) out.add(text);
            if (s != null && s.value.length() > 0 && !in(s.role, TYPED)) out.add(s.value);
        }
    }
    static ArrayList<CharSequence> words(View v) {
        ArrayList<CharSequence> out = new ArrayList<>();
        Said s = of(v);
        gather(v, (s != null && s.one) || roleOf(v) == R_HEADING, out);
        return out;
    }
    static String join(ArrayList<CharSequence> all) {
        StringBuilder b = new StringBuilder();
        for (CharSequence w : all) { if (w == null || w.length() == 0) continue; if (b.length() > 0) b.append(", "); b.append(w); }
        return b.toString();
    }
    /** Its label, or the words inside that speak for it; "" when it has neither. */
    static CharSequence nameOf(View v) {
        Said s = of(v);
        if (s != null && s.label.length() > 0) return s.label;
        CharSequence t = textIn(v);
        if (t != null) return t;
        if (isNative(v)) { View w = speaker(v); return w.getContentDescription() != null ? w.getContentDescription() : ""; }
        if (in(roleOf(v), HOLDING | RANGED | TYPED) && !folds(v)) return "";
        return join(words(v));
    }
    /** Its description, or the words of what explains it. */
    static String moreOf(Said s) { return s == null ? "" : s.about.length() > 0 ? s.about : s.more; }
    /** What Android has no state of its own for, in words: the value, mixed, not accepted, the current one. */
    static String stateOf(View v, Said s) {
        if (s == null) return "";
        ArrayList<CharSequence> all = new ArrayList<>();
        if (s.value.length() > 0 && !(v instanceof EditText)) all.add(s.value);
        if (s.checked == 3) all.add(VeinAccessWords.word(VeinAccessWords.MIXED));
        if (s.current != 0) all.add(VeinAccessWords.word(VeinAccessWords.CURRENT + Math.min(s.current, 6) - 1));
        return join(all);
    }

    // ---- Elements

    private static boolean controlsInside(View v, boolean pressesToo) {
        if (!(v instanceof ViewGroup)) return false;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (hiddenHere(k)) continue;
            if (textIn(k) != null && own(k)) continue;
            if (isControl(k) && (pressesToo || !taps(k))) return true;
            if (controlsInside(k, pressesToo)) return true;
        }
        return false;
    }
    private static boolean rolesInside(View v) {
        if (!(v instanceof ViewGroup)) return false;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (hiddenHere(k)) continue;
            if (roleOf(k) != R_NONE || rolesInside(k)) return true;
        }
        return false;
    }
    /** An element hides what is in it, so a view with controls inside is one only when it was asked for. */
    static boolean isElement(View v) {
        if (hiddenHere(v)) return false;
        Said s = of(v);
        int role = s == null ? R_NONE : s.role;
        if (s != null && (s.one || s.steps || in(role, PRESSED | TYPED))) return true;
        if (taps(v) && !in(role, HOLDING | CELLS)) return !controlsInside(v, false);
        if (s == null) return false;
        if (in(role, RANGED)) return s.max > s.min;
        if (role == R_NONE && s.label.isEmpty() && s.value.isEmpty() && s.actions.length == 0) return false;
        if (controlsInside(v, true)) return false;
        if (in(role, HOLDING)) return s.label.length() > 0 && !rolesInside(v);
        return nameOf(v).length() > 0 || s.value.length() > 0;
    }

    // ---- The tree: lists, tables and where an item is in them

    static View around(View v, long roles) {
        for (ViewParent p = v.getParent(); p instanceof View; p = p.getParent()) if (in(roleOf((View) p), roles)) return (View) p;
        return null;
    }
    private static void find(View v, long roles, long past, ArrayList<View> out) {
        if (!(v instanceof ViewGroup)) return;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (hiddenHere(k)) continue;
            int r = roleOf(k);
            if (in(r, roles)) out.add(k); else if (!in(r, past)) find(k, roles, past, out);
        }
    }
    /** Views with one of `roles` inside `v`, in reading order (top to bottom, then from the side it starts). */
    static ArrayList<View> insideOf(View v, long roles, long past) {
        ArrayList<View> out = new ArrayList<>();
        find(v, roles, past, out);
        Said s = of(v);
        boolean right = s != null && (s.flags & FROM_RIGHT) != 0;
        int[] a = new int[2], c = new int[2];
        out.sort((x, y) -> {
            x.getLocationInWindow(a); y.getLocationInWindow(c);
            if (Math.abs(a[1] - c[1]) > 1) return Integer.compare(a[1], c[1]);
            return right ? Integer.compare(c[0], a[0]) : Integer.compare(a[0], c[0]);
        });
        return out;
    }
    private static int placeIn(View v, boolean col, View holder, long roles, long past) {
        Said s = of(v);
        int n = s == null ? -1 : col ? s.col : s.row;
        if (n >= 0) return n;
        return Math.max(0, insideOf(holder, roles, past).indexOf(v));
    }
    private static void collection(View v, Said s, int role, AccessibilityNodeInfo info) {
        if (in(role, TABLES | LISTS)) {
            int rows = s != null && s.rows > 0 ? s.rows : 0, cols = s != null && s.cols > 0 ? s.cols : 0;
            if (in(role, TABLES)) {
                if (rows == 0) rows = insideOf(v, b(R_ROW), TABLES).size();
                if (cols == 0) for (View r : insideOf(v, b(R_ROW), TABLES)) cols = Math.max(cols, insideOf(r, CELLS, TABLES).size());
            } else {
                if (rows == 0) rows = insideOf(v, ITEMS | b(R_ROW), TABLES | LISTS).size();
                cols = 1;
            }
            int mode = role == R_RADIO_GROUP || role == R_TAB_LIST ? AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_SINGLE : AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_NONE;
            info.setCollectionInfo(AccessibilityNodeInfo.CollectionInfo.obtain(rows, cols, role == R_TREE, mode));
            return;
        }
        boolean selected = s != null && (s.flags & SELECTED) != 0;
        if (in(role, CELLS)) {
            View row = around(v, b(R_ROW));
            View table = row == null ? null : around(row, TABLES);
            if (table == null) return;
            int r = placeIn(row, false, table, b(R_ROW), TABLES), c = placeIn(v, true, row, CELLS, TABLES);
            info.setCollectionItemInfo(AccessibilityNodeInfo.CollectionItemInfo.obtain(r, 1, c, 1, role == R_COLUMN_HEADER, selected));
        } else if (role == R_ROW || in(role, ITEMS)) {
            View holder = around(v, TABLES | LISTS);
            if (holder == null) return;
            boolean table = in(roleOf(holder), TABLES);
            int r = placeIn(v, false, holder, table ? b(R_ROW) : ITEMS | b(R_ROW), TABLES | LISTS);
            boolean across = roleOf(holder) == R_TAB_LIST;
            info.setCollectionItemInfo(across ? AccessibilityNodeInfo.CollectionItemInfo.obtain(0, 1, r, 1, false, selected)
                : AccessibilityNodeInfo.CollectionItemInfo.obtain(r, 1, 0, 1, false, selected));
        }
    }

    /** The class whose role TalkBack says for a role of Vein's; null where it says none. */
    private static String classOf(int role) {
        switch (role) {
            case R_BUTTON: case R_MENU_ITEM: return "android.widget.Button";
            case R_CHECKBOX: case R_MENU_CHECK: return "android.widget.CheckBox";
            case R_RADIO: case R_MENU_RADIO: return "android.widget.RadioButton";
            case R_SWITCH: return "android.widget.Switch";
            case R_SLIDER: case R_SPIN: case R_SCROLL_BAR: return "android.widget.SeekBar";
            case R_PROGRESS: return "android.widget.ProgressBar";
            case R_TAB: return "android.app.ActionBar$Tab";
            case R_TAB_LIST: return "android.widget.TabWidget";
            case R_LIST: case R_LIST_BOX: case R_MENU: case R_TREE: return "android.widget.ListView";
            case R_TABLE: case R_GRID: return "android.widget.GridView";
            case R_COMBO: return "android.widget.Spinner";
            case R_IMAGE: return "android.widget.ImageView";
            case R_FIELD: case R_SEARCH: return "android.widget.EditText";
            case R_TEXT: case R_HEADING: return "android.widget.TextView";
            default: return null;
        }
    }

    // ---- What Android asks

    @Override public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(host, info);
        try { describe(host, info); } catch (RuntimeException e) { android.util.Log.w("vein", "access: " + e); }
    }

    private static void describe(View host, AccessibilityNodeInfo info) {
        if (gone(host)) { info.setVisibleToUser(false); return; }
        Said s = of(host);
        boolean own = own(host);
        if (s != null && s.test != null) info.setViewIdResourceName(s.test);
        if (host instanceof VeinScroll) VeinAccessScroll.describe((VeinScroll) host, info);
        if (host instanceof VeinText) VeinAccessText.describe((VeinText) host, info, s);
        int role = roleOf(host);
        if (own) {
            String cls = classOf(role);
            if (role == R_TEXT && host instanceof VeinBox) cls = null;
            if (cls != null && !(host instanceof VeinScroll)) info.setClassName(cls);
            if (role == R_LINK) info.getExtras().putCharSequence(ROLE_WORDS, VeinAccessWords.word(VeinAccessWords.LINK));
            if (host instanceof VeinBox) info.setScreenReaderFocusable(isElement(host));
            // A button that only shows a symbol, which nobody named: what the symbol plainly means.
            if (taps(host) && (s == null || s.label.isEmpty()) && nameOf(host).length() == 0) {
                String n = VeinAccessWords.symbol(symbolIn(host));
                if (!n.isEmpty()) info.setContentDescription(n);
            }
        } else if ((host instanceof VeinImageSymbol || host instanceof VeinDraw) && s != null && s.label.length() > 0) info.setClassName("android.widget.ImageView");
        if (s == null) { actions(host, null, info); return; }
        if (role == R_HEADING || role == R_COLUMN_HEADER) info.setHeading(true);
        if (own) {
            collection(host, s, role, info);
            if (in(role, RANGED) && s.max > s.min) info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, s.min, s.max, Math.max(s.min, Math.min(s.max, s.now))));
            if (s.checked != 0 || in(role, b(R_CHECKBOX) | b(R_SWITCH) | b(R_RADIO) | b(R_MENU_CHECK) | b(R_MENU_RADIO))) {
                info.setCheckable(true);
                info.setChecked(s.checked == 2);
            }
            if ((s.flags & SELECTED) != 0) info.setSelected(true);
            if ((s.flags & DISABLED) != 0) info.setEnabled(false);
            if (s.popup) info.setCanOpenPopup(true);
            if (s.one && host instanceof ViewGroup) {
                // Everything in it is this one element: what is inside is no element of its own.
                ArrayList<View> kids = new ArrayList<>();
                host.addChildrenForAccessibility(kids);
                for (View k : kids) info.removeChild(k);
            }
            String state = stateOf(host, s);
            boolean named = s.label.length() > 0 || s.one;
            if (named || (state.length() > 0 && Build.VERSION.SDK_INT < 30 && !(host instanceof VeinText))) {
                CharSequence name = s.one && s.label.isEmpty() ? join(words(host)) : nameOf(host);
                if (state.length() > 0 && Build.VERSION.SDK_INT < 30) name = name.length() == 0 ? state : name + ", " + state;
                if (host instanceof VeinText && !named) name = null;
                if (name != null) info.setContentDescription(name);
            }
            if (Build.VERSION.SDK_INT >= 30 && state.length() > 0) info.setStateDescription(state);
        } else if (s.label.length() > 0) {
            // A field keeps its words; its label is what it asks for.
            if (host instanceof EditText) {
                CharSequence hint = ((EditText) host).getHint();
                info.setHintText(empty(hint) ? s.label : s.label + ", " + hint);
            } else info.setContentDescription(s.label);
        }
        if (s.invalid) { info.setContentInvalid(true); info.setError(VeinAccessWords.word(VeinAccessWords.INVALID)); }
        String more = moreOf(s);
        if (more.length() > 0) info.setTooltipText(more);
        if (in(role, b(R_DIALOG) | b(R_ALERT_DIALOG)) && s.label.length() > 0) info.setPaneTitle(s.label);
        if (Build.VERSION.SDK_INT >= 34 && in(role, HOLDING) && s.label.length() > 0 && !isElement(host)) info.setContainerTitle(s.label);
        if (s.hint.length() > 0 && !(host instanceof EditText)) {
            if (info.isClickable() || taps(host)) { info.removeAction(AccessibilityAction.ACTION_CLICK); info.addAction(new AccessibilityAction(AccessibilityNodeInfo.ACTION_CLICK, s.hint)); }
            else info.setHintText(s.hint);
        }
        actions(host, s, info);
    }

    /** The actions besides pressing: the app's, stepping, expanding, holding, a row's swipes and moves, and in one element
     *  the presses and links of what is in it. */
    private static void actions(View host, Said s, AccessibilityNodeInfo info) {
        boolean off = s != null && (s.flags & DISABLED) != 0;
        if (taps(host) && !off && !info.isClickable()) info.addAction(AccessibilityAction.ACTION_CLICK);
        VeinGesture.Hand h = VeinGesture.findHand(host);
        if (h != null && h.holdMs >= 0 && !off) info.addAction(AccessibilityAction.ACTION_LONG_CLICK);
        if (s != null && !off) {
            for (int i = 0; i < s.actions.length; i++) {
                String n = s.actions[i];
                if (n.equals("escape")) info.addAction(AccessibilityAction.ACTION_DISMISS);
                else if (!n.equals("magic tap")) info.addAction(new AccessibilityAction(ACT + i, n));
            }
            if (s.steps) { info.addAction(AccessibilityAction.ACTION_SCROLL_FORWARD); info.addAction(AccessibilityAction.ACTION_SCROLL_BACKWARD); }
            if (s.expanded != 0 && taps(host)) info.addAction(s.expanded == 2 ? AccessibilityAction.ACTION_COLLAPSE : AccessibilityAction.ACTION_EXPAND);
            if (s.one && host instanceof ViewGroup) {
                ArrayList<View> inside = new ArrayList<>();
                pressesIn(host, inside);
                for (int i = 0; i < inside.size() && i < 64; i++) {
                    CharSequence n = nameOf(inside.get(i));
                    if (n.length() > 0) info.addAction(new AccessibilityAction(INSIDE + i, n));
                }
            }
        }
        // A row of A6's lists: its swipe actions, and moving it when the list lifts its rows.
        String[] swipes = VeinGestureScroll.swipeTitles(host);
        for (int i = 0; i < swipes.length; i++) if (swipes[i] != null && !swipes[i].isEmpty()) info.addAction(new AccessibilityAction(SWIPE + i, swipes[i]));
        int moves = VeinGestureScroll.moves(host);
        if (moves != 0) {
            boolean side = (moves & 4) != 0;
            if ((moves & 1) != 0) info.addAction(new AccessibilityAction(MOVE_BACK, VeinAccessWords.word(side ? VeinAccessWords.MOVE_LEFT : VeinAccessWords.MOVE_UP)));
            if ((moves & 2) != 0) info.addAction(new AccessibilityAction(MOVE_ON, VeinAccessWords.word(side ? VeinAccessWords.MOVE_RIGHT : VeinAccessWords.MOVE_DOWN)));
        }
        if ((swipes.length > 0 || moves != 0) && host instanceof VeinBox) info.setScreenReaderFocusable(true);
    }
    /** The pressable views inside, for one element that holds them. */
    private static void pressesIn(View v, ArrayList<View> out) {
        if (!(v instanceof ViewGroup)) return;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (hiddenHere(k)) continue;
            if (taps(k) || (isNative(k) && speaker(k).isClickable())) out.add(k); else pressesIn(k, out);
        }
    }

    /** The name of the first symbol of A3's in `v`, or null. */
    static String symbolIn(View v) {
        String n = VeinImageSymbol.nameOf(v);
        if (n != null) return n.isEmpty() ? null : n;
        if (!(v instanceof ViewGroup)) return null;
        ViewGroup g = (ViewGroup) v;
        for (int i = 0; i < g.getChildCount(); i++) {
            View k = g.getChildAt(i);
            if (k.getVisibility() != View.VISIBLE) continue;
            String f = symbolIn(k);
            if (f != null) return f;
        }
        return null;
    }

    @Override public android.view.accessibility.AccessibilityNodeProvider getAccessibilityNodeProvider(View host) {
        android.view.accessibility.AccessibilityNodeProvider p = VeinAccessParts.of(host);
        return p != null ? p : super.getAccessibilityNodeProvider(host);
    }

    @Override public void onInitializeAccessibilityEvent(View host, AccessibilityEvent e) {
        super.onInitializeAccessibilityEvent(host, e);
        if (host instanceof VeinScroll) VeinAccessScroll.event((VeinScroll) host, e);
    }

    @Override public boolean performAccessibilityAction(View host, int action, Bundle args) {
        if (gone(host)) return false;
        Said s = of(host);
        boolean off = s != null && (s.flags & DISABLED) != 0;
        if (action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS) {
            focusedNow = new WeakReference<>(host);
            VeinAccessScroll.reveal(host);
        } else if (action == AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS) {
            if (focusedNow.get() == host) focusedNow = new WeakReference<>(null);
        } else if (Build.VERSION.SDK_INT >= 23 && action == android.R.id.accessibilityActionShowOnScreen) {
            if (VeinAccessScroll.reveal(host)) return true;
        }
        if (host instanceof VeinText && VeinAccessText.perform((VeinText) host, action, args)) return true;
        if (host instanceof VeinScroll && VeinAccessScroll.perform((VeinScroll) host, action, s)) return true;
        if (off && (action == AccessibilityNodeInfo.ACTION_CLICK || action == AccessibilityNodeInfo.ACTION_LONG_CLICK)) return false;
        if ((action == AccessibilityNodeInfo.ACTION_CLICK || action == AccessibilityNodeInfo.ACTION_EXPAND || action == AccessibilityNodeInfo.ACTION_COLLAPSE) && taps(host)) {
            int flags = VeinGesture.flags(host);
            boolean twice = flags != 0 && (flags & (VeinMotion.F_TAP | VeinMotion.F_PRESS)) == 0 && (flags & VeinMotion.F_DOUBLE) != 0;
            Vein.event(host, twice ? EV_DOUBLE : EV_TAP, 0, 0, null);
            host.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_CLICKED);
            return true;
        }
        if (action == AccessibilityNodeInfo.ACTION_LONG_CLICK) {
            VeinGesture.Hand h = VeinGesture.findHand(host);
            if (h != null && h.holdMs >= 0) { VeinGesture.emit(host, VeinGesture.ON_HOLD, 0, null); return true; }
        }
        if (s != null && !off) {
            if (s.steps && (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD || action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD)) {
                emit(s, ON_STEP, action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD ? 1 : -1);
                return true;
            }
            if (action == AccessibilityNodeInfo.ACTION_DISMISS) { int i = indexOf(s.actions, "escape"); if (i >= 0) { emit(s, ON_ACTION, i); return true; } }
            if (action >= ACT && action < ACT + s.actions.length) { emit(s, ON_ACTION, action - ACT); return true; }
            if (action >= INSIDE && action < INSIDE + 64 && s.one) {
                ArrayList<View> inside = new ArrayList<>();
                pressesIn(host, inside);
                int i = action - INSIDE;
                if (i < inside.size()) { View k = speaker(inside.get(i)); return k.performAccessibilityAction(AccessibilityNodeInfo.ACTION_CLICK, null); }
            }
        }
        if (action >= SWIPE && action < SWIPE + 64) return VeinGestureScroll.swipe(host, action - SWIPE);
        if (action == MOVE_BACK || action == MOVE_ON) return VeinGestureScroll.move(host, action == MOVE_ON ? 1 : -1);
        return super.performAccessibilityAction(host, action, args);
    }
    private static int indexOf(String[] all, String n) { for (int i = 0; i < all.length; i++) if (all[i].equals(n)) return i; return -1; }
    private static void emit(Said s, int code, float b) { Vein.event(s.view.get(), EV_CUSTOM, code, b, null); }
    static void reply(int request, int status) { Vein.reply(request, status, null); }

    // ---- After a batch: tags, linked views, live regions and what is modal

    private static void settle() {
        scheduled = false;
        try {
            for (Said s : new ArrayList<>(linked)) link(s);
            for (Said s : new ArrayList<>(live)) hear(s);
            panes();
            modal();
        } catch (RuntimeException e) { android.util.Log.w("vein", "access: " + e); }
        announced.clear();
        // What is there from the start is not news.
        begun = true;
    }

    static View tagged(long tag) {
        if (tag == 0) return null;
        WeakReference<View> w = tags.get(tag);
        View v = w == null ? null : w.get();
        if (v == null) { tags.remove(tag); return null; }
        Said s = said.get(v);
        return s != null && s.tag == tag && v.isAttachedToWindow() ? v : null;
    }

    /** The words of what explains it; the active item, read when it changed while TalkBack is on this view. */
    private static void link(Said s) {
        View v = s.view == null ? null : s.view.get();
        if (v == null) { linked.remove(s); return; }
        if (!v.isAttachedToWindow()) return;
        View about = tagged(s.aboutTag), active = tagged(s.active);
        String was = s.about;
        s.about = about == null ? "" : nameOf(about).toString();
        boolean moved = active != null && s.told != s.active;
        if (moved || s.active == 0) s.told = s.active;
        if (!was.equals(s.about)) changed(speaker(v));
        View w = speaker(v);
        if (!moved || !reading() || !(focusedNow.get() == w || w.isFocused())) return;
        Said a = of(active);
        String state = stateOf(active, a);
        ArrayList<CharSequence> all = new ArrayList<>();
        all.add(nameOf(active));
        all.add(state);
        say(join(all), true);
    }

    /** What a live region says now, and the news of it: what it did not say before. */
    private static void hear(Said s) {
        View v = s.view == null ? null : s.view.get();
        if (v == null) { live.remove(s); return; }
        if (!v.isAttachedToWindow() || gone(v)) return;
        for (View p = v; p != null; ) { if (hiddenHere(p)) return; ViewParent q = p.getParent(); p = q instanceof View ? (View) q : null; }
        boolean whole = s.live == LIVE_AUTO;
        ArrayList<CharSequence> now = new ArrayList<>();
        if (whole || s.label.length() > 0) {
            ArrayList<CharSequence> one = new ArrayList<>();
            one.add(nameOf(v)); one.add(s.value); one.add(moreOf(s));
            now.add(join(one));
        } else now = words(v);
        String all = join(now);
        String had = s.heard;
        if (all.equals(had)) return;
        s.heard = all;
        if (had == null && (!whole || !begun)) return;
        boolean urgent = s.live == LIVE_NOW || (whole && s.role == R_ALERT);
        ArrayList<CharSequence> fresh = new ArrayList<>();
        for (CharSequence w : now) {
            String t = w.toString();
            if (!t.isEmpty() && (had == null || !had.contains(t)) && !announced.contains(t)) fresh.add(t);
        }
        say(join(fresh), urgent);
    }

    /** Dialogs with a label are panes: TalkBack says when one comes and goes. */
    private static void panes() {
        for (java.util.Map.Entry<View, Said> e : new ArrayList<>(said.entrySet())) {
            View v = e.getKey();
            Said s = e.getValue();
            if (v == null) continue;
            boolean pane = in(s.role, b(R_DIALOG) | b(R_ALERT_DIALOG)) && s.label.length() > 0;
            if (pane) { if (!s.label.contentEquals(empty(v.getAccessibilityPaneTitle()) ? "" : v.getAccessibilityPaneTitle())) v.setAccessibilityPaneTitle(s.label); s.pane = true; }
            else if (s.pane) { v.setAccessibilityPaneTitle(null); s.pane = false; }
        }
    }

    // ---- Saying and moving TalkBack's focus

    /** Read aloud when a screen reader runs, after what runs now. An urgent one interrupts what is read. */
    static void say(String text, boolean urgent) {
        if (empty(text) || !on()) return;
        Vein.main.post(() -> {
            AccessibilityManager m = manager();
            if (m == null || !m.isEnabled()) return;
            if (urgent) m.interrupt();
            // From the window itself: the root may be left out behind a sheet.
            View r = Vein.activity != null ? Vein.activity.getWindow().getDecorView() : Vein.root;
            if (r != null) r.announceForAccessibility(text);
        });
    }

    /** `what`: 0 `announce` (text, urgent), 1 `access-focus` (the id, low and high). */
    static void call(int what, int request, byte[] bytes) {
        In r = new In(bytes);
        if (what == 0) {
            String text = r.s();
            boolean urgent = r.z();
            announced.add(text);
            schedule();
            say(text, urgent);
            reply(request, 0);
            return;
        }
        long tag = r.id();
        // Once this event's frame is on screen.
        Vein.main.post(() -> Vein.main.post(() -> {
            View v = tagged(tag);
            if (v != null) lookAt(v);
            reply(request, v == null ? 1 : 0);
        }));
    }
    /** TalkBack goes to the first element in `v`. */
    static void lookAt(View v) {
        View first = first(speaker(v));
        View to = first == null ? speaker(v) : first;
        VeinAccessScroll.reveal(to);
        to.performAccessibilityAction(AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS, null);
    }
    static View first(View v) {
        if (v == null || hiddenHere(v)) return null;
        if (isElement(v) || taps(v) || isNative(v) || !empty(textIn(v)) || !empty(v.getContentDescription())) return v;
        if (v instanceof ViewGroup) {
            ViewGroup g = (ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) { View f = first(g.getChildAt(i)); if (f != null) return f; }
        }
        return null;
    }

    // ---- What is modal: TalkBack stays in the sheet, window or overlay in front

    private static WeakReference<View> front = new WeakReference<>(null);
    /** Leaves out what is behind the overlay, sheet or window in front, and what leaves (A5's holders on their way out).
     *  Called after each batch, and by A5 when an overlay's or a sheet's modality changes. */
    static void modal() {
        View root = Vein.root;
        if (root == null) return;
        VeinNavLayer sheets = VeinNavLayer.sheets;
        int hide = View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS;
        boolean overlay = VeinNavOverlay.anyModal();
        View top = null;
        if (sheets != null) {
            for (int i = sheets.getChildCount() - 1; i >= 0 && top == null; i--) {
                View k = sheets.getChildAt(i);
                if (k instanceof VeinSheet && ((VeinSheet) k).modal()) top = k;
                else if (k instanceof VeinNavWindow && ((VeinNavWindow) k).open()) top = k;
            }
        }
        root.setImportantForAccessibility(overlay || top != null ? hide : View.IMPORTANT_FOR_ACCESSIBILITY_AUTO);
        if (sheets != null) {
            sheets.setImportantForAccessibility(overlay ? hide : View.IMPORTANT_FOR_ACCESSIBILITY_NO);
            boolean below = top != null;
            for (int i = sheets.getChildCount() - 1; i >= 0; i--) {
                View k = sheets.getChildAt(i);
                boolean leaves = (k instanceof VeinSheet && !((VeinSheet) k).open()) || (k instanceof VeinNavWindow && !((VeinNavWindow) k).open());
                boolean under = below && k != top && i < sheets.indexOfChild(top);
                k.setImportantForAccessibility(leaves || under ? hide : View.IMPORTANT_FOR_ACCESSIBILITY_AUTO);
            }
        }
        // A sheet or window that comes: TalkBack goes into it.
        View was = front.get();
        front = new WeakReference<>(top);
        if (top != null && top != was && reading()) {
            View in = top;
            Vein.main.post(() -> { if (in.isAttachedToWindow()) lookAt(in instanceof Vein.Holder ? ((Vein.Holder) in).inside() : in); });
        }
    }

    // ---- The source `assist`: VeinAccessAssist

    static void assist(int slot, boolean on) { VeinAccessAssist.source(slot, on); }

    /** A `Rect` of `v` in the window. */
    static Rect onWindow(View v) {
        int[] at = new int[2];
        v.getLocationInWindow(at);
        return new Rect(at[0], at[1], at[0] + v.getWidth(), at[1] + v.getHeight());
    }
}
