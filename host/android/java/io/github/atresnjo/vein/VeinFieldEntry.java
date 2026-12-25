// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.content.ClipData;
import android.content.Context;
import android.graphics.Paint;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.text.Spanned;
import android.text.TextWatcher;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import java.io.InputStream;
import java.text.BreakIterator;

/**
 * What a field (`VeinField`) and an area (`VeinArea`) share: the app's value and what is typed kept in step, the look
 * and the keyboard of an `Input` (facet 171), the selection the app asks for (172), and the events it hears (173).
 * The value is the app's: what `on` makes of a change is shown at once, with the caret where it was; an input method
 * keeps composing whatever the app writes back, and the app's value is shown when it is done. Ranges in bytes are
 * of the value's UTF-8, as Blood counts.
 */
final class VeinFieldEntry implements VeinFieldConnection.Listener {
    static final int EV_TEXT = 3, EV_SUBMIT = 7, EV_CUSTOM = 16;
    static final int ON_FOCUS = 1, ON_EDIT = 2701, ON_CARET = 2702, ON_PASTE = 2703, ON_COMPOSE = 2704;
    static final int I_PLAIN = 1, I_SECURE = 2, I_READ_ONLY = 4, I_NO_CORRECTIONS = 8, I_SELECT_ALL = 16, I_NO_CARET = 32;
    static final int ENTER_AUTO = 0, ENTER_SUBMIT = 1, ENTER_LEAVE = 2, ENTER_NEWLINE = 3, ENTER_COMMAND = 4;
    static final int HEAR_CARET = 1, HEAR_PASTE = 2, HEAR_EDIT = 4, HEAR_COMPOSE = 8;

    final EditText edit;
    final int slot;
    /** A field holds one line and never a line break; an area holds lines. */
    final boolean line;

    // The look of its `Input`
    private int flags, keyboard, returnKey, capitals, fill, enter, longest, keyLook;
    private float il, it, ir, ib;
    private int caretL, caretD, selL, selD, hintL, hintD;
    private boolean told;
    // The look of its text
    private VeinTextSet.Type type;
    private final VeinTextSet.Look look = new VeinTextSet.Look();
    private String hint = "";
    // A look the app painted on it
    private int bg, border;
    private float borderPx, radiusPx;
    private final GradientDrawable fillDrawable = new GradientDrawable(), edgeDrawable = new GradientDrawable();

    // The value
    private String value = "", known = "";
    private boolean applying, watching, settleAfter, composing, focused, wants, asked, enabled = true;
    private int from, to, hears, inputType = -1;
    private byte[] caret;

    VeinFieldEntry(EditText edit, int slot, boolean line) {
        this.edit = edit;
        this.slot = slot;
        this.line = line;
        look.density = Vein.density > 0 ? Vein.density : 1;
        edit.setBackground(null);
        edit.setIncludeFontPadding(false);
        edit.setMinHeight(0);
        edit.setMinimumHeight(0);
        edit.setMinWidth(0);
        edit.setMinimumWidth(0);
        if (Build.VERSION.SDK_INT >= 28) edit.setFallbackLineSpacing(false);
        if (Build.VERSION.SDK_INT >= 35) edit.setLocalePreferredLineHeightForMinimumUsed(false);
        edit.setBreakStrategy(android.text.Layout.BREAK_STRATEGY_SIMPLE);
        edit.setHyphenationFrequency(android.text.Layout.HYPHENATION_FREQUENCY_NONE);
        edit.addTextChangedListener(watcher);
        edit.setFilters(new InputFilter[] {filter});
        if (line) {
            edit.setSingleLine(true);
            edit.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        } else {
            edit.setSingleLine(false);
            edit.setHorizontallyScrolling(false);
            edit.setMaxLines(Integer.MAX_VALUE);
            edit.setGravity(Gravity.TOP | Gravity.START);
            edit.setVerticalScrollBarEnabled(true);
        }
        edit.setOnEditorActionListener((v, action, event) -> {
            if (event != null && event.getAction() != android.view.KeyEvent.ACTION_DOWN) return true;
            boolean breaks = event != null && (event.isShiftPressed() || event.isAltPressed());
            boolean command = event != null && (event.isCtrlPressed() || event.isMetaPressed());
            return enter(breaks, command) || line;
        });
        if (Build.VERSION.SDK_INT >= 31) Pasted.install(this);
        traits();
        restyle();
    }

    // ---- What the host sets

    /** `OP_TEXT`: the value, the placeholder, and the look of the text. */
    void set(byte[] text, byte[] placeholder, float size, int weight, int mono, int fgL, int fgD, int align, int lines, boolean dark, float density, float scale) {
        boolean resized = look.density != density, turned = look.dark != dark;
        look.size = size; look.weight = weight; look.mono = mono != 0; look.fgL = fgL; look.fgD = fgD;
        look.align = align; look.lines = lines; look.dark = dark; look.density = density; look.textScale = scale;
        hint = VeinTextSet.decode(placeholder).s;
        restyle();
        if (resized) traits(); // the caret and the room around the text
        if (turned) background(); // the paint may have come first, with the system's fill of the other look
        give(VeinTextSet.decode(text).s);
    }
    /** Facet 10. */
    void type(byte[] how) { type = VeinTextSet.Type.read(how); restyle(); }
    /** Facet 171: the bytes of an `Input`, colors resolved; null without one. */
    void look(byte[] b) {
        VeinTextSet.In r = new VeinTextSet.In(b);
        told = b != null && b.length >= 72;
        if (told) {
            flags = r.u32(); keyboard = r.u32(); returnKey = r.u32(); capitals = r.u32(); fill = r.u32(); enter = r.u32(); longest = r.u32(); keyLook = r.u32();
            il = r.f32(); it = r.f32(); ir = r.f32(); ib = r.f32();
            caretL = r.u32(); caretD = r.u32(); selL = r.u32(); selD = r.u32(); hintL = r.u32(); hintD = r.u32();
        } else {
            flags = keyboard = returnKey = capitals = fill = enter = longest = keyLook = 0;
            il = it = ir = ib = 0;
            caretL = caretD = selL = selD = hintL = hintD = 0;
        }
        traits();
        restyle();
    }
    void recolor(boolean dark) { look.dark = dark; restyle(); traits(); background(); } // the system's fill is light or dark too
    void hear(int what) { hears = what; caret = null; moved(); }
    /** `OP_VALUE`: a field or area that is disabled takes no focus and no typing. */
    void enable(boolean on) { enabled = on; edit.setEnabled(on); }
    /** `OP_PAINT`: a fill, border and corners of the app's own, in place of the system's look. */
    void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) {
        this.bg = bg; this.border = border; this.borderPx = borderPx; this.radiusPx = radiusPx;
        background();
    }
    /** Facet 172: these bytes of the value are selected once it is shown, and once it has the focus. */
    void want(int from, int to, boolean wants) { this.from = from; this.to = to; this.wants = wants; }
    void pick() {
        if (!wants || !edit.isFocused() || composing()) return;
        wants = false;
        String s = shown();
        int a = VeinTextSet.charsAt(s, Math.min(from, to)), b = VeinTextSet.charsAt(s, Math.max(from, to));
        edit.setSelection(Math.min(a, s.length()), Math.min(b, s.length()));
    }

    boolean readOnly() { return (flags & I_READ_ONLY) != 0; }
    private boolean plain() { return (flags & I_PLAIN) != 0; }
    private String shown() { Editable e = edit.getText(); return e == null ? "" : e.toString(); }
    boolean composing() { Editable e = edit.getText(); return e != null && BaseInputConnection.getComposingSpanStart(e) >= 0 && BaseInputConnection.getComposingSpanStart(e) != BaseInputConnection.getComposingSpanEnd(e); }

    // ---- The look

    private int px(float points) { return Math.round(points * look.density); }

    /** The letters: face, size, color, spacing, the side they stand on, the placeholder. */
    private Object[] styled;
    private void restyle() {
        VeinTextSet.Type y = type;
        // OP_TEXT comes with every change of the value: only a look that changed is set again, as each setter lays out anew.
        Object[] now = {y, look.size, look.weight, look.mono, look.fgL, look.fgD, look.align, look.dark, look.density, look.textScale, hint, hintL, hintD, inputType};
        if (java.util.Arrays.equals(now, styled)) return;
        styled = now;
        boolean italic = y != null && (y.flags & VeinTextSet.T_ITALIC) != 0;
        edit.setTypeface(VeinTextFonts.face(y == null ? "" : y.family, look.weight, italic, look.mono));
        float size = VeinTextSet.px(look.size, y, look);
        if (Math.abs(edit.getTextSize() - size) > 0.01f) edit.setTextSize(TypedValue.COMPLEX_UNIT_PX, size);
        edit.setTextColor(look.fg());
        edit.setLetterSpacing(y != null && y.spacing != 0 && size > 0 ? y.spacing * y.scale * look.density / size : 0);
        edit.setFontFeatureSettings(y == null ? null : VeinTextSet.features(y.flags));
        int shadow = y == null ? 0 : VeinTextSet.pick(y.shadowL, y.shadowD, look.dark);
        if (shadow != 0) edit.setShadowLayer(Math.max(0.01f, y.blur * look.density), y.sx * look.density, y.sy * look.density, shadow);
        else edit.setShadowLayer(0, 0, 0, 0);
        int pf = edit.getPaintFlags() & ~(Paint.UNDERLINE_TEXT_FLAG | Paint.STRIKE_THRU_TEXT_FLAG);
        if (y != null && y.under > 0) pf |= Paint.UNDERLINE_TEXT_FLAG;
        if (y != null && y.through > 0) pf |= Paint.STRIKE_THRU_TEXT_FLAG;
        edit.setPaintFlags(pf);
        int reading = y == null ? 0 : y.reading;
        edit.setTextDirection(reading == 1 ? View.TEXT_DIRECTION_LTR : reading == 2 ? View.TEXT_DIRECTION_RTL : look.align >= 3 ? View.TEXT_DIRECTION_RTL : View.TEXT_DIRECTION_FIRST_STRONG);
        int side;
        switch (look.align) {
            case 1: case 4: side = Gravity.CENTER_HORIZONTAL; break;
            case 2: side = Gravity.END; break;
            case 3: side = Gravity.LEFT; break;
            case 5: side = Gravity.RIGHT; break;
            default: side = Gravity.START;
        }
        edit.setGravity(side | (line ? Gravity.CENTER_VERTICAL : Gravity.TOP));
        if (!line && y != null && y.lineHeight > 0) {
            int h = Math.round(y.lineHeight * y.scale * look.density);
            edit.setLineSpacing(Math.max(0, h - edit.getPaint().getFontMetricsInt(null)), 1);
        } else if (!line) edit.setLineSpacing(0, 1);
        if (!hint.contentEquals(edit.getHint() == null ? "" : edit.getHint())) edit.setHint(hint);
        int h = VeinTextSet.pick(hintL, hintD, look.dark);
        edit.setHintTextColor(h != 0 ? h : (look.fg() & 0x00FFFFFF) | 0x66000000);
    }

    /** The keyboard's side: its keys, the action key, capitals, corrections, what it is for, the colors of caret and selection. */
    private void traits() {
        boolean secure = (flags & I_SECURE) != 0;
        boolean word = !secure && (fill == 3 || fill == 4); // a password that shows is still typed letter by letter
        boolean corrects = (flags & I_NO_CORRECTIONS) == 0 && !word;
        int t;
        switch (Math.min(keyboard, 7)) {
            case 1: t = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS; break;
            case 2: t = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI; break;
            case 3: t = InputType.TYPE_CLASS_NUMBER; break;
            case 4: t = InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL; break;
            case 5: t = InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL | InputType.TYPE_NUMBER_FLAG_SIGNED; break;
            case 6: t = InputType.TYPE_CLASS_PHONE; break;
            default: t = InputType.TYPE_CLASS_TEXT;
        }
        if ((t & InputType.TYPE_MASK_CLASS) == InputType.TYPE_CLASS_TEXT) {
            if (!word) switch (capitals) {
                case 0: t |= InputType.TYPE_TEXT_FLAG_CAP_SENTENCES; break;
                case 2: t |= InputType.TYPE_TEXT_FLAG_CAP_WORDS; break;
                case 3: t |= InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS; break;
                default: break;
            }
            t |= corrects ? InputType.TYPE_TEXT_FLAG_AUTO_CORRECT : InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
            if (!line) t |= InputType.TYPE_TEXT_FLAG_MULTI_LINE;
            if (secure) t = (t & ~InputType.TYPE_MASK_VARIATION) | InputType.TYPE_TEXT_VARIATION_PASSWORD;
            else if (word) t = (t & ~InputType.TYPE_MASK_VARIATION) | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD;
        } else if (secure && (t & InputType.TYPE_MASK_CLASS) == InputType.TYPE_CLASS_NUMBER) t |= InputType.TYPE_NUMBER_VARIATION_PASSWORD;
        boolean restart = false;
        if (t != inputType) {
            // Each change restarts the input method, which ends what it composes: only when it changes.
            int a = edit.getSelectionStart(), b = edit.getSelectionEnd();
            applying = true;
            try {
                edit.setInputType(t);
                if (!line) { edit.setSingleLine(false); edit.setHorizontallyScrolling(false); edit.setMaxLines(Integer.MAX_VALUE); }
                if (a >= 0 && b >= 0 && Math.max(a, b) <= edit.length()) edit.setSelection(a, b);
            } finally { applying = false; }
            restart = inputType != -1;
            inputType = t;
            restyle(); // a password resets the face to monospace
        }
        int ime;
        switch (Math.min(returnKey, 5)) {
            case 1: ime = EditorInfo.IME_ACTION_DONE; break;
            case 2: ime = EditorInfo.IME_ACTION_GO; break;
            case 3: ime = EditorInfo.IME_ACTION_NEXT; break;
            case 4: ime = EditorInfo.IME_ACTION_SEARCH; break;
            case 5: ime = EditorInfo.IME_ACTION_SEND; break;
            default: ime = line ? EditorInfo.IME_ACTION_DONE : EditorInfo.IME_ACTION_NONE;
        }
        ime |= EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
        if (keyboard == 7) ime |= EditorInfo.IME_FLAG_FORCE_ASCII;
        if (!corrects && Build.VERSION.SDK_INT >= 26) ime |= EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING;
        restart |= ime != edit.getImeOptions() && inputType != -1;
        edit.setImeOptions(ime);
        edit.setShowSoftInputOnFocus(!readOnly());
        edit.setCursorVisible((flags & I_NO_CARET) == 0);
        edit.setSelectAllOnFocus((flags & I_SELECT_ALL) != 0);
        int sel = VeinTextSet.pick(selL, selD, look.dark), car = VeinTextSet.pick(caretL, caretD, look.dark);
        int accent = look.dark ? 0xFFD0BCFF : 0xFF6750A4;
        edit.setHighlightColor(sel != 0 ? ((sel >>> 24) == 0xFF ? (sel & 0x00FFFFFF) | 0x66000000 : sel) : (accent & 0x00FFFFFF) | 0x66000000);
        if (Build.VERSION.SDK_INT >= 29) {
            final int w = Math.max(1, Math.round(2 * look.density));
            int caretColor = car != 0 ? car : sel != 0 ? (sel | 0xFF000000) : accent;
            edit.setTextCursorDrawable(new ColorDrawable(caretColor) { @Override public int getIntrinsicWidth() { return w; } });
            tintHandles(sel != 0 ? sel | 0xFF000000 : 0);
        }
        if (Build.VERSION.SDK_INT >= 26) autofill();
        background();
        if (restart && edit.isFocused()) {
            InputMethodManager imm = (InputMethodManager) edit.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) imm.restartInput(edit);
        }
    }
    private int handles = -1;
    private void tintHandles(int color) {
        if (Build.VERSION.SDK_INT < 29 || color == handles) return;
        handles = color;
        int[] attrs = {android.R.attr.textSelectHandleLeft, android.R.attr.textSelectHandleRight, android.R.attr.textSelectHandle};
        for (int i = 0; i < attrs.length; i++) {
            android.content.res.TypedArray a = edit.getContext().obtainStyledAttributes(new int[] {attrs[i]});
            Drawable d = a.getDrawable(0);
            a.recycle();
            if (d == null) continue;
            d = d.mutate();
            if (color != 0) d.setTint(color);
            if (i == 0) edit.setTextSelectHandleLeft(d); else if (i == 1) edit.setTextSelectHandleRight(d); else edit.setTextSelectHandle(d);
        }
    }
    /** What the system may fill in: `Input.fill`, as Android's autofill hints. */
    private void autofill() {
        if (Build.VERSION.SDK_INT < 26) return;
        String[] names = {null, "", "username", "password", "newPassword", "smsOTPCode", "emailAddress", "phoneNumber", "personName",
            "personGivenName", "personFamilyName", "personMiddleName", "personName", "organization", "streetAddress", "postalAddress",
            "extendedAddress", "addressLocality", "addressRegion", "postalCode", "addressCountry", "creditCardNumber",
            "creditCardExpirationDate", "creditCardSecurityCode", "personName", null, "birthDateFull"};
        String h = fill >= 0 && fill < names.length ? names[fill] : null;
        if (h == null) { edit.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_AUTO); edit.setAutofillHints((String[]) null); }
        else if (h.isEmpty()) edit.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        else { edit.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_YES); edit.setAutofillHints(h); }
    }
    /** Without `plain`, the system's look: a filled shape with rounded corners and room around the text. */
    private void background() {
        boolean own = bg != 0 || (border != 0 && borderPx > 0);
        boolean system = !plain();
        float radius = radiusPx > 0 ? radiusPx : system ? 12 * look.density : 0;
        int color = bg != 0 ? bg : system ? (look.dark ? 0xFF36343B : 0xFFE6E0E9) : 0;
        // A field with a decoration of A3 (gradients, shadows, corners, dashes) has its background and foreground from it.
        if (!VeinDrawDecor.paint(edit, color, border, borderPx, radius, 0)) {
            if (color != 0 || own) {
                fillDrawable.setColor(color);
                fillDrawable.setCornerRadius(radius);
                edit.setBackground(fillDrawable);
            } else edit.setBackground(null);
            if (border != 0 && borderPx > 0) {
                edgeDrawable.setColor(0);
                edgeDrawable.setStroke(Math.max(1, Math.round(borderPx)), border);
                edgeDrawable.setCornerRadius(radius);
                edit.setForeground(edgeDrawable);
            } else edit.setForeground(null);
        }
        int l, t, r, b;
        if (told) { l = px(il); t = px(it); r = px(ir); b = px(ib); }
        else if (line) { l = px(14); t = 0; r = px(14); b = 0; }
        else { l = px(9); t = px(8); r = px(9); b = px(8); }
        if (line && system && !told) { l = px(14); r = px(14); }
        if (line && system && told) { l = Math.max(l, px(14)); r = Math.max(r, px(14)); }
        edit.setPadding(l, t, r, b);
    }

    // ---- The value and what is typed

    /** The app's value. Inside the watcher it waits until the edit that is going on is over. */
    void give(String v) {
        value = v == null ? "" : v;
        if (watching) { settleAfter = true; return; }
        settle();
    }
    private void settle() {
        if (composing()) return;
        String s = shown();
        if (!s.equals(value)) write(value, s);
        else known = value;
        pick();
    }
    /** Writes the app's value in place of what is shown, changing only what differs, with the caret where it was. */
    private void write(String s, String shown) {
        Editable e = edit.getText();
        if (e == null) return;
        int selA = Math.max(0, edit.getSelectionStart()), selB = Math.max(0, edit.getSelectionEnd());
        int a = shown.length(), b = s.length(), caretAt = Math.max(selA, selB);
        int tail = 0, head = 0, before = a - Math.min(caretAt, a);
        while (tail < before && tail < b && shown.charAt(a - 1 - tail) == s.charAt(b - 1 - tail)) tail++;
        while (head < a - tail && head < b - tail && shown.charAt(head) == s.charAt(head)) head++;
        if (tail > 0 && Character.isLowSurrogate(shown.charAt(a - tail))) tail--;
        if (head > 0 && Character.isHighSurrogate(shown.charAt(head - 1))) head--;
        int end = a - tail, n = b - tail - head;
        applying = true;
        known = s;
        try {
            e.replace(head, end, s, head, head + n);
            int na = shifted(selA, head, end, n), nb = shifted(selB, head, end, n);
            int len = e.length();
            if (edit.isFocused() || edit.hasSelection()) edit.setSelection(Math.min(na, len), Math.min(nb, len));
        } finally { applying = false; }
    }
    private static int shifted(int i, int from, int to, int n) { return i >= to ? i - (to - from) + n : Math.min(i, from + n); }

    private final TextWatcher watcher = new TextWatcher() {
        @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
        @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
        @Override public void afterTextChanged(Editable s) {
            if (applying) return;
            watching = true;
            boolean sent = false;
            try {
                composed();
                String now = s.toString();
                if (!now.equals(known)) {
                    known = now;
                    sent = true;
                    Vein.event(edit, EV_TEXT, 0, 0, VeinTextSet.utf8(now));
                }
            } finally { watching = false; }
            // The app has answered, or will in the next round: its value counts once the edit is over.
            if (sent || settleAfter) { settleAfter = false; Vein.main.post(VeinFieldEntry.this::settle); }
        }
    };

    /** What is composed may have changed: told when it starts and ends; when it ends, what waited is shown. */
    @Override public void composed() {
        boolean now = composing();
        if (now == composing) return;
        composing = now;
        if ((hears & HEAR_COMPOSE) != 0) Vein.event(edit, EV_CUSTOM, ON_COMPOSE, now ? 1 : 0, null);
        if (!now) { clip(); if (!watching) settle(); else settleAfter = true; }
    }

    /** What an input method put in may be too long: the excess goes from before the caret. */
    private void clip() {
        Editable e = edit.getText();
        if (longest <= 0 || e == null) return;
        int over = Character.codePointCount(e, 0, e.length()) - longest;
        if (over <= 0) return;
        int stop = Math.max(0, edit.getSelectionEnd());
        if (stop == 0) stop = e.length();
        int from = stop;
        while (from > 0 && Character.codePointCount(e, from, stop) < over) from = Character.offsetByCodePoints(e, from, -1);
        e.delete(from, stop);
    }

    /**
     * What may go in, as an edit of the user's: a field joins lines with spaces, and an `Input.max_len` lets in as much
     * as there is room for, never half of what one sees as one character. The app's own value always goes in whole.
     */
    private final InputFilter filter = new InputFilter() {
        @Override public CharSequence filter(CharSequence source, int start, int end, Spanned dest, int dstart, int dend) {
            if (applying) return null;
            if (readOnly()) return dest.subSequence(dstart, dend);
            CharSequence s = source.subSequence(start, end);
            boolean changed = false;
            if (line) {
                String t = s.toString();
                if (t.indexOf('\n') >= 0 || t.indexOf('\r') >= 0) {
                    s = t.replace("\r\n", " ").replace('\n', ' ').replace('\r', ' ');
                    changed = true;
                }
            }
            if (longest > 0 && !composes(dest) && !(source instanceof Spanned && composes((Spanned) source))) {
                int kept = Character.codePointCount(dest, 0, dstart) + Character.codePointCount(dest, dend, dest.length());
                int room = longest - kept;
                if (Character.codePointCount(s, 0, s.length()) > room) {
                    if (room <= 0) return "";
                    BreakIterator g = BreakIterator.getCharacterInstance();
                    String text = s.toString();
                    g.setText(text);
                    int cut = 0, used = 0;
                    for (int next = g.next(); next != BreakIterator.DONE; next = g.next()) {
                        used += text.codePointCount(cut, next);
                        if (used > room) break;
                        cut = next;
                    }
                    s = text.substring(0, cut);
                    changed = true;
                }
            }
            return changed ? s : null;
        }
    };

    private static boolean composes(Spanned s) {
        for (Object o : s.getSpans(0, s.length(), Object.class)) if ((s.getSpanFlags(o) & Spanned.SPAN_COMPOSING) != 0) return true;
        return false;
    }

    // ---- Return, focus, the caret

    /** Return was pressed, as `Input.enter` says. True when it did all there was to do. */
    @Override public boolean enter(boolean breaks, boolean command) {
        int how = enter;
        if (line) {
            if (how == ENTER_NEWLINE) return true;
            if (how == ENTER_COMMAND) { if (command) submit(false); return true; }
            submit(how == ENTER_AUTO || how == ENTER_LEAVE);
            return true;
        }
        if (how == ENTER_AUTO || how == ENTER_NEWLINE) return false;
        if (how == ENTER_COMMAND) { if (command) { submit(false); return true; } return false; }
        if (breaks) return false;
        submit(how == ENTER_LEAVE);
        return true;
    }
    /** `EV_SUBMIT`, once what is composed has gone in; leaving first, so that what the keyboard still corrects is in it. */
    void submit(boolean leave) {
        Editable e = edit.getText();
        if (e != null && composing()) { BaseInputConnection.removeComposingSpans(e); composed(); }
        if (leave) blur();
        Vein.event(edit, EV_SUBMIT, 0, 0, null);
    }
    void blur() {
        edit.clearFocus();
        InputMethodManager imm = (InputMethodManager) edit.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) imm.hideSoftInputFromWindow(edit.getWindowToken(), 0);
    }

    /** The focus came or went. */
    void focused(boolean now) {
        if (now == focused) return;
        focused = now;
        caret = null;
        if (!now) {
            // What is composed stays, committed: the keyboard may not say so.
            Editable e = edit.getText();
            if (e != null && composing()) { BaseInputConnection.removeComposingSpans(e); composed(); }
        } else {
            Vein.main.post(() -> {
                if (!edit.isFocused()) return;
                pick();
                moved();
                if (!readOnly() && enabled) {
                    InputMethodManager imm = (InputMethodManager) edit.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
                    if (imm != null) imm.showSoftInput(edit, InputMethodManager.SHOW_IMPLICIT);
                }
            });
        }
        if ((hears & HEAR_EDIT) != 0) Vein.event(edit, EV_CUSTOM, ON_EDIT, now ? 1 : 0, null);
        Vein.event(edit, EV_CUSTOM, ON_FOCUS, now ? 1 : 0, null);
    }

    /** The caret or the selection moved: told once, after the change that moved it. */
    void moved() {
        if ((hears & HEAR_CARET) == 0 || asked) return;
        asked = true;
        Vein.main.post(this::tellCaret);
    }
    private void tellCaret() {
        asked = false;
        if (!edit.isFocused() || (hears & HEAR_CARET) == 0) return;
        android.text.Layout l = edit.getLayout();
        String s = shown();
        int a = Math.max(0, edit.getSelectionStart()), b = Math.max(0, edit.getSelectionEnd());
        float d = look.density;
        float x = 0, y = 0, h = 0;
        if (l != null) {
            int line = l.getLineForOffset(b);
            x = (edit.getTotalPaddingLeft() - edit.getScrollX() + l.getPrimaryHorizontal(b)) / d;
            y = (edit.getTotalPaddingTop() - edit.getScrollY() + l.getLineTop(line)) / d;
            h = (l.getLineBottom(line) - l.getLineTop(line)) / d;
        }
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream(24);
        int[] all = {VeinTextSet.bytesBefore(s, Math.min(a, b)), VeinTextSet.bytesBefore(s, Math.max(a, b)), Float.floatToIntBits(x), Float.floatToIntBits(y), Float.floatToIntBits(h), Float.floatToIntBits(edit.getWidth() / d)};
        for (int n : all) { out.write(n); out.write(n >> 8); out.write(n >> 16); out.write(n >> 24); }
        byte[] body = out.toByteArray();
        if (java.util.Arrays.equals(body, caret)) return;
        caret = body;
        Vein.event(edit, EV_CUSTOM, ON_CARET, 0, body);
    }

    /** The connection the input method gets, told of compositions and Return. */
    InputConnection connect(InputConnection c, EditorInfo info) {
        if (c == null) return null;
        if (!line && (enter == ENTER_SUBMIT || enter == ENTER_LEAVE)) info.imeOptions &= ~EditorInfo.IME_FLAG_NO_ENTER_ACTION;
        info.imeOptions |= EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
        return new VeinFieldConnection(c, this);
    }

    // ---- Pasting files and pictures

    /** Files and pictures that are pasted, told one by one with the path of a copy; whether anything listens. */
    boolean pasteFiles(ClipData clip) {
        if ((hears & HEAR_PASTE) == 0 || clip == null) return false;
        boolean any = false;
        for (int i = 0; i < clip.getItemCount(); i++) {
            Uri u = clip.getItemAt(i).getUri();
            if (u == null) continue;
            String path = copy(u);
            if (path == null) continue;
            any = true;
            Vein.event(edit, EV_CUSTOM, ON_PASTE, 0, VeinTextSet.utf8(path));
        }
        return any;
    }
    /** Text of the items that are not files. */
    static String words(ClipData clip) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; clip != null && i < clip.getItemCount(); i++) {
            ClipData.Item item = clip.getItemAt(i);
            if (item.getUri() != null) continue;
            CharSequence t = item.getText();
            if (t != null) out.append(t);
        }
        return out.toString();
    }
    private String copy(Uri u) {
        Context c = edit.getContext();
        try {
            if ("file".equals(u.getScheme())) return u.getPath();
            String type = c.getContentResolver().getType(u);
            String ext = type == null ? "" : android.webkit.MimeTypeMap.getSingleton().getExtensionFromMimeType(type);
            java.io.File f = new java.io.File(c.getCacheDir(), "pasted-" + java.util.UUID.randomUUID() + (ext == null || ext.isEmpty() ? "" : "." + ext));
            try (InputStream in = c.getContentResolver().openInputStream(u); java.io.FileOutputStream out = new java.io.FileOutputStream(f)) {
                if (in == null) return null;
                byte[] chunk = new byte[65536];
                for (int n; (n = in.read(chunk)) > 0; ) out.write(chunk, 0, n);
            }
            return f.getPath();
        } catch (Exception e) {
            return null;
        }
    }
    /** A paste of the edit menu, before Android 12: files to the app when it listens, text in as it fits. */
    boolean paste(int id) {
        if (readOnly()) return true;
        if (Build.VERSION.SDK_INT >= 31) return false;
        android.content.ClipboardManager board = (android.content.ClipboardManager) edit.getContext().getSystemService(Context.CLIPBOARD_SERVICE);
        ClipData clip = board == null ? null : board.getPrimaryClip();
        if (clip == null || !pasteFiles(clip)) return false;
        String t = words(clip);
        if (!t.isEmpty()) {
            Editable e = edit.getText();
            int a = Math.max(0, Math.min(edit.getSelectionStart(), edit.getSelectionEnd())), b = Math.max(0, Math.max(edit.getSelectionStart(), edit.getSelectionEnd()));
            if (e != null) e.replace(a, b, t);
        }
        return true;
    }

    /** From Android 12 every paste, drop and keyboard picture comes here. */
    static final class Pasted {
        static void install(VeinFieldEntry entry) {
            if (Build.VERSION.SDK_INT < 31) return;
            entry.edit.setOnReceiveContentListener(new String[] {"image/*", "video/*", "application/*", "audio/*", "text/*"}, (view, payload) -> {
                if (entry.readOnly()) return null;
                if ((entry.hears & HEAR_PASTE) == 0) return payload;
                ClipData clip = payload.getClip();
                ClipData words = null;
                boolean files = false;
                for (int i = 0; i < clip.getItemCount(); i++) {
                    ClipData.Item item = clip.getItemAt(i);
                    if (item.getUri() != null) { files = true; continue; }
                    if (words == null) words = new ClipData(clip.getDescription(), item); else words.addItem(item);
                }
                if (!files) return payload;
                entry.pasteFiles(clip);
                return words == null ? null : new android.view.ContentInfo.Builder(payload).setClip(words).build();
            });
        }
    }
}
