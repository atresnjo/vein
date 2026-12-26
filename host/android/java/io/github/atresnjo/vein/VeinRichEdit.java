package io.github.atresnjo.vein;

import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.RectF;
import android.net.Uri;
import android.os.Build;
import android.text.Editable;
import android.text.Layout;
import android.text.Selection;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextPaint;
import android.text.InputType;
import android.util.TypedValue;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.UUID;

/**
 * `rich`, the rich text editor of base/rich_view.blood: an `EditText` (`VeinRichEditText`) whose text is the app's
 * document. The app sends the paragraphs that changed since the revision the view shows; the view puts them in place of
 * what it has, changing only what differs, and never while an input method composes: then they wait until it is done.
 * What the user types goes back as an edit with the selection (6500), keys the document does itself (Return, deleting
 * across paragraphs, the kit's chords) as keys (6501), and the rest as host/shared/rich.blood reports it on Apple. Places
 * are UTF-16 units of the text, which Java's strings count in; boxes are points.
 *
 * It is a `VeinBox` that holds the text and, over it, the views of the app's atoms (`rich_node`) and what the app puts
 * beside the text (`rich_spot`), which it keeps at their places in the text.
 */
public class VeinRichEdit extends VeinBox {
    static final int RICH_READ_ONLY = 1, RICH_SCROLLS = 2, RICH_MINE = 4, RICH_WANTS = 8, RICH_UNCORRECTED = 16, RICH_TAKES_BACK = 32,
        RICH_LISTS = 64, RICH_TABS = 128, RICH_UNDOES = 256, RICH_REDOES = 512, RICH_GRIPS = 1024, RICH_OPENS = 2048, RICH_CELL = 4096,
        RICH_BLANK = 8192, RICH_ESCAPES = 16384, RICH_DELETES = 32768, RICH_LEAVES = 65536, RICH_FROM_RIGHT = 131072;
    static final int ON_EDIT = 6500, ON_KEY = 6501, ON_SELECT = 6502, ON_PASTE = 6503, ON_SIZE = 6504, ON_FOCUS = 6505, ON_NEED = 6506,
        ON_COPY = 6507, ON_CHECK = 6508, ON_LINK = 6509, ON_MOVE = 6510, ON_SHIFT = 6511, ON_COMPOSE = 6512, ON_GRIP = 6514, ON_CLICK = 7600;
    /** The type of the editor's own JSON on the clipboard. */
    static final String TYPE = "io.github.atresnjo.vein.rich";
    static final int NOWHERE = -1;

    /** Of all editors, so that a view that comes back does not count again. */
    private static int edits;

    final VeinRichEditText text;
    private VeinRichEditGrip grip;

    // What the document wants
    int flags, keyboard, capitals;
    private float padL, padT, padR, padB;
    /** The density the words are set in; 0 before there are any. */
    private float setIn;
    private VeinRich.Pair caret = new VeinRich.Pair(), selection = new VeinRich.Pair(), hintColor = new VeinRich.Pair();
    String hint = "";
    private String label, chords = "";
    String[] chordList = new String[0];
    private boolean had, dark;
    private int sum, rev, sent, placed;
    private VeinRichEditStyle.Run typing;
    /** How a last paragraph without text looks. */
    VeinRichEditStyle.Line tail;

    // Keeping the text and the document in step
    boolean writing;
    private boolean dirty, composing, waiting, gone, slid;
    /** The edit not told yet: where, what it took out, and how much is there now. */
    private int lostAt, lostLen, put;
    /** What came while an input method composed. */
    private byte[] held;
    private int toldA = NOWHERE, toldB = NOWHERE;
    private RectF toldBox = new RectF();
    private float sizeW, sizeH, natural, widest;
    /** The text as the document last had it. */
    private String shown = "";
    private final ArrayDeque<Object[]> queue = new ArrayDeque<>();
    private boolean draining;

    VeinRichEdit(Context c, int slot) {
        super(c, slot);
        text = new VeinRichEditText(c, this);
        addView(text, new Frame());
        setChildrenDrawingOrderEnabled(true);
    }

    // ---- What the host's Blood calls (host/android/rich/editor.blood)

    static View make(int slot) { return new VeinRichEdit(Vein.context, slot); }
    static void set(View v, byte[] args) { if (v instanceof VeinRichEdit) ((VeinRichEdit) v).set(args); }
    static void gone(View v) { if (v instanceof VeinRichEdit) ((VeinRichEdit) v).gone = true; }
    /** The `rich_board` service: the document's own JSON, HTML and text on the clipboard, as one item. */
    static void board(byte[] args) {
        VeinRich.In r = new VeinRich.In(args);
        String own = r.str(), html = r.str(), words = r.str();
        Context c = Vein.context;
        ClipboardManager cm = c == null ? null : (ClipboardManager) c.getSystemService(Context.CLIPBOARD_SERVICE);
        if (cm == null) return;
        Intent i = new Intent().putExtra(TYPE, own);
        ClipData.Item item = new ClipData.Item(words, "<meta charset=\"utf-8\">" + html, i, null);
        ClipDescription d = new ClipDescription("rich text", new String[] { ClipDescription.MIMETYPE_TEXT_HTML, ClipDescription.MIMETYPE_TEXT_PLAIN, ClipDescription.MIMETYPE_TEXT_INTENT });
        try { cm.setPrimaryClip(new ClipData(d, item)); } catch (RuntimeException e) { android.util.Log.w("vein", "rich_board: " + e); }
    }

    // ---- Children: the text first, the app's views over it, the grip on top

    @Override protected int getChildDrawingOrder(int count, int i) {
        int t = indexOfChild(text), g = grip == null ? -1 : indexOfChild(grip);
        if (i == 0) return t;
        if (g >= 0 && i == count - 1) return g;
        int k = 0;
        for (int j = 0; j < count; j++) {
            if (j == t || j == g) continue;
            if (++k == i) return j;
        }
        return i;
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        VeinBox.place(text, 0, 0, w, h);
        later();
    }
    @Override protected void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        // Once Blood has heard of the look too.
        post(this::recolor);
    }

    // ---- Reading what the document wants

    private final VeinRichEditStyle.Rooms rooms = number -> {
        VeinRichEditNode n = node(number);
        return n == null || n.getWidth() == 0 ? null : new float[] { n.getWidth(), n.getHeight() };
    };
    private VeinRichEditNode node(int number) {
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (k instanceof VeinRichEditNode && !((VeinRichEditNode) k).spot && ((VeinRichEditNode) k).number == number) return (VeinRichEditNode) k;
        }
        return null;
    }
    boolean has(int flag) { return (flags & flag) != 0; }
    int hintColor() { return hintColor.argb(); }
    Editable storage() { return text.getText(); }
    boolean composing() {
        Editable e = storage();
        int a = BaseInputConnection.getComposingSpanStart(e), b = BaseInputConnection.getComposingSpanEnd(e);
        return a >= 0 && a != b;
    }

    void set(byte[] args) {
        VeinRich.In r = new VeinRich.In(args);
        int f = r.u32(), kb = r.u32(), keyLook = r.u32(), cap = r.u32();
        float l = r.f32(), t = r.f32(), rr = r.f32(), b = r.f32();
        VeinRich.Pair car = r.color(), sel = r.color(), hc = r.color();
        String hint = r.str(), label = r.str(), chords = r.str();
        boolean room = l != padL || t != padT || rr != padR || b != padB || !car.same(caret) || !sel.same(selection) || !hc.same(hintColor);
        // Its words hold their sizes in pixels: in another density all of them are asked for again.
        boolean resized = setIn != 0 && setIn != VeinRich.density();
        boolean fresh = !had || resized || f != flags || kb != keyboard || cap != capitals || room || !hint.equals(this.hint) || !label.equals(this.label);
        flags = f; keyboard = kb; capitals = cap; padL = l; padT = t; padR = rr; padB = b; caret = car; selection = sel; hintColor = hc;
        this.hint = hint; this.label = label;
        if (!chords.equals(this.chords)) { this.chords = chords; chordList = chords.isEmpty() ? new String[0] : chords.split(","); }
        had = true;
        if (fresh) look();
        else if (VeinRich.dark(getContext()) != dark) recolor();
        later();

        int sum = r.u32(), rev = r.u32(), base = r.u32(), heard = r.u32(), placed = r.u32(), anchor = r.u32(), head = r.u32();
        // A document older than what is shown, as one put back from a copy: all of it again, and no answer to wait for.
        if (base != 0 && Integer.compareUnsigned(rev, this.rev) < 0) { sent = heard; emit(ON_NEED, 0, null); return; }
        if (base != 0 && Integer.compareUnsigned(sent, heard) > 0) return; // the answer to the last edit is still to come
        if (composing()) { held = args; return; }
        held = null;
        // Typed but not told yet: the document hears of it first, and answers.
        if (dirty) {
            int was = sent;
            flush();
            if (sent != was) return;
        }
        if (base != 0 && (resized || sum != this.sum || Integer.compareUnsigned(this.rev, base) < 0)) { emit(ON_NEED, 0, null); return; }
        typing = VeinRichEditStyle.run(r, null, null, null);
        int stretches = r.u32();
        // Told from a revision older than the one shown: the old lengths of the stretches are not this text's.
        if (base != 0 && Integer.compareUnsigned(base, this.rev) < 0 && rev != this.rev && stretches > 0) { emit(ON_NEED, this.rev, null); return; }
        if (base == 0 || rev != this.rev) {
            for (int i = 0; i < stretches; i++) {
                int from = r.u32(), was = r.u32();
                boolean more = r.flag();
                int count = r.u32();
                int length = storage().length();
                int left;
                if (was == -1) { from = 0; left = 0; }
                else {
                    if (from < 0 || (long) from + was > length) { if (base != 0) emit(ON_NEED, 0, null); return; }
                    left = length - (from + was);
                }
                if (!patch(r, from, left, more, count)) { if (base != 0) emit(ON_NEED, 0, null); return; }
            }
            this.rev = rev; this.sum = sum;
            if (base == 0) setIn = VeinRich.density();
            VeinAccess.changed(text);
            // A long text is not sent again with every frame until something is typed.
            if (base == 0 && storage().length() > 200) emit(ON_NEED, rev, null);
        }
        if (has(RICH_MINE) && placed != this.placed) {
            this.placed = placed;
            int n = storage().length();
            int a = Math.min(anchor, n), h = Math.min(head, n);
            writing = true;
            Selection.setSelection(storage(), a, h);
            if (text.isFocused()) text.bringPointIntoView(h);
            toldA = text.getSelectionStart(); toldB = text.getSelectionEnd();
            writing = false;
        }
        // Where another editor's selection was put is not for this one, not even once it has the selection.
        this.placed = placed;
        typeLook();
    }

    /** Puts the paragraphs that follow in place of the text between the first `from` units and the last `left`. */
    private boolean patch(VeinRich.In r, int from, int left, boolean more, int count) {
        Editable st = storage();
        int length = st.length();
        if (!(from == 0 && left == 0 && !more) && from + left > length) return false;
        SpannableStringBuilder piece = new SpannableStringBuilder();
        ArrayList<VeinRichEditStyle.Line> lines = new ArrayList<>();
        ArrayList<int[]> at = new ArrayList<>();
        // A span that ends where the piece ends and keeps what is typed at its end would grow over all that is appended
        // after it: the heading's look over the whole document. Shut while the piece grows, open again after.
        ArrayList<Object> shut = new ArrayList<>();
        for (int i = 0; i < count && r.more(); i++) {
            int a = piece.length();
            VeinRichEditStyle.Line l = VeinRichEditStyle.block(r, piece, rooms);
            for (Object o : piece.getSpans(a, piece.length(), Object.class)) {
                if (piece.getSpanEnd(o) != piece.length() || (piece.getSpanFlags(o) & Spanned.SPAN_POINT_MARK_MASK) != Spanned.SPAN_EXCLUSIVE_INCLUSIVE) continue;
                piece.setSpan(o, piece.getSpanStart(o), piece.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                shut.add(o);
            }
            boolean breaks = more || i + 1 < count;
            if (breaks) piece.append('\n');
            else tail = l;
            lines.add(l);
            at.add(new int[] { a, piece.length() });
        }
        for (Object o : shut) piece.setSpan(o, piece.getSpanStart(o), piece.getSpanEnd(o), Spanned.SPAN_EXCLUSIVE_INCLUSIVE);
        for (int i = 0; i < lines.size(); i++) VeinRichEditStyle.dress(piece, lines.get(i), at.get(i)[0], at.get(i)[1], !more && i == lines.size() - 1);
        if (count == 0 && !more) return true;
        String now = piece.toString();
        int n = length - left - from, m = now.length();
        int a = 0, z = 0;
        while (a < n && a < m && st.charAt(from + a) == now.charAt(a)) a++;
        while (z < n - a && z < m - a && st.charAt(from + n - z - 1) == now.charAt(m - z - 1)) z++;
        // Never between the halves of one character.
        if (a > 0 && Character.isHighSurrogate(now.charAt(a - 1))) a--;
        if (z > 0 && Character.isLowSurrogate(now.charAt(m - z))) z--;
        int outAt = from + a, outLen = n - a - z, inLen = m - a - z;
        boolean changes = outLen > 0 || inLen > 0;
        int selA = text.getSelectionStart(), selB = text.getSelectionEnd();
        writing = true;
        try {
            if (changes) st.replace(outAt, outAt + outLen, now, a, m - z);
            // The spans of the piece in place of the editor's own there.
            int end = from + m;
            for (Class<?> k : VeinRichEditStyle.OWN) {
                for (Object o : st.getSpans(from, end, k)) {
                    int s = st.getSpanStart(o), e = st.getSpanEnd(o), fl = st.getSpanFlags(o);
                    if (s >= from && e <= end) st.removeSpan(o);
                    else if (s < end && e > from) { if (s < from) st.setSpan(o, s, from, fl); else st.setSpan(o, end, e, fl); }
                }
            }
            for (Object o : piece.getSpans(0, m, Object.class)) {
                int s = piece.getSpanStart(o), e = piece.getSpanEnd(o);
                st.setSpan(o, from + s, from + e, piece.getSpanFlags(o));
            }
            shown = st.toString();
            if (changes && selA >= 0 && selB >= 0) {
                int total = st.length();
                int na = Math.min(after(selA, outAt, outLen, inLen), total), nb = Math.min(after(selB, outAt, outLen, inLen), total);
                if (na != text.getSelectionStart() || nb != text.getSelectionEnd()) Selection.setSelection(st, na, nb);
                toldA = Math.min(na, nb); toldB = Math.max(na, nb);
            }
        } finally { writing = false; }
        text.invalidate();
        return true;
    }
    private static int after(int x, int at, int out, int in) { return x <= at ? x : x >= at + out ? x - out + in : Math.min(x, at + in); }

    /** The keyboard, whether it edits or scrolls, the room around the text and the colors of caret and selection. */
    private void look() {
        float d = VeinRich.density();
        boolean corrects = !has(RICH_UNCORRECTED), edits = !has(RICH_READ_ONLY), scrolls = has(RICH_SCROLLS);
        int t;
        switch (Math.min(keyboard, 7)) {
            case 1: t = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS; break;
            case 2: t = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI; break;
            default: t = InputType.TYPE_CLASS_TEXT;
        }
        switch (capitals) {
            case 0: t |= InputType.TYPE_TEXT_FLAG_CAP_SENTENCES; break;
            case 2: t |= InputType.TYPE_TEXT_FLAG_CAP_WORDS; break;
            case 3: t |= InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS; break;
            default: break;
        }
        t |= InputType.TYPE_TEXT_FLAG_MULTI_LINE | (corrects ? InputType.TYPE_TEXT_FLAG_AUTO_CORRECT : InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        int ime = EditorInfo.IME_ACTION_NONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_ENTER_ACTION;
        if (keyboard == 7) ime |= EditorInfo.IME_FLAG_FORCE_ASCII;
        // Asking for the keyboard again ends what it is in the middle of, so only when it changes.
        boolean fresh = t != text.getInputType() || ime != text.getImeOptions() || edits != text.edits;
        if (fresh) {
            int a = text.getSelectionStart(), b = text.getSelectionEnd();
            writing = true;
            try {
                text.setRawInputType(t);
                text.setImeOptions(ime);
                text.setHorizontallyScrolling(false);
                text.setMaxLines(Integer.MAX_VALUE);
                if (a >= 0 && b >= 0 && Math.max(a, b) <= text.length()) text.setSelection(a, b);
            } finally { writing = false; }
        }
        text.edits = edits;
        text.setShowSoftInputOnFocus(edits);
        text.setCursorVisible(edits);
        text.setVerticalScrollBarEnabled(scrolls);
        text.setPadding(Math.round(padL * d), Math.round(padT * d), Math.round(padR * d), Math.round(padB * d));
        text.label = label; // a field's content description would be read in place of its text
        recolor();
        if (fresh && text.isFocused()) {
            InputMethodManager imm = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) imm.restartInput(text);
        }
    }
    /** The colors of the look as it is now: caret, selection, and every span's. */
    void recolor() {
        dark = VeinRich.dark(getContext());
        int sel = selection.argb(), car = caret.argb();
        int tint = car != 0 ? car : sel != 0 ? sel : VeinRich.color(4, 4);
        text.setHighlightColor(sel != 0 ? ((sel >>> 24) == 0xFF ? (sel & 0x00FFFFFF) | 0x55000000 : sel) : (tint & 0x00FFFFFF) | 0x55000000);
        if (Build.VERSION.SDK_INT >= 29) {
            final int w = Math.max(1, Math.round(2 * VeinRich.density()));
            text.setTextCursorDrawable(new android.graphics.drawable.ColorDrawable(tint | 0xFF000000) { @Override public int getIntrinsicWidth() { return w; } });
        }
        Editable st = storage();
        for (VeinRichEditStyle.Run x : st.getSpans(0, st.length(), VeinRichEditStyle.Run.class)) x.resolve();
        for (VeinRichEditStyle.Line x : st.getSpans(0, st.length(), VeinRichEditStyle.Line.class)) x.base.resolve();
        if (tail != null) tail.base.resolve();
        if (typing != null) { typing.resolve(); typeLook(); }
        text.invalidate();
    }
    /** What is typed where the text has no look of its own, at the end of an empty paragraph, looks like the document says. */
    private void typeLook() {
        VeinRichEditStyle.Run x = typing;
        if (x == null || composing()) return;
        if (text.getTypeface() != x.face) text.setTypeface(x.face);
        if (text.getTextSize() != x.shown()) text.setTextSize(TypedValue.COMPLEX_UNIT_PX, x.shown());
        if (text.getCurrentTextColor() != x.fgArgb) text.setTextColor(x.fgArgb);
    }

    // ---- After a change

    void later() {
        if (waiting) return;
        waiting = true;
        Vein.main.post(this::settle);
    }
    private void settle() {
        waiting = false;
        if (gone) return;
        Editable st = storage();
        Layout lay = text.getLayout();
        HashMap<Integer, VeinRichEditNode> nodes = new HashMap<>();
        ArrayList<VeinRichEditNode> spots = new ArrayList<>();
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (!(k instanceof VeinRichEditNode)) continue;
            VeinRichEditNode n = (VeinRichEditNode) k;
            if (n.spot) spots.add(n); else nodes.put(n.number, n);
        }
        VeinRichEditStyle.Spot[] all = st.getSpans(0, st.length(), VeinRichEditStyle.Spot.class);
        // Room in the text as large as the app's views.
        writing = true;
        try {
            for (VeinRichEditStyle.Spot s : all) {
                VeinRichEditNode n = s.words == null && s.number != 0 ? nodes.get(s.number) : null;
                if (n == null || n.getWidth() == 0 || (n.getWidth() == s.w && n.getHeight() == s.h)) continue;
                s.w = n.getWidth(); s.h = n.getHeight();
                st.setSpan(s, st.getSpanStart(s), st.getSpanEnd(s), st.getSpanFlags(s));
            }
        } finally { writing = false; }
        if (lay == null) { if (!slid) { slid = true; text.post(this::later); } return; }
        slid = false;
        if (!has(RICH_SCROLLS) && (text.getScrollX() != 0 || text.getScrollY() != 0)) text.scrollTo(0, 0);
        float scroll = text.getScrollY();
        int left = text.getTotalPaddingLeft(), top = text.getTotalPaddingTop();
        for (VeinRichEditStyle.Spot s : all) {
            VeinRichEditNode n = s.words == null && s.number != 0 ? nodes.remove(s.number) : null;
            if (n == null) continue;
            int o = st.getSpanStart(s);
            if (o < 0) continue;
            int line = lay.getLineForOffset(o);
            n.moveTo(left + lay.getPrimaryHorizontal(o), top + lay.getLineBaseline(line) - s.h, scroll);
            if (n.getVisibility() != VISIBLE) n.setVisibility(VISIBLE);
        }
        for (VeinRichEditNode b : spots) {
            if (b.place < 0) { b.stay(scroll); continue; }
            RectF p = rectFor(Math.min(b.place, st.length()), Math.min(b.place, st.length()));
            b.moveTo(b.line ? left : p.left, p.top, scroll);
        }
        // Its atom is gone; the next frame has no view for it.
        for (VeinRichEditNode n : nodes.values()) n.setVisibility(INVISIBLE);
        measure();
        boolean focused = text.isFocused();
        if (has(RICH_WANTS)) { if (focused) emit(ON_FOCUS, 1, null); else focus(); }
        else if (has(RICH_LEAVES) && focused) leave();
        int a = text.getSelectionStart(), z = text.getSelectionEnd();
        if (focused && !composing && !dirty && (has(RICH_LISTS) || a != z) && !rectFor(Math.min(a, z), Math.max(a, z)).equals(toldBox)) tell();
        hold();
        text.invalidate();
    }
    /** The text scrolled: what is over it goes along. */
    void slide() {
        float scroll = text.getScrollY();
        for (int i = 0; i < getChildCount(); i++) { View k = getChildAt(i); if (k instanceof VeinRichEditNode) ((VeinRichEditNode) k).slide(scroll); }
        hold();
    }
    private void focus() {
        Vein.main.post(() -> {
            if (gone || !isAttachedToWindow() || !has(RICH_WANTS) || text.isFocused()) return;
            if (text.requestFocus() && text.edits) {
                InputMethodManager imm = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
                if (imm != null) imm.showSoftInput(text, 0);
            }
        });
    }
    private void leave() {
        Vein.main.post(() -> {
            if (gone || !has(RICH_LEAVES) || !text.isFocused()) return;
            InputMethodManager imm = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) imm.hideSoftInputFromWindow(text.getWindowToken(), 0);
            text.clearFocus();
        });
    }

    /** How tall the text is, how wide it would be, the width it has and its widest view, when that changed. */
    private void measure() {
        Layout lay = text.getLayout();
        float d = VeinRich.density();
        int width = text.getWidth() - text.getTotalPaddingLeft() - text.getTotalPaddingRight();
        if (lay == null || width <= 0) return;
        float h = (float) Math.ceil(lay.getHeight() / d) + padT + padB, w = (float) Math.floor(width / d);
        boolean cell = has(RICH_CELL);
        float nat = 0;
        if (cell) nat = storage().length() > 0 ? unwrapped() : 0;
        else for (int i = 0; i < lay.getLineCount(); i++) nat = Math.max(nat, lay.getLineWidth(i));
        if (!cell) nat = (float) Math.ceil(nat / d);
        float wide = widest();
        if (w == sizeW && h == sizeH && Math.abs(nat - natural) < 0.5f && wide == widest) return;
        if (w == sizeW && h == sizeH && !cell) return;
        sizeW = w; sizeH = h; natural = nat; widest = wide;
        emit(ON_SIZE, 0, new VeinRich.Out().f32(h).f32(nat).f32(w).f32(wide).bytes());
    }
    /** How wide the text is without wrapping, in points, but for the views that are blocks of their own. */
    private float unwrapped() {
        Editable st = storage();
        TextPaint p = text.getPaint();
        float most = 0;
        String s = st.toString();
        int at = 0, n = s.length();
        while (at <= n) {
            int end = s.indexOf('\n', at);
            if (end < 0) end = n;
            VeinRichEditStyle.Line l = lineAt(at);
            boolean solid = l != null && (l.flags & VeinRichEditStyle.LINE_SOLID) != 0;
            if (!solid && end > at) most = Math.max(most, Layout.getDesiredWidth(st, at, end, p) + (l == null ? 0 : l.inset + l.tail));
            at = end + 1;
        }
        return (float) Math.ceil(most / VeinRich.density());
    }
    /** Where the widest view in a line of text ends, in a cell. */
    private float widest() {
        if (!has(RICH_CELL)) return 0;
        Editable st = storage();
        float most = 0;
        for (VeinRichEditStyle.Spot s : st.getSpans(0, st.length(), VeinRichEditStyle.Spot.class)) {
            if (s.number == 0 || s.words != null) continue;
            VeinRichEditStyle.Line l = lineAt(st.getSpanStart(s));
            if (l != null && (l.flags & VeinRichEditStyle.LINE_SOLID) == 0) most = Math.max(most, (float) Math.ceil((l.inset + s.w + l.tail) / VeinRich.density()));
        }
        return most;
    }

    // ---- The grip beside the caret's paragraph

    private void hold() {
        boolean shows = has(RICH_GRIPS) && text.isFocused();
        if (shows && grip == null) { grip = new VeinRichEditGrip(getContext(), this); addView(grip, new Frame()); }
        if (grip == null) return;
        grip.setVisibility(shows ? VISIBLE : INVISIBLE);
        if (!shows) return;
        int sel = Math.max(0, text.getSelectionStart());
        int at = paragraphStart(Math.min(sel, storage().length()));
        grip.at = at;
        RectF r = rectFor(at, at);
        float d = VeinRich.density();
        int w = Math.round(16 * d), h = Math.round(20 * d);
        float cx = has(RICH_FROM_RIGHT) ? Math.min(getWidth() - padR * d + 12 * d, getWidth() - 8 * d) : Math.max(padL * d - 12 * d, 8 * d);
        int x = Math.round(cx - w / 2f), y = Math.round(r.centerY() - text.getScrollY() - h / 2f);
        VeinBox.place(grip, x, y, x + w, y + h);
    }

    // ---- What the user does

    /** An edit of the text, before it is made: what goes and how much comes. */
    void processed(int at, int removed, int added) {
        if (writing) return;
        if (!dirty) { dirty = true; lostAt = at; lostLen = removed; put = added; return; }
        // Two edits make one that covers both.
        int lo = Math.min(lostAt, at), hi = Math.max(lostAt + put, at + removed);
        lostLen = lostLen + (hi - lo - put);
        put = hi - lo - removed + added;
        lostAt = lo;
    }
    private void edit(int at, int len, String s, boolean own) {
        sent = ++edits;
        VeinRich.Out o = new VeinRich.Out().u32(rev).u32(sent).u32(at).u32(len);
        if (own) { int[] sel = anchored(); o.u32(sel[0]).u32(sel[1]); } else o.u32(-1).u32(-1);
        o.str(s);
        emit(ON_EDIT, 0, o.bytes());
    }
    void flush() {
        if (!dirty || composing()) return;
        dirty = false;
        Editable st = storage();
        String now = st.toString();
        int total = now.length();
        int at = lostAt, n = lostLen;
        int from = Math.min(at, total), p = Math.min(put, total - from);
        // Only the letters that differ from what the document has go.
        if (at + n <= shown.length()) {
            int a = 0, z = 0;
            while (a < n && a < p && shown.charAt(at + a) == now.charAt(from + a)) a++;
            while (z < n - a && z < p - a && shown.charAt(at + n - z - 1) == now.charAt(from + p - z - 1)) z++;
            if (a > 0 && Character.isHighSurrogate(now.charAt(from + a - 1))) a--;
            if (z > 0 && from + p - z < total && Character.isLowSurrogate(now.charAt(from + p - z))) z--;
            at += a; n -= a + z; from += a; p -= a + z;
        }
        String s = now.substring(from, from + Math.max(0, p));
        shown = now;
        if (n == 0 && s.isEmpty()) { moved(); return; }
        toldA = Math.min(text.getSelectionStart(), text.getSelectionEnd()); toldB = Math.max(text.getSelectionStart(), text.getSelectionEnd());
        edit(at, n, s, true);
    }
    /** After an input method's change, or one of the keys: tells what was typed once nothing is composed. */
    void changed() {
        composing(composing());
        flush();
        later();
    }
    private void composing(boolean now) {
        if (now == composing) return;
        composing = now;
        emit(ON_COMPOSE, now ? 1 : 0, null);
        if (now) return;
        flush();
        byte[] h = held;
        held = null;
        if (h != null) set(h);
        typeLook();
    }
    void moved() {
        if (writing || dirty || composing() || !text.isFocused()) return;
        int a = Math.min(text.getSelectionStart(), text.getSelectionEnd()), b = Math.max(text.getSelectionStart(), text.getSelectionEnd());
        if (a == toldA && b == toldB) return;
        tell();
    }
    private void tell() {
        int a = Math.min(text.getSelectionStart(), text.getSelectionEnd()), b = Math.max(text.getSelectionStart(), text.getSelectionEnd());
        RectF r = rectFor(a, b);
        toldA = a; toldB = b; toldBox = r;
        float d = VeinRich.density();
        emit(ON_SELECT, 0, withSelection().f32(r.left / d).f32(r.top / d).f32(r.width() / d).f32(r.height() / d).bytes());
    }
    void focused(boolean now) {
        if (!now) flush();
        emit(ON_FOCUS, now ? 1 : 0, null);
        emit(VeinRich.ON_FOCUS, now ? 1 : 0, null);
        toldA = toldB = NOWHERE;
        // The press that gave it the focus places the caret first.
        if (now) Vein.main.post(this::moved);
        hold();
        text.invalidate();
    }

    /** What most reports begin with. */
    private VeinRich.Out body() { return new VeinRich.Out().u32(rev).u32(sent); }
    private int[] anchored() {
        int a = text.getSelectionStart(), h = text.getSelectionEnd();
        return new int[] { Math.max(0, a), Math.max(0, h) };
    }
    private VeinRich.Out withSelection() { int[] s = anchored(); return body().u32(s[0]).u32(s[1]); }

    static boolean joint(char c) { return c == '\n' || c == '￼'; }
    private boolean joined(int a, int b) {
        Editable st = storage();
        for (int i = a; i < Math.min(b, st.length()); i++) if (joint(st.charAt(i))) return true;
        return false;
    }
    private static boolean hasJoint(CharSequence s) { for (int i = 0; i < s.length(); i++) if (joint(s.charAt(i))) return true; return false; }
    VeinRichEditStyle.Line lineAt(int at) {
        Editable st = storage();
        if (at >= st.length() && (st.length() == 0 || st.charAt(st.length() - 1) == '\n')) return tail;
        VeinRichEditStyle.Line[] all = st.getSpans(at, Math.min(at + 1, st.length()), VeinRichEditStyle.Line.class);
        VeinRichEditStyle.Line best = null;
        for (VeinRichEditStyle.Line l : all) if (st.getSpanStart(l) <= at && (st.getSpanEnd(l) > at || st.getSpanEnd(l) == st.length())) best = l;
        return best != null ? best : all.length > 0 ? all[0] : tail;
    }
    int paragraphStart(int at) {
        Editable st = storage();
        int i = Math.min(at, st.length());
        while (i > 0 && st.charAt(i - 1) != '\n') i--;
        return i;
    }
    int paragraphEnd(int at) {
        Editable st = storage();
        int i = Math.min(at, st.length());
        while (i < st.length() && st.charAt(i) != '\n') i++;
        return i;
    }
    /** The `Line` over the paragraph a place is in, or the tail's. */
    private VeinRichEditStyle.Line paragraphLine(int at) { return lineAt(paragraphStart(at)); }

    /** Whether the view may make this change itself; if not the document was asked to. Called before the change. */
    boolean allows(CharSequence s, int a, int b) {
        if (writing) return true;
        if (has(RICH_READ_ONLY)) return false;
        if (b > storage().length()) return false;
        VeinRichEditStyle.Line l = paragraphLine(a);
        boolean solid = l != null && (l.flags & (VeinRichEditStyle.LINE_SOLID | VeinRichEditStyle.LINE_RULE)) != 0;
        if (!solid && !joined(a, b) && !hasJoint(s)) return true;
        if (s.length() == 0 && a == b) return false;
        flush();
        edit(a, b - a, s.toString(), false);
        return false;
    }
    /** Whether deleting from the selection is the document's to do. */
    boolean joins(boolean forward) {
        int a = Math.min(text.getSelectionStart(), text.getSelectionEnd()), b = Math.max(text.getSelectionStart(), text.getSelectionEnd());
        if (has(RICH_TAKES_BACK) || has(RICH_DELETES)) return true;
        if (b > a) return joined(a, b);
        Editable st = storage();
        int n = st.length();
        if (forward) return a >= n || joint(st.charAt(a));
        return a == 0 || joint(st.charAt(a - 1));
    }
    /** Whether an arrow past the end of the text has somewhere to go: out of a cell, or past code and atoms. */
    private boolean closed(int at) {
        VeinRichEditStyle.Line l = paragraphLine(at);
        return has(RICH_CELL) || (l != null && (l.flags & (VeinRichEditStyle.LINE_SOLID | VeinRichEditStyle.LINE_RULE | VeinRichEditStyle.LINE_CODE)) != 0);
    }
    private boolean solidAt(int at) {
        if (at < 0 || at > storage().length()) return false;
        VeinRichEditStyle.Line l = paragraphLine(at);
        return l != null && (l.flags & VeinRichEditStyle.LINE_SOLID) != 0;
    }
    /** Whether the arrow named has nowhere to go in the text. */
    boolean leaves(String arrow) {
        if (has(RICH_READ_ONLY) || composing()) return false;
        boolean grows = arrow.startsWith("shift+");
        if (grows) {
            if (!has(RICH_CELL)) return false;
            if (has(RICH_TAKES_BACK)) return true;
            arrow = arrow.substring(6);
        }
        int a = Math.min(text.getSelectionStart(), text.getSelectionEnd()), b = Math.max(text.getSelectionStart(), text.getSelectionEnd());
        if (b > a && !grows) return false;
        Editable st = storage();
        int n = st.length();
        int at = Math.max(0, text.getSelectionEnd());
        int ps = paragraphStart(at), pe = paragraphEnd(at);
        VeinRichEditStyle.Line l = paragraphLine(at);
        boolean sideways = arrow.equals("left") || arrow.equals("right");
        boolean on = sideways ? arrow.equals("right") != (l != null && l.rtl) : arrow.equals("down");
        if (sideways) {
            if (at == (on ? n : 0)) return closed(at);
            if (grows) return false;
            if (on) return at == pe && pe < n && solidAt(pe + 1);
            return at == ps && ps > 0 && solidAt(ps - 1);
        }
        Layout lay = text.getLayout();
        if (lay == null) return false;
        int line = lay.getLineForOffset(at);
        int edge = lay.getLineForOffset(on ? pe : ps);
        if (line != edge) return false;
        boolean ends = on ? pe >= n : ps == 0;
        if (ends || grows) return ends && closed(at);
        return solidAt(on ? pe + 1 : ps - 1);
    }
    /** The arrow as the document knows it: "right" is on in the text, and with Shift to the next column of a table. */
    String onward(String arrow) {
        boolean grows = arrow.startsWith("shift+");
        boolean left = arrow.endsWith("left"), right = arrow.endsWith("right");
        if (!left && !right) return arrow;
        VeinRichEditStyle.Line l = paragraphLine(Math.max(0, text.getSelectionStart()));
        boolean rtl = grows ? has(RICH_FROM_RIGHT) : l != null && l.rtl;
        if (!rtl) return arrow;
        return grows ? (left ? "shift+right" : "shift+left") : left ? "right" : "left";
    }
    void key(String name) {
        flush();
        emit(ON_KEY, 0, withSelection().str(name).bytes());
    }
    void paste(boolean plain, String own, String html, String words, ArrayList<String> files) {
        if (has(RICH_READ_ONLY)) return;
        flush();
        VeinRich.Out o = withSelection().u32(plain ? 1 : 0).str(own).str(html).str(words).u32(files.size());
        for (String f : files) o.str(f);
        emit(ON_PASTE, 0, o.bytes());
    }
    void copy(boolean cut) {
        flush();
        emit(ON_COPY, cut && !has(RICH_READ_ONLY) ? 1 : 0, withSelection().bytes());
    }
    private void place(int at, int code) { flush(); emit(code, 0, body().u32(at).bytes()); }
    void check(int at) { place(at, ON_CHECK); }
    void follow(int at) { place(at, ON_LINK); }
    void grip(int at) { place(at, ON_GRIP); }
    void click(int at, int clicks, int keys) { flush(); emit(ON_CLICK, 0, body().u32(at).u32(clicks).u32(keys).bytes()); }
    void carry(int a, int b, int at, boolean again) { flush(); emit(ON_MOVE, 0, body().u32(a).u32(b).u32(at).u32(again ? 1 : 0).bytes()); }
    /** Moves the block at one place to before the one at another, `NOWHERE` for the end. */
    void shift(int at, int to) { flush(); emit(ON_SHIFT, 0, body().u32(at).u32(to).bytes()); }

    /** Takes what the clipboard holds: the editor's own JSON, HTML, text, and pictures as files of their own. */
    void take(boolean plain) {
        if (has(RICH_READ_ONLY)) return;
        ClipboardManager cm = (ClipboardManager) getContext().getSystemService(Context.CLIPBOARD_SERVICE);
        ClipData clip = cm == null ? null : cm.getPrimaryClip();
        if (clip == null) return;
        takeClip(clip, plain);
    }
    void takeClip(ClipData clip, boolean plain) {
        String own = "", html = "";
        StringBuilder words = new StringBuilder();
        ArrayList<String> files = new ArrayList<>();
        Context c = getContext();
        for (int i = 0; i < clip.getItemCount(); i++) {
            ClipData.Item it = clip.getItemAt(i);
            Intent in = it.getIntent();
            String o = in == null ? null : in.getStringExtra(TYPE);
            if (o != null && own.isEmpty()) own = o;
            String h = it.getHtmlText();
            if (h != null) html += h;
            CharSequence t = it.getText();
            Uri u = it.getUri();
            String type = u == null ? null : c.getContentResolver().getType(u);
            if (t != null) { if (words.length() > 0) words.append('\n'); words.append(t); }
            else if (u != null && type != null && !type.startsWith("text/")) { String f = copied(u); if (f != null) files.add(f); }
            else if (u != null) { CharSequence k = it.coerceToText(c); if (k != null) { if (words.length() > 0) words.append('\n'); words.append(k); } }
        }
        paste(plain, own, html, words.toString(), files);
    }
    /** A file the clipboard or a drop points at, copied to a folder of its own in the cache, so that it has its name. */
    private String copied(Uri u) {
        Context c = getContext();
        String name = u.getLastPathSegment();
        if (name == null || name.isEmpty() || name.contains("/")) name = "Pasted file";
        File dir = new File(c.getCacheDir(), "vein-rich/" + UUID.randomUUID());
        if (!dir.mkdirs()) return null;
        File to = new File(dir, name);
        try (InputStream in = c.getContentResolver().openInputStream(u); OutputStream out = new FileOutputStream(to)) {
            if (in == null) return null;
            byte[] b = new byte[16384];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
            return to.getPath();
        } catch (Exception e) { return null; }
    }

    // ---- Places in the text

    /** The box of `a` to `b`, or of the caret at `a`, in pixels of the content (scrolled away included). */
    RectF rectFor(int a, int b) {
        Layout lay = text.getLayout();
        RectF r = new RectF();
        if (lay == null) return r;
        int n = storage().length();
        a = Math.max(0, Math.min(a, n)); b = Math.max(a, Math.min(b, n));
        float x0 = text.getTotalPaddingLeft(), y0 = text.getTotalPaddingTop();
        if (b > a) {
            int la = lay.getLineForOffset(a), lb = lay.getLineForOffset(b - 1);
            float left, right;
            if (la == lb) { float p = lay.getPrimaryHorizontal(a), q = lb == lay.getLineForOffset(b) ? lay.getPrimaryHorizontal(b) : lay.getLineRight(lb); left = Math.min(p, q); right = Math.max(p, q); }
            else { left = Float.MAX_VALUE; right = 0; for (int i = la; i <= lb; i++) { left = Math.min(left, lay.getLineLeft(i)); right = Math.max(right, lay.getLineRight(i)); } }
            float[] top = rowOf(lay, la, a), bottom = rowOf(lay, lb, b - 1);
            r.set(x0 + left, y0 + top[0], x0 + Math.max(right, left + 1), y0 + bottom[1]);
            return r;
        }
        int line = lay.getLineForOffset(a);
        float x = lay.getPrimaryHorizontal(a);
        float[] row = rowOf(lay, line, a);
        r.set(x0 + x, y0 + row[0], x0 + x + VeinRich.density(), y0 + row[1]);
        return r;
    }
    /** The top and bottom of the letters on a line at a place, without the room a paragraph has above or below. */
    float[] rowOf(Layout lay, int line, int at) {
        Editable st = storage();
        float asc = 0, desc = 0;
        VeinRichEditStyle.Run[] runs = st.getSpans(at, Math.min(at + 1, st.length()), VeinRichEditStyle.Run.class);
        VeinRichEditStyle.Run x = runs.length > 0 ? runs[runs.length - 1] : null;
        if (x == null) { VeinRichEditStyle.Line l = lineAt(at); x = l == null ? typing : l.base; }
        if (x != null) { asc = x.ascent(); desc = x.descent(); }
        else { android.graphics.Paint.FontMetrics m = text.getPaint().getFontMetrics(); asc = -m.ascent; desc = m.descent; }
        float base = lay.getLineBaseline(line);
        return new float[] { base - asc, base + desc };
    }

    // ---- Telling the app: after what Java is in the middle of, in order

    private void emit(int code, float b, byte[] body) {
        queue.add(new Object[] { code, b, body });
        if (queue.size() == 1 && !draining) Vein.main.post(this::drain);
    }
    private void drain() {
        if (draining) return;
        draining = true;
        try {
            while (!queue.isEmpty()) {
                Object[] e = queue.poll();
                if (!gone) VeinRich.emit(this, (Integer) e[0], (Float) e[1], (byte[]) e[2]);
            }
        } finally { draining = false; }
    }
}
