package io.github.atresnjo.vein;

import android.content.Context;
import android.os.Build;
import android.text.InputType;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewParent;
import android.view.WindowInsets;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Locale;
import java.util.WeakHashMap;

/**
 * The keyboard: how high the one on the screen stands (the source `mobile.keyboard`), the keys of a hardware keyboard
 * that nodes take (facets 4 and 400), and a box that is typed into by itself, with a pad of digits (facet 300).
 */
final class VeinFieldKeys {
    private VeinFieldKeys() {}

    static final int EV_CUSTOM = 16, ON_KEY = 2, ON_KEY_UP = 5000;

    private static View installed;
    /** Hears the root once it is there: the keyboard's height, and the focus moving to a box that is typed into. */
    private static void install() {
        if (Vein.root == null || installed == Vein.root) return;
        installed = Vein.root;
        View root = Vein.root;
        root.getViewTreeObserver().addOnGlobalLayoutListener(() -> measure(0));
        root.getViewTreeObserver().addOnGlobalFocusChangeListener((was, now) -> { if (now != null && typing(now)) show(now); });
        if (Build.VERSION.SDK_INT >= 30) Moving.install(root);
    }

    /** Another activity took over the views (VeinActivity): its root hears what the one before heard. */
    static void moved() { if (installed != null) install(); }

    // ---- The keyboard on the screen

    /** The tickets of the sources that hear it (`Vein.ticket`). */
    private static final ArrayList<Long> hearing = new ArrayList<>();
    /** Its height over the bottom of the window, in points. */
    private static float high = -1;

    static void listen(int slot) {
        install();
        stop(slot);
        long t = Vein.ticket(slot);
        hearing.add(t);
        measure(0);
        Vein.main.post(() -> { if (hearing.contains(t)) tell(t, Math.max(0, high), 0); });
    }
    static void stop(int slot) { hearing.removeIf(t -> (int) (long) t == slot); }

    /** The keyboard's height now, told when it changed; `secs` is how long it moves there. */
    static void measure(float secs) {
        if (Vein.root == null) return;
        WindowInsets in = Vein.root.getRootWindowInsets();
        if (in == null) return;
        int px;
        if (Build.VERSION.SDK_INT >= 30) px = in.getInsets(WindowInsets.Type.ime()).bottom;
        else px = in.getSystemWindowInsetBottom() > in.getStableInsetBottom() ? in.getSystemWindowInsetBottom() : 0;
        if (px > 0) px += Vein.above;
        float now = px / (Vein.density > 0 ? Vein.density : 1);
        if (now == high) return;
        high = now;
        for (long t : new ArrayList<>(hearing)) tell(t, now, secs);
    }
    private static void tell(long ticket, float height, float secs) {
        int h = Float.floatToIntBits(height), s = Float.floatToIntBits(secs);
        Vein.later(ticket, EV_CUSTOM, 0, 0, new byte[] {(byte) h, (byte) (h >> 8), (byte) (h >> 16), (byte) (h >> 24), (byte) s, (byte) (s >> 8), (byte) (s >> 16), (byte) (s >> 24)});
    }
    /** From Android 11: told where the keyboard goes as it begins to move, with how long it takes. */
    static final class Moving {
        static void install(View root) {
            if (Build.VERSION.SDK_INT < 30) return;
            root.setWindowInsetsAnimationCallback(new android.view.WindowInsetsAnimation.Callback(android.view.WindowInsetsAnimation.Callback.DISPATCH_MODE_CONTINUE_ON_SUBTREE) {
                @Override public WindowInsets onProgress(WindowInsets insets, java.util.List<android.view.WindowInsetsAnimation> running) { return insets; }
                @Override public android.view.WindowInsetsAnimation.Bounds onStart(android.view.WindowInsetsAnimation a, android.view.WindowInsetsAnimation.Bounds b) {
                    if ((a.getTypeMask() & WindowInsets.Type.ime()) != 0) measure(a.getDurationMillis() / 1000f);
                    return b;
                }
            });
        }
    }

    /** `blur`: nothing has the focus any more, and the keyboard goes away. */
    static void blur() {
        View f = Vein.activity == null ? null : Vein.activity.getCurrentFocus();
        if (f != null) f.clearFocus();
        InputMethodManager imm = Vein.context == null ? null : (InputMethodManager) Vein.context.getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null && Vein.root != null) imm.hideSoftInputFromWindow(Vein.root.getWindowToken(), 0);
    }
    private static void show(View v) {
        InputMethodManager imm = (InputMethodManager) v.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) v.post(() -> imm.showSoftInput(v, InputMethodManager.SHOW_IMPLICIT));
    }

    // ---- Keys of a hardware keyboard

    /** A node's chords, by the canonical chord, as it wrote them; and its slot. */
    private static final WeakHashMap<View, HashMap<String, String>> downs = new WeakHashMap<>(), ups = new WeakHashMap<>();
    private static final WeakHashMap<View, Integer> slots = new WeakHashMap<>();
    /** The chord each key held down was pressed as, for when it is let go. */
    private static final HashMap<Integer, String> held = new HashMap<>();
    /** Keys whose press a node took: their release is not the focused view's either. */
    private static final HashMap<Integer, Boolean> taken = new HashMap<>();

    /** Facet 4 (`up` false) or 400: the chords a node takes, `"up,down,cmd+k"`; null for none. */
    static void keys(View v, int slot, String list, boolean up) {
        if (v == null) return;
        install();
        WeakHashMap<View, HashMap<String, String>> all = up ? ups : downs;
        if (list == null || list.isEmpty()) all.remove(v);
        else {
            HashMap<String, String> m = new HashMap<>();
            for (String chord : list.split(",")) { String c = chord.trim(); if (!c.isEmpty()) m.put(canonical(c), c); }
            all.put(v, m);
        }
        slots.put(v, slot);
        VeinNavBack.update(); // a node that takes Escape takes the back gesture too, when nothing else does
    }
    /** The node in sight that takes Escape; null for none. Android's back is its Escape, last of all: as a key, from the
     *  view with the focus outwards, and with no focus there the outermost, so that a node deep in a page that only
     *  hears the key does not keep the back gesture from going back. */
    static View escaper() {
        View focus = Vein.activity == null ? null : Vein.activity.getCurrentFocus();
        for (View v = focus; v != null; v = up(v)) if (takesEscape(v)) return v;
        View best = null;
        int least = Integer.MAX_VALUE;
        for (View v : downs.keySet()) {
            if (!takesEscape(v)) continue;
            int d = 0;
            for (ViewParent p = v.getParent(); p != null; p = p.getParent()) d++;
            if (d < least) { least = d; best = v; }
        }
        return best;
    }
    private static boolean takesEscape(View v) {
        HashMap<String, String> m = v == null ? null : downs.get(v);
        return m != null && m.containsKey("esc") && v.getWindowToken() != null && v.isShown();
    }
    /** Escape for `v`, as a key would give it, and let go. The focus goes from what it was in, so that the next back
     *  goes further. */
    static void escape(View v) {
        HashMap<String, String> m = downs.get(v);
        if (m == null || !m.containsKey("esc")) return;
        emit(v, ON_KEY, m.get("esc"));
        HashMap<String, String> u = ups.get(v);
        if (u != null && u.containsKey("esc")) emit(v, ON_KEY_UP, u.get("esc"));
        View focus = Vein.activity == null ? null : Vein.activity.getCurrentFocus();
        if (focus != null && VeinGesture.within(focus, v)) blur();
    }
    /** `ctrl+alt+shift+cmd+key`, whatever order and words it was written in. */
    static String canonical(String chord) {
        if (chord.equals("text")) return chord;
        boolean ctrl = false, alt = false, shift = false, cmd = false;
        String key = "";
        String[] parts = chord.toLowerCase(Locale.ROOT).split("\\+", -1);
        for (int i = 0; i < parts.length; i++) {
            String p = parts[i];
            if (p.isEmpty() && i == parts.length - 1) { key = "+"; continue; }
            switch (p) {
                case "ctrl": case "control": ctrl = true; break;
                case "alt": case "option": case "opt": alt = true; break;
                case "shift": shift = true; break;
                case "cmd": case "command": case "meta": cmd = true; break;
                default: key = p;
            }
        }
        return (ctrl ? "ctrl+" : "") + (alt ? "alt+" : "") + (shift ? "shift+" : "") + (cmd ? "cmd+" : "") + key;
    }
    private static String named(KeyEvent e) {
        switch (e.getKeyCode()) {
            case KeyEvent.KEYCODE_DPAD_UP: return "up";
            case KeyEvent.KEYCODE_DPAD_DOWN: return "down";
            case KeyEvent.KEYCODE_DPAD_LEFT: return "left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "right";
            case KeyEvent.KEYCODE_ENTER: case KeyEvent.KEYCODE_NUMPAD_ENTER: return "return";
            case KeyEvent.KEYCODE_SPACE: return "space";
            case KeyEvent.KEYCODE_ESCAPE: return "esc";
            case KeyEvent.KEYCODE_TAB: return "tab";
            case KeyEvent.KEYCODE_DEL: return "delete";
            case KeyEvent.KEYCODE_FORWARD_DEL: return "forward";
            case KeyEvent.KEYCODE_MOVE_HOME: return "home";
            case KeyEvent.KEYCODE_MOVE_END: return "end";
            case KeyEvent.KEYCODE_PAGE_UP: return "pageup";
            case KeyEvent.KEYCODE_PAGE_DOWN: return "pagedown";
            default:
                if (e.getKeyCode() >= KeyEvent.KEYCODE_F1 && e.getKeyCode() <= KeyEvent.KEYCODE_F12) return "f" + (e.getKeyCode() - KeyEvent.KEYCODE_F1 + 1);
                int c = e.getUnicodeChar(0);
                return c > 0 ? new String(Character.toChars(Character.toLowerCase(c))) : null;
        }
    }
    private static String chord(KeyEvent e, String key) {
        return (e.isCtrlPressed() ? "ctrl+" : "") + (e.isAltPressed() ? "alt+" : "") + (e.isShiftPressed() ? "shift+" : "") + (e.isMetaPressed() ? "cmd+" : "") + key;
    }
    /** Keys a field types or moves through itself: its letters, the arrows along its line, deleting, Return, its shortcuts. */
    private static boolean fields(KeyEvent e, String key, EditText field) {
        if (e.isCtrlPressed() || e.isMetaPressed()) return "a".equals(key) || "c".equals(key) || "v".equals(key) || "x".equals(key) || "z".equals(key) || "y".equals(key);
        switch (key) {
            case "left": case "right": case "delete": case "forward": case "home": case "end": case "space": case "return": return true;
            case "up": case "down": return field instanceof VeinArea;
            default: return key.length() <= 2 && e.getUnicodeChar() != 0;
        }
    }
    private static View up(View v) { ViewParent p = v.getParent(); return p instanceof View ? (View) p : null; }
    private static void emit(View v, int code, String said) {
        if (slots.containsKey(v)) Vein.event(v, EV_CUSTOM, code, 0, VeinTextSet.utf8(said));
    }

    /** A view of another part that types and moves by itself, as A9's editors and terminal: the keys it keeps go to it
     *  before the nodes around it, as a field's do. */
    interface Editor { boolean keeps(KeyEvent e); }

    /** Every key of the activity, before the view with the focus; true when a node took it. */
    static boolean key(KeyEvent e) {
        if (downs.isEmpty() && ups.isEmpty()) return false;
        View focus = Vein.activity == null ? null : Vein.activity.getCurrentFocus();
        if (focus == null) return false;
        String key = named(e);
        if (key == null) return false;
        String chord = chord(e, key);
        if (e.getAction() == KeyEvent.ACTION_UP) {
            String was = held.remove(e.getKeyCode());
            if (was == null) return taken.remove(e.getKeyCode()) != null;
            for (View v = focus; v != null; v = up(v)) {
                HashMap<String, String> m = ups.get(v);
                if (m != null && m.containsKey(was)) { emit(v, ON_KEY_UP, m.get(was)); return true; }
            }
            return taken.remove(e.getKeyCode()) != null;
        }
        if (e.getAction() != KeyEvent.ACTION_DOWN) return false;
        if (e.getRepeatCount() == 0) held.put(e.getKeyCode(), chord);
        boolean typed = !e.isCtrlPressed() && !e.isAltPressed() && !e.isMetaPressed() && e.getUnicodeChar() != 0 && key.length() <= 2;
        if (focus instanceof EditText && fields(e, key, (EditText) focus)) return false;
        if (focus instanceof Editor && ((Editor) focus).keeps(e)) return false;
        for (View v = focus; v != null; v = up(v)) {
            HashMap<String, String> m = downs.get(v);
            if (m == null) continue;
            if (m.containsKey(chord)) { emit(v, ON_KEY, m.get(chord)); taken.put(e.getKeyCode(), true); return true; }
            if (typed && m.containsKey("text") && !(focus instanceof EditText)) {
                emit(v, ON_KEY, "text:" + new String(Character.toChars(e.getUnicodeChar())));
                taken.put(e.getKeyCode(), true);
                return true;
            }
        }
        return false;
    }

    // ---- A box typed into by itself

    private static final WeakHashMap<View, Boolean> pads = new WeakHashMap<>();
    /** Facet 300: the box's keyboard is a pad of digits. */
    static void pad(View v, boolean on) { if (v != null) { if (on) pads.put(v, true); else pads.remove(v); } }
    /** A box that takes `text` and `delete` is typed into, so it brings up the keyboard on the screen. */
    static boolean typing(View v) {
        HashMap<String, String> m = downs.get(v);
        return m != null && m.containsKey("text") && m.containsKey("delete");
    }
    /** The connection of such a box: what is typed reaches it as its keys, `text:` and the characters, and `delete`. */
    static InputConnection connect(View v, EditorInfo info) {
        if (!typing(v)) return null;
        info.inputType = pads.containsKey(v) ? InputType.TYPE_CLASS_NUMBER : InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        info.imeOptions = EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
        return new BaseInputConnection(v, false) {
            @Override public boolean commitText(CharSequence t, int at) {
                if (t == null || t.length() == 0) return true;
                if ("\n".contentEquals(t)) { bound(v, "return"); return true; }
                emitTo(v, "text:" + t);
                return true;
            }
            @Override public boolean setComposingText(CharSequence t, int at) { return true; }
            @Override public boolean deleteSurroundingText(int before, int after) {
                for (int i = 0; i < Math.max(1, before); i++) emitTo(v, "delete");
                return true;
            }
            @Override public boolean sendKeyEvent(KeyEvent e) {
                if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
                String k = named(e);
                if ("delete".equals(k)) emitTo(v, "delete");
                else if (k != null && k.length() > 2) bound(v, k);
                else if (e.getUnicodeChar() != 0) emitTo(v, "text:" + new String(Character.toChars(e.getUnicodeChar())));
                return true;
            }
            @Override public boolean performEditorAction(int action) { bound(v, "return"); return true; }
        };
    }
    private static void emitTo(View v, String said) {
        HashMap<String, String> m = downs.get(v);
        if (m == null) return;
        emit(v, ON_KEY, said.startsWith("text:") ? said : m.containsKey(said) ? m.get(said) : said);
    }
    private static void bound(View v, String key) {
        HashMap<String, String> m = downs.get(v);
        if (m != null && m.containsKey(key)) emit(v, ON_KEY, m.get(key));
    }
}
