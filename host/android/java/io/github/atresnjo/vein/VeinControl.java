package io.github.atresnjo.vein;

import android.content.Context;
import android.content.pm.ActivityInfo;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.content.res.TypedArray;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.view.ContextThemeWrapper;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.InputMethodManager;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Set;
import java.util.WeakHashMap;

/**
 * A system control of a node: a view of its own that holds the system's widget, `inner`, made on a context in the
 * system's own theme (DeviceDefault, light or dark, with the user's colors on Android 12 and later). When the look
 * turns light or dark the widget is made anew and shown again, since Android resolves a theme's colors only once.
 * It shows the value the app gives it; what the user does is told to the app, and the control goes back to the
 * app's value until the app says otherwise.
 */
public abstract class VeinControl extends ViewGroup implements Vein.Painted, VeinControlLook, VeinGestureEdges.Sideways {
    static final int EV_TAP = 2, EV_TOGGLE = 4, EV_PICK = 5, EV_CUSTOM = 16;
    static final int ON_PRESS = 4200, ON_CHOOSE = 4201, ON_VALUE = 4202, ON_TEXT = 4203, ON_SUBMIT = 4204, ON_TOKENS = 4205,
        ON_REFRESH = 4206, ON_SLIDE = 1100;

    final int slot;
    View inner;
    /** True while the host shows what the app said: the widget's listeners keep quiet. */
    boolean quiet;
    /** The color the app gave the control, for both looks; 0 is the system's own. */
    int tintLight, tintDark;
    private boolean tinted;
    private int made = -1;
    /** The entries of its menu, and the titles of a control that shows several. */
    final VeinControlMenu menu = new VeinControlMenu();
    final ArrayList<Title> items = new ArrayList<>();
    private final GradientDrawable fill = new GradientDrawable(), edge = new GradientDrawable();

    VeinControl(Context c, int slot) {
        super(c);
        this.slot = slot;
        setClipChildren(false);
        setClipToPadding(false);
        looks(this);
        VeinGesture.attach(); // the window's touches end what `took` claimed
        VeinGestureEdges.keep(this, VeinGestureEdges.OWN, true);
    }

    /** The system's widget in the look of now. */
    abstract View build(Context c);
    /** Shows on `inner` what the app said last. */
    void show() {}

    /** Makes the widget anew and shows what the app said. */
    final void ready() {
        if (inner != null) removeView(inner);
        hush(() -> inner = build(themed()));
        made = generation;
        if (inner != null) { addView(inner); VeinAccess.adopt(inner); }
        hush(this::show);
        requestLayout();
        if (getWidth() > 0) { measure(MeasureSpec.makeMeasureSpec(getWidth(), MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(getHeight(), MeasureSpec.EXACTLY)); layout(getLeft(), getTop(), getRight(), getBottom()); }
    }
    @Override public final void look() { if (made != generation) ready(); }
    /** Takes the color the app gave. */
    final void tint(int light, int dark) { tintLight = light; tintDark = dark; }
    final int tint() { return pick(tintLight, tintDark); }
    /** Shows what the app said now. A widget that loses the app's color is made anew: it has its own again. */
    final void again() {
        boolean now = tintLight != 0 || tintDark != 0;
        boolean lost = tinted && !now;
        tinted = now;
        if (inner == null || lost) ready(); else { hush(this::show); requestLayout(); }
    }
    /** Runs `r` with the listeners quiet. */
    final void hush(Runnable r) {
        boolean was = quiet;
        quiet = true;
        try { r.run(); } finally { quiet = was; }
    }

    // ---- The focus: a control gives it to its field, which opens the keyboard, or to its widget.

    /** What is typed in, or null. */
    View field() { return null; }
    @Override public void setFocusableInTouchMode(boolean on) {}
    @Override public boolean requestFocus(int direction, android.graphics.Rect from) {
        View f = field();
        if (f == null) {
            if (inner == null) return false;
            inner.setFocusableInTouchMode(true);
            return inner.requestFocus(direction, from);
        }
        boolean took = f.requestFocus(direction, from);
        if (took) f.post(() -> { InputMethodManager m = keys(); if (m != null && f.hasFocus()) m.showSoftInput(f, InputMethodManager.SHOW_IMPLICIT); });
        return took;
    }
    static InputMethodManager keys() { return (InputMethodManager) Vein.context.getSystemService(Context.INPUT_METHOD_SERVICE); }
    /** Gives up the focus and puts the keyboard away. */
    static void leave(View field) {
        field.clearFocus();
        InputMethodManager m = keys();
        if (m != null) m.hideSoftInputFromWindow(field.getWindowToken(), 0);
    }

    // ---- A finger: scroll views, sheets and containers that drag leave a control the ways it drags itself

    /** Which ways a finger that goes down at `x`, `y` drags something of the control: 1 sideways, 2 up and down. */
    int drags(float x, float y) { return 0; }
    @Override public final boolean sideways() { return isEnabled() && (drags(getWidth() / 2f, getHeight() / 2f) & 1) != 0; }
    private boolean downing;
    private int claimed;
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        boolean down = e.getActionMasked() == MotionEvent.ACTION_DOWN;
        if (down) { claimed = isEnabled() ? drags(e.getX(), e.getY()) : 0; downing = true; }
        boolean took;
        try { took = super.dispatchTouchEvent(e); } finally { downing = false; }
        if (took && down) VeinGesture.took(this, claimed);
        return took;
    }
    /** A widget that keeps every way of the finger as it goes down (a NumberPicker does) keeps only the ways it drags:
     *  the others stay with the scroll views, rows and sheets around it, which ask `VeinGesture.claims`. */
    @Override public void requestDisallowInterceptTouchEvent(boolean on) {
        if (on && downing && claimed != 0) return;
        super.requestDisallowInterceptTouchEvent(on);
    }

    // ---- Layout: the frame is the host's; the widget fills it unless `lay` says otherwise.

    @Override protected void onMeasure(int ws, int hs) {
        int w = MeasureSpec.getSize(ws), h = MeasureSpec.getSize(hs);
        setMeasuredDimension(w, h);
        for (int i = 0; i < getChildCount(); i++) measureKid(getChildAt(i), w, h);
    }
    /** How a child is measured in a frame of `w` by `h`. */
    void measureKid(View k, int w, int h) { k.measure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY)); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { lay(r - l, b - t); }
    void lay(int w, int h) { if (inner != null) inner.layout(0, 0, w, h); }
    @Override public boolean shouldDelayChildPressedState() { return false; }

    /** The natural size in pixels for at most `maxW`, the width in the upper half: what the host's layout asks. */
    long fit(int maxW) {
        if (inner == null) return 0;
        inner.measure(MeasureSpec.makeMeasureSpec(Math.max(1, maxW), MeasureSpec.AT_MOST), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
        return pack(inner.getMeasuredWidth(), inner.getMeasuredHeight());
    }
    static long pack(float w, float h) { return ((long) Float.floatToIntBits(w) << 32) | (Float.floatToIntBits(h) & 0xFFFFFFFFL); }
    /**
     * `fit` of a control in points, for the host. A pixel is added to the width: the host rounds each edge of a frame by
     * itself, and a text one pixel short would end in dots.
     */
    static long fitted(View v, int maxW) {
        if (!(v instanceof VeinControl)) return 0;
        stale();
        ((VeinControl) v).look();
        long px = ((VeinControl) v).fit(maxW);
        float w = Float.intBitsToFloat((int) (px >>> 32)), h = Float.intBitsToFloat((int) px), d = Vein.density;
        return pack(w > 0 ? Math.min(w + 1, maxW) / d : 0, h / d);
    }

    /** OP_PAINT of the node: a fill, a border and corners around the widget. Controls that the paint changes say so. */
    @Override public void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) {
        VeinBox.decorate(this, fill, edge, bg, border, borderPx, radiusPx, flags & Vein.F_SHADOW);
    }

    // ---- Lists: the host hands them over one by one, before it sets the control

    /** A title taken apart: `"symbol|Title"` or `"symbol#Label|"`, whose label is what is read out for a symbol alone. */
    static final class Title {
        final String symbol, label, text;
        Title(String symbol, String label, String text) { this.symbol = some(symbol); this.label = some(label); this.text = some(text); }
        /** What is read out for it. */
        String said() { return label.isEmpty() ? text : label; }
        @Override public boolean equals(Object o) {
            return o instanceof Title && ((Title) o).symbol.equals(symbol) && ((Title) o).label.equals(label) && ((Title) o).text.equals(text);
        }
        @Override public int hashCode() { return text.hashCode() * 31 + symbol.hashCode(); }
    }
    static String some(String s) { return s == null ? "" : s; }
    /** The titles begin anew: `n` of them follow. */
    static void items(View v, int n) { ArrayList<Title> all = ((VeinControl) v).items; all.clear(); all.ensureCapacity(n); }
    static void item(View v, String symbol, String label, String text) { ((VeinControl) v).items.add(new Title(symbol, label, text)); }
    /** The entries of a menu, as native/native.blood wrote them. */
    static void menu(View v, byte[] entries) { if (v instanceof VeinControlHeld) ((VeinControlHeld) v).entries = entries; else ((VeinControl) v).menu.all = entries; }

    // ---- Telling the app

    /** EV_CUSTOM of the node: `code` is an ON_* of native/native.blood. */
    final void emit(int code, float b, byte[] body) { if (!quiet) Vein.event(this, EV_CUSTOM, code, b, body); }
    /** An event of a node of a kind of its own: EV_TAP, EV_TOGGLE, EV_PICK. A dialog, a menu or a repeat that outlives
     *  the node tells nothing (`Vein.event`). */
    final void tell(int kind, float a) { if (!quiet) Vein.event(this, kind, a, 0, null); }

    /** Little-endian words. */
    static byte[] words(int... w) {
        byte[] b = new byte[w.length * 4];
        for (int i = 0; i < w.length; i++) for (int k = 0; k < 4; k++) b[i * 4 + k] = (byte) (w[i] >>> (8 * k));
        return b;
    }
    static byte[] utf8(CharSequence s) { return s == null ? new byte[0] : s.toString().getBytes(StandardCharsets.UTF_8); }
    /** A count and the texts, each its length and its bytes padded to four, as native.strs_of reads them. */
    static byte[] strs(List<String> all) {
        int n = 4;
        byte[][] each = new byte[all.size()][];
        for (int i = 0; i < each.length; i++) { each[i] = utf8(all.get(i)); n += 4 + ((each[i].length + 3) & ~3); }
        byte[] b = new byte[n];
        put(b, 0, all.size());
        int at = 4;
        for (byte[] e : each) { put(b, at, e.length); System.arraycopy(e, 0, b, at + 4, e.length); at += 4 + ((e.length + 3) & ~3); }
        return b;
    }
    private static void put(byte[] b, int at, int v) { for (int k = 0; k < 4; k++) b[at + k] = (byte) (v >>> (8 * k)); }

    // ---- The look

    /** The look everything is made for: `was` as the system describes it, and how often it has changed. */
    private static Configuration was;
    private static Context base;
    private static boolean night;
    static int generation;
    private static Context themed;
    private static final Set<VeinControlLook> LIVE = Collections.newSetFromMap(new WeakHashMap<>());
    /** What changes without another look: the device turned, a window of another size, a keyboard came. `diff` also
     *  sets two bits Android hides, the window's bounds (0x20000000) and the assets' paths (0x80000000), at each turn. */
    private static final int SAME = ActivityInfo.CONFIG_ORIENTATION | ActivityInfo.CONFIG_SCREEN_SIZE | ActivityInfo.CONFIG_SMALLEST_SCREEN_SIZE
        | ActivityInfo.CONFIG_SCREEN_LAYOUT | ActivityInfo.CONFIG_KEYBOARD | ActivityInfo.CONFIG_KEYBOARD_HIDDEN | ActivityInfo.CONFIG_NAVIGATION
        | ActivityInfo.CONFIG_MCC | ActivityInfo.CONFIG_MNC | ActivityInfo.CONFIG_TOUCHSCREEN | 0x20000000 | 0x80000000;

    /** Tells `l` when the look changes, for as long as it lives. */
    static void looks(VeinControlLook l) { LIVE.add(l); }
    /**
     * Whether the look changed since things were made: light or dark, by the system or by the app's own choice, the
     * language, the size of text, the user's colors. Everything is then made anew a moment later; what is measured before
     * that is made anew at once. The activity asks when its configuration changes.
     */
    static boolean stale() {
        if (Vein.context == null) return false;
        Configuration now = Vein.context.getResources().getConfiguration();
        boolean dark = VeinNav.dark();
        if (was != null && dark == night && base == Vein.context.getBaseContext() && (was.diff(now) & ~SAME) == 0) return false;
        boolean first = was == null;
        was = new Configuration(now);
        base = Vein.context.getBaseContext();
        night = dark;
        themed = null;
        if (first) return true;
        generation++;
        Vein.main.post(() -> { for (VeinControlLook l : LIVE.toArray(new VeinControlLook[0])) if (l != null) l.look(); });
        return true;
    }
    /** Whether the system is dark now. */
    static boolean night() { stale(); return night; }

    /** Of a pair of colors from the host, the one for the look of now; 0 is none. */
    static int pick(int light, int dark) { return night() ? dark : light; }

    /**
     * A context in the system's theme for the look of now: DeviceDefault, whose accent is the user's own color on
     * Android 12 and later. Its resources are those of the night or the day, whatever the activity's are.
     */
    static Context themed() {
        boolean dark = night();
        if (themed != null) return themed;
        ContextThemeWrapper w = new ContextThemeWrapper(Vein.context, dark ? android.R.style.Theme_DeviceDefault : android.R.style.Theme_DeviceDefault_Light);
        Configuration o = new Configuration();
        o.uiMode = (Vein.context.getResources().getConfiguration().uiMode & ~Configuration.UI_MODE_NIGHT_MASK)
            | (dark ? Configuration.UI_MODE_NIGHT_YES : Configuration.UI_MODE_NIGHT_NO);
        w.applyOverrideConfiguration(o);
        themed = w;
        return w;
    }
    /** A color of the theme. */
    static int attr(Context c, int attr, int otherwise) {
        TypedArray a = c.obtainStyledAttributes(new int[] { attr });
        try { return a.getColor(0, otherwise); } finally { a.recycle(); }
    }
    static ColorStateList attrList(Context c, int attr) {
        TypedArray a = c.obtainStyledAttributes(new int[] { attr });
        try { return a.getColorStateList(0); } finally { a.recycle(); }
    }
    static Drawable attrDrawable(Context c, int attr) {
        TypedArray a = c.obtainStyledAttributes(new int[] { attr });
        try { return a.getDrawable(0); } finally { a.recycle(); }
    }
    static int accent(Context c) { return attr(c, android.R.attr.colorAccent, night() ? 0xFFD0BCFF : 0xFF6750A4); }
    static int error(Context c) { return attr(c, android.R.attr.colorError, night() ? 0xFFF2B8B5 : 0xFFB3261E); }
    static int label(Context c) { return attr(c, android.R.attr.textColorPrimary, night() ? 0xFFE6E1E5 : 0xFF1C1B1F); }
    static int secondary(Context c) { return attr(c, android.R.attr.textColorSecondary, night() ? 0xFFCAC4D0 : 0xFF49454F); }
    /** A color of the user's own palette on Android 12 and later, else `otherwise`. */
    static int own(int res, int otherwise) {
        if (Build.VERSION.SDK_INT < 31) return otherwise;
        try { return Vein.context.getResources().getColor(res, null); } catch (RuntimeException e) { return otherwise; }
    }
    static int alpha(int color, float a) { return (Math.round(((color >>> 24) & 255) * a) << 24) | (color & 0xFFFFFF); }
    /** Black or white, whichever is read better on `color`. */
    static int on(int color) {
        float l = 0.2126f * ((color >> 16) & 255) + 0.7152f * ((color >> 8) & 255) + 0.0722f * (color & 255);
        return l < 153 ? 0xFFFFFFFF : 0xE6000000;
    }
    /** What a chosen part is filled with, and what stands on it: Material's secondary container. */
    static int chosen() { return own(night() ? android.R.color.system_accent2_700 : android.R.color.system_accent2_100, night() ? 0xFF4A4458 : 0xFFE8DEF8); }
    static int onChosen() { return own(night() ? android.R.color.system_accent2_100 : android.R.color.system_accent2_900, night() ? 0xFFE8DEF8 : 0xFF1D192B); }
    /** The states of a control that is on or off in the app's color. */
    static ColorStateList states(int on, int off) {
        return new ColorStateList(new int[][] { { -android.R.attr.state_enabled }, { android.R.attr.state_checked }, {} }, new int[] { alpha(off, 0.38f), on, off });
    }
    static GradientDrawable round(int color, float radiusPx) { GradientDrawable g = new GradientDrawable(); g.setColor(color); g.setCornerRadius(radiusPx); return g; }
    static float dp(float points) { return points * Vein.density; }
    static int px(float points) { return Math.round(points * Vein.density); }
    /** The size of text in pixels of `sp` scaled points. */
    static float sp(Context c, float sp) { return sp * c.getResources().getDisplayMetrics().scaledDensity; }

    // ---- Symbols

    /** What draws a symbol by its name in SF Symbols: A3's `VeinImageSymbol`. */
    public interface Symbols { Drawable symbol(Context c, String name, float sizePx); }
    public static Symbols symbols = (c, name, sizePx) -> VeinImageSymbol.sized(name, sizePx, 0xFF000000);

    /** Whether somebody draws the symbol: a control whose symbol nobody draws shows its label instead. */
    static boolean drawn(String name) {
        return !name.isEmpty() && (VeinControlIcon.kindOf(name) != 0 || VeinNavIcons.of(name) != 0 || (symbols != null && symbols.symbol(themed(), name, 24) != null));
    }
    /** The symbol `name` in `color`, `sizePx` high, or null when nobody draws it. */
    static Drawable symbol(Context c, String name, float sizePx, int color) {
        if (name == null || name.isEmpty()) return null;
        Drawable d = symbols == null ? null : symbols.symbol(c, name, sizePx);
        if (d == null) d = VeinControlIcon.named(name, sizePx);
        if (d == null) d = VeinNavIcons.named(name, color);
        if (d == null) return null;
        d = d.mutate();
        if (d.getBounds().isEmpty()) d.setBounds(0, 0, Math.round(sizePx), Math.round(sizePx));
        d.setTint(color);
        return d;
    }
}
