package io.github.atresnjo.vein;

import android.app.AlertDialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.TypefaceSpan;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewOutlineProvider;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import java.util.ArrayList;

/**
 * The system's buttons: Material's buttons of the device's own theme, filled, tonal, outlined by the theme or
 * borderless as the look says. The same class shows a button with a menu (a split button), a pop-up button (the
 * system's spinner look, which opens a menu with the chosen entry checked), a pull-down button, a path, a font
 * picker, and the plain button of `View.button`.
 */
public final class VeinControlButton extends VeinControl {
    static final int F_PRIMARY = 8;
    static final int BUTTON = 0, SPLIT = 1, POPUP = 2, PULLDOWN = 3, PATH = 4, KIND = 5, FONT = 6;
    static final int B_DESTRUCTIVE = 1, B_LOADING = 2, B_DISABLED = 4, B_TOGGLE = 32, B_ON = 64;
    static final int PUSH = 0, BORDERED = 1, PROMINENT = 2, TINTED = 3, PLAIN = 4, GLASS = 5, HELP = 6, DISCLOSURE = 7, CIRCLE = 8, TOOLBAR = 9;

    final int mode;
    private int look, size = 2, flags;
    private Title title = new Title("", "", "");
    /** Of `View.button`: the text's size in pixels, its weight and color, and whether it is the primary button. */
    private float textPx;
    private int weight, fgLight, fgDark, bg;
    private boolean primary, enabled = true;
    private String path = "", family = "";
    private float fontSize;
    private ProgressBar spin;
    /** The widget's own colors, before the app's. */
    private ColorStateList ownText, ownFill;
    private View arrow;
    private int built = -1;

    private VeinControlButton(Context c, int mode, int slot) { super(c, slot); this.mode = mode; }

    /** A button of `mode` for the node `slot`. */
    public static View make(int mode, int slot) {
        VeinControlButton b = new VeinControlButton(Vein.context, mode, slot);
        b.ready();
        return b;
    }

    // ---- What the host says

    /** button_args: the look, the size, the flags B_*, the tint for both looks, and the title split into its symbol, the label read for a symbol alone, and its text. */
    public void set(int look, int size, int flags, int tintLight, int tintDark, String symbol, String label, String title) {
        this.look = look; this.size = size; this.flags = flags; this.title = new Title(symbol, label, title);
        tint(tintLight, tintDark);
        renew();
    }
    /** A pop-up button: the entries are there by now, and one is chosen. */
    public void popup(int chosen, int look, int size, int flags, int tintLight, int tintDark) { menu.chosen = chosen; set(look, size, flags, tintLight, tintDark, "", "", ""); }
    public void path(int size, boolean off, int tintLight, int tintDark, String path) { this.path = some(path); set(PLAIN, size, off ? B_DISABLED : 0, tintLight, tintDark, "", "", ""); }
    public void font(int size, boolean off, int tintLight, int tintDark, String family, float points) {
        this.family = some(family); fontSize = points;
        set(PUSH, size, off ? B_DISABLED : 0, tintLight, tintDark, "", "", "");
    }
    /** `View.button`'s title, its text's size, weight and color. */
    public void titled(String symbol, String label, String title, float sizePx, int weight, int fgLight, int fgDark) {
        this.title = new Title(symbol, label, title); textPx = sizePx; this.weight = weight; this.fgLight = fgLight; this.fgDark = fgDark;
        renew();
    }
    /** `View.button`'s OP_VALUE: whether it can be pressed. */
    public void enable(boolean on) { enabled = on; renew(); }
    /** `View.button`'s OP_PAINT: a fill makes it a tonal button, F_PRIMARY a filled one, neither a borderless one. */
    @Override public void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) {
        if (mode != KIND) { super.paint(bg, hover, border, borderPx, radiusPx, flags); return; }
        this.bg = bg;
        primary = (flags & F_PRIMARY) != 0;
        renew();
    }

    private void renew() { if (key() != built) ready(); else { hush(this::show); requestLayout(); } }

    // ---- The widget

    /** The look as it is drawn: what decides the widget's style. */
    private int shown() {
        if (mode == KIND) return primary ? PROMINENT : bg != 0 ? TINTED : PLAIN;
        if (mode == PATH) return PLAIN;
        if (mode == FONT) return PUSH;
        if ((flags & B_TOGGLE) != 0 && (flags & B_ON) != 0) return look == PUSH || look == BORDERED || look == GLASS || look == TINTED ? PROMINENT : TINTED;
        return look;
    }
    private boolean alone() {
        if (mode == POPUP || mode == PATH || mode == FONT) return false;
        return (look == HELP && mode != KIND) || (title.text.isEmpty() && drawn(title.symbol));
    }
    private int key() { return shown() * 4 + (alone() ? 1 : 0) + (mode == POPUP && popupLike() ? 2 : 0); }
    private boolean popupLike() { int l = look; return l == PUSH || l == BORDERED || l == GLASS; }

    private static int styleOf(int look) {
        switch (look) {
            case PROMINENT: return android.R.style.Widget_Material_Button_Colored;
            case PLAIN: case HELP: case DISCLOSURE: case TOOLBAR: return android.R.style.Widget_Material_Button_Borderless_Colored;
            default: return 0;
        }
    }

    @Override View build(Context c) {
        built = key();
        arrow = null;
        if (spin != null) { removeView(spin); spin = null; }
        View main = widget(c);
        ownText = main instanceof TextView ? ((TextView) main).getTextColors() : null;
        ownFill = main.getBackgroundTintList();
        if (mode != SPLIT) return main;
        LinearLayout row = new LinearLayout(c);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.addView(main, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        ImageButton more = image(c, shown());
        more.setOnClickListener(v -> openMenu(v));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(px(44), LinearLayout.LayoutParams.MATCH_PARENT);
        p.setMarginStart(px(2));
        row.addView(more, p);
        arrow = more;
        main.setOnLongClickListener(v -> { openMenu(v); return true; });
        return row;
    }

    private View widget(Context c) {
        int l = shown();
        if (mode == POPUP && popupLike()) {
            TextView t = new TextView(c, null, android.R.attr.spinnerStyle);
            t.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
            t.setSingleLine(true);
            t.setEllipsize(TextUtils.TruncateAt.END);
            t.setTextColor(attrList(c, android.R.attr.textColorPrimary));
            t.setOnClickListener(v -> openMenu(v));
            return t;
        }
        View b = alone() ? image(c, l) : text(c, l);
        // Flat, as Material's buttons are now: a shadow would show through a fill that is not solid.
        b.setStateListAnimator(null);
        b.setElevation(0);
        b.setOnClickListener(v -> pressed(v));
        if (l == CIRCLE) {
            b.setOutlineProvider(new ViewOutlineProvider() {
                @Override public void getOutline(View v, Outline o) { int d = Math.min(v.getWidth(), v.getHeight()); o.setOval((v.getWidth() - d) / 2, (v.getHeight() - d) / 2, (v.getWidth() + d) / 2, (v.getHeight() + d) / 2); }
            });
            b.setClipToOutline(true);
        }
        return b;
    }
    private static Button text(Context c, int look) {
        int style = styleOf(look);
        Button b = style == 0 ? new Button(c) : new Button(c, null, 0, style);
        b.setAllCaps(false);
        b.setSingleLine(true);
        b.setEllipsize(TextUtils.TruncateAt.END);
        return b;
    }
    private static ImageButton image(Context c, int look) {
        int style = styleOf(look);
        ImageButton b;
        if (style == android.R.style.Widget_Material_Button_Borderless_Colored) {
            b = new ImageButton(c, null, 0, 0);
            b.setBackground(attrDrawable(c, android.R.attr.selectableItemBackgroundBorderless));
        } else b = style == 0 ? new ImageButton(c, null, android.R.attr.buttonStyle) : new ImageButton(c, null, 0, style);
        b.setScaleType(android.widget.ImageView.ScaleType.CENTER);
        return b;
    }

    /** Text sizes and least heights of the system's sizes, mini to extra large. */
    private static final float[] TEXT = { 12, 13, 14, 16, 18 }, TALL = { 32, 40, 48, 56, 64 };

    @Override void show() {
        View w = mode == SPLIT && inner instanceof LinearLayout ? ((LinearLayout) inner).getChildAt(0) : inner;
        if (w == null) return;
        Context c = w.getContext();
        int l = shown();
        int at = Math.max(0, Math.min(4, size));
        boolean off = mode == KIND ? !enabled : (flags & (B_DISABLED | B_LOADING)) != 0;
        int tint = pick(tintLight, tintDark);
        boolean red = (flags & B_DESTRUCTIVE) != 0;
        String text = title.text, sym = title.symbol, label = title.label;
        if (text.isEmpty() && !(w instanceof ImageButton)) text = label; // nobody draws its symbol
        if (l == HELP && mode != KIND) { sym = "questionmark.circle"; if (label.isEmpty()) label = text; }
        if (mode == POPUP) { String[] t = VeinNavItem.parts(menu.title(menu.chosen)); sym = t[0]; text = t[1].isEmpty() ? t[2] : t[1]; }
        if (mode == PATH) { String last = last(path); text = last.isEmpty() ? path : last; sym = "folder"; }
        if (mode == FONT) { text = family.isEmpty() ? "Font" : family; sym = family.isEmpty() ? "textformat" : ""; }

        // Colors: what the look fills, and the text on it.
        ColorStateList fg = ownText, paint = ownFill;
        if (mode == KIND) {
            int k = pick(fgLight, fgDark);
            if (bg != 0 && l != PLAIN) paint = ColorStateList.valueOf(bg);
            if (k != 0) fg = ColorStateList.valueOf(k);
        } else if (l == PROMINENT) {
            if (red || tint != 0) { int k = red ? error(c) : tint; paint = ColorStateList.valueOf(off ? alpha(k, 0.38f) : k); fg = ColorStateList.valueOf(on(k)); }
        } else if (l == TINTED) {
            int base = red ? error(c) : tint != 0 ? tint : accent(c);
            paint = ColorStateList.valueOf(alpha(base, 0.18f));
            fg = ColorStateList.valueOf(base);
        } else if (red) fg = ColorStateList.valueOf(error(c));
        else if (tint != 0) fg = ColorStateList.valueOf(tint);
        if (fg != null && off && fg != ownText) fg = ColorStateList.valueOf(alpha(fg.getDefaultColor(), 0.38f));

        if (w.getBackgroundTintList() != paint) w.setBackgroundTintList(paint);
        w.setEnabled(!off);
        if (arrow != null) { arrow.setEnabled(!off); arrow.setBackgroundTintList(w.getBackgroundTintList()); }
        w.setMinimumHeight(px(TALL[at]));
        String said = label.isEmpty() ? text : label;
        // Only a symbol, which nobody named, as the help button: what it plainly means, as boxes have it (VeinAccess).
        if (said.isEmpty() && w instanceof ImageButton) said = VeinAccessWords.symbol(sym);
        if (arrow != null) arrow.setContentDescription(said);
        if (w instanceof ImageButton) {
            ImageButton b = (ImageButton) w;
            int color = off && fg == null ? alpha(label(c), 0.38f) : fg != null ? fg.getDefaultColor() : l == PROMINENT ? pick(0xFFFFFFFF, 0xFF381E72) : l == PUSH || l == BORDERED || l == GLASS || l == CIRCLE ? label(c) : accent(c);
            b.setImageDrawable(symbol(c, sym, sp(c, TEXT[at]) * 1.5f, color));
            b.setMinimumWidth(px(TALL[at]));
            b.setContentDescription(said);
            b.setTooltipText(said);
            if (arrow instanceof ImageButton) ((ImageButton) arrow).setImageDrawable(symbol(c, "chevron.down", sp(c, TEXT[at]) * 1.3f, color));
        } else if (w instanceof TextView) {
            TextView t = (TextView) w;
            if (fg != null) t.setTextColor(fg);
            if (mode == KIND && textPx > 0) t.setTextSize(TypedValue.COMPLEX_UNIT_PX, textPx); else t.setTextSize(TypedValue.COMPLEX_UNIT_SP, mode == POPUP && popupLike() ? 16 : TEXT[at]);
            if (mode == KIND && weight > 0) t.setTypeface(Typeface.create(Typeface.DEFAULT, Math.max(1, Math.min(1000, weight)), false));
            if (mode == FONT && !family.isEmpty()) t.setTypeface(Typeface.create(family, Typeface.NORMAL)); else if (mode == FONT) t.setTypeface(Typeface.DEFAULT);
            t.setText(text);
            if (arrow instanceof ImageButton) ((ImageButton) arrow).setImageDrawable(symbol(c, "chevron.down", t.getTextSize() * 1.3f, off ? alpha(t.getCurrentTextColor(), 0.38f) : t.getCurrentTextColor()));
            if (!(mode == POPUP && popupLike())) { t.setMinHeight(px(TALL[at])); t.setMinWidth(px(at >= 2 ? 64 : 48)); t.setMinimumWidth(px(at >= 2 ? 64 : 48)); }
            if (mode == KIND) { t.setMinHeight(0); t.setMinWidth(0); t.setMinimumWidth(0); t.setMinimumHeight(0); t.setPadding(px(16), 0, px(16), 0); }
            float h = t.getTextSize() * 1.25f;
            int color = t.getCurrentTextColor();
            Drawable start = symbol(c, sym, h, color), end = null;
            if (start != null) start.setTintList(t.getTextColors());
            if (l == DISCLOSURE && mode != KIND) end = symbol(c, (flags & B_ON) != 0 ? "chevron.up" : "chevron.down", h, color);
            if (mode == PULLDOWN || mode == PATH || (mode == POPUP && !popupLike())) end = symbol(c, "chevron.down", h * 0.8f, color);
            if (end != null) end.setTintList(t.getTextColors());
            t.setCompoundDrawablesRelative(start, null, end, null);
            t.setCompoundDrawablePadding(px(8));
            t.setContentDescription(label.isEmpty() ? null : label);
            t.setTooltipText(label.isEmpty() ? null : label);
        }
        // Loading: the system's spinner over a button whose title waits.
        boolean loading = mode != KIND && (flags & B_LOADING) != 0;
        if (loading && spin == null) {
            spin = new ProgressBar(c, null, android.R.attr.progressBarStyleSmall);
            spin.setIndeterminate(true);
            addView(spin);
        } else if (!loading && spin != null) { removeView(spin); spin = null; }
        if (spin != null) {
            if (fg != null) spin.setIndeterminateTintList(ColorStateList.valueOf(fg.getDefaultColor()));
            if (w instanceof TextView) ((TextView) w).setTextColor(0);
            if (w instanceof ImageButton) ((ImageButton) w).setImageAlpha(0);
        } else if (w instanceof ImageButton) ((ImageButton) w).setImageAlpha(255);
        w.setActivated((flags & B_ON) != 0);
        w.setSelected((flags & B_ON) != 0);
    }

    @Override void lay(int w, int h) {
        super.lay(w, h);
        if (spin != null) {
            int d = Math.min(px(20), Math.min(w, h));
            spin.measure(MeasureSpec.makeMeasureSpec(d, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(d, MeasureSpec.EXACTLY));
            spin.layout((w - d) / 2, (h - d) / 2, (w + d) / 2, (h + d) / 2);
        }
    }
    @Override void measureKid(View k, int w, int h) {
        if (k == spin) return;
        super.measureKid(k, w, h);
    }

    // ---- What the user does

    private void pressed(View v) {
        switch (mode) {
            case KIND: if (enabled) tell(EV_TAP, 0); break;
            case POPUP: case PULLDOWN: openMenu(v); break;
            case PATH: openPath(v); break;
            case FONT: openFonts(); break;
            default:
                if ((flags & (B_DISABLED | B_LOADING)) != 0) return;
                emit(ON_PRESS, (flags & B_ON) == 0 ? 1 : 0, null);
                hush(this::show);
        }
    }
    private void openMenu(View anchor) {
        if ((flags & B_DISABLED) != 0) return;
        menu.show(anchor, id -> emit(ON_CHOOSE, id, null));
    }

    /** The last part of a path. */
    private static String last(String p) {
        String s = p.endsWith("/") && p.length() > 1 ? p.substring(0, p.length() - 1) : p;
        int i = s.lastIndexOf('/');
        return i < 0 ? s : s.substring(i + 1);
    }
    /** The folders above the path, each a menu entry that says its path. */
    private void openPath(View anchor) {
        if ((flags & B_DISABLED) != 0) return;
        ArrayList<String> up = new ArrayList<>();
        String p = path;
        while (!p.isEmpty()) {
            up.add(p);
            if (p.equals("/")) break;
            String s = p.endsWith("/") ? p.substring(0, p.length() - 1) : p;
            int i = s.lastIndexOf('/');
            p = i < 0 ? "" : i == 0 ? "/" : s.substring(0, i);
        }
        ArrayList<String> shown = new ArrayList<>();
        for (String s : up) shown.add(last(s).isEmpty() ? s : last(s));
        menu.show(anchor, shown, "folder", id -> { if (id >= 0 && id < up.size()) emit(ON_TEXT, 0, utf8(up.get(id))); });
    }

    /** The families Android has by name, from fonts.xml: each shown in its own face. */
    static final String[] FAMILIES = { "sans-serif", "sans-serif-light", "sans-serif-medium", "sans-serif-black", "sans-serif-condensed",
        "sans-serif-smallcaps", "serif", "monospace", "serif-monospace", "casual", "cursive" };
    private void openFonts() {
        if ((flags & B_DISABLED) != 0 || Vein.activity == null) return;
        CharSequence[] shown = new CharSequence[FAMILIES.length];
        int at = -1;
        for (int i = 0; i < FAMILIES.length; i++) {
            SpannableString s = new SpannableString(FAMILIES[i]);
            s.setSpan(new TypefaceSpan(FAMILIES[i]), 0, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            shown[i] = s;
            if (FAMILIES[i].equals(family)) at = i;
        }
        new AlertDialog.Builder(themed())
            .setSingleChoiceItems(new ArrayAdapter<>(themed(), android.R.layout.select_dialog_singlechoice, shown), at,
                (d, which) -> { d.dismiss(); emit(ON_TEXT, fontSize, utf8(FAMILIES[which])); })
            .setNegativeButton(android.R.string.cancel, null)
            .show();
    }
}
