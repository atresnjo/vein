package io.github.atresnjo.vein;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.text.InputType;
import android.view.ActionMode;
import android.view.GestureDetector;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.OverScroller;
import java.util.ArrayList;

/**
 * The terminal of base/term.blood, `term`: the rows of `Term.draw` as they are described, scrolled whole rows at a time
 * inside the view, and what the user types, pastes, presses and selects told back as events 6700 to 6708. It draws
 * itself and scrolls by itself; the keyboard writes into it through `VeinTermInput`. What a program prints and what it
 * gets is the app's: Android runs no shell for it (docs/android.md).
 */
final class VeinTerm extends View implements VeinFieldConnection.Listener, VeinTextHandle.Owner, VeinFieldKeys.Editor, VeinAccessParts.Parts {
    static final int SIZE = 6700, SEEN = 6701, TYPED = 6702, KEY = 6703, PASTE = 6704, PRESS = 6705, SELECT = 6706, ALL = 6707, COPY = 6708;
    /** The colors of facet 570, by place. */
    private static final int TEXT = 0, BACK = 1, AT_CURSOR = 2, SELECTION = 3, ANSI = 4;
    private static final int HAS_CURSOR = 1, FOLLOWS = 2;
    /** Keys that are down with another, as host/shared/term.blood counts them. */
    private static final int SHIFT = 1, CONTROL = 2, OPTION = 4, COMMAND = 8;

    final int slot;

    // ---- The look (facet 570), in pixels
    private String font;
    private float size, made, row = 18, left, top, right, bottom, cell = 8, base, under = 1, strike;
    private int shape;
    private byte[] looked;
    private final VeinRich.Pair[] colors = new VeinRich.Pair[20];
    private final Paint[] faces = new Paint[4];
    private final boolean[] even = new boolean[4];
    private final Paint fill = new Paint();

    // ---- What `Term.draw` described last
    private byte[] args;
    private boolean pending, picked;
    private int gone, lines, cols, rowsOfScreen, flags, cursorShape, cursorLine, cursorCol;
    private int fromLine, fromCol, toLine, toCol, turn, topLine, first;
    private ArrayList<VeinTermRow> known = new ArrayList<>();

    // ---- What shows
    private int fitCols, high;     // what fits, as Blood was told
    private float layTop;          // room above the rows, where whole rows leave some
    private float scrollY, seenH;
    private boolean follows = true, told, toldFollows;
    private int toldRows, turned, goneSeen;
    private float over;            // how far the keyboard covers it from below
    private final OverScroller flinger;
    private final GestureDetector touches;
    private boolean touching, selecting, byTouch;

    // ---- Typing
    private String composed = "";
    private VeinTermInput input;
    private VeinTextHandle startHandle, endHandle;
    private ActionMode menu;

    private VeinTerm(Context c, int slot) {
        super(c);
        this.slot = slot;
        for (int i = 0; i < colors.length; i++) colors[i] = new VeinRich.Pair();
        fill.setStyle(Paint.Style.FILL);
        setFocusable(true);
        setFocusableInTouchMode(true);
        setClickable(true);
        // Touches go through `gestures`; this is TalkBack's and Switch Access's double tap, which a clickable view
        // without a listener would swallow.
        setOnClickListener(v -> tapped());
        setLongClickable(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
        flinger = new OverScroller(c);
        touches = new GestureDetector(c, gestures);
        touches.setIsLongpressEnabled(true);
        row = 18 * VeinRich.density();
        faces(null, 13);
        VeinDraw.looks(this);
    }

    // ---- What the host calls

    static View make(int slot) { return new VeinTerm(Vein.context, slot); }
    /** The node's arguments: what `Term.draw` wrote. Shown once the batch is applied (`settle`). */
    static void set(View v, byte[] b) { if (v instanceof VeinTerm) { VeinTerm t = (VeinTerm) v; t.args = b; t.pending = true; } }
    /** Facet 570: the font, its size and the rows' height, the room around the rows, the cursor's shape, the colors. */
    static void look(View v, byte[] b) { if (v instanceof VeinTerm) ((VeinTerm) v).look(b); }
    static void settle(View v) { if (v instanceof VeinTerm) ((VeinTerm) v).settle(); }
    static void gone(View v) { if (v instanceof VeinTerm) ((VeinTerm) v).ended(); }

    private float dp() { return VeinRich.density(); }

    private void look(byte[] b) {
        looked = b;
        VeinRich.In in = new VeinRich.In(b);
        String name = in.str();
        float size = in.f32();
        if (!(size >= 1)) size = 13;
        size = Math.min(size, 200);
        float rowPt = Math.min(Math.max(in.f32(), 4), 400);
        left = in.f32() * dp(); top = in.f32() * dp(); right = in.f32() * dp(); bottom = in.f32() * dp();
        shape = in.u32();
        for (int i = 0; i < 20; i++) colors[i] = in.color();
        row = Math.max(1, rowPt * dp());
        if (faces[0] == null || size != this.size || made != dp() || !name.equals(font)) faces(name, size);
        Paint.FontMetrics m = faces[0].getFontMetrics();
        float ascent = -m.ascent, descent = m.descent;
        base = Math.round((row - ascent - descent) / 2 + ascent);
        under = Math.max(1, Math.round(size / 13)) * dp();
        Rect x = new Rect();
        faces[0].getTextBounds("x", 0, 1, x);
        strike = Math.round(x.height() / 2f);
        invalidate();
    }
    private void faces(String name, float size) {
        font = name == null ? "" : name;
        this.size = size;
        made = dp();
        for (int i = 0; i < 4; i++) {
            boolean bold = (i & 1) != 0, italic = (i & 2) != 0;
            Typeface t = VeinTextFonts.face(font, bold ? 700 : 400, italic, font.isEmpty());
            Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
            p.setTypeface(t);
            p.setTextSize(size * dp());
            if (bold && (t == null || !t.isBold())) p.setFakeBoldText(true);
            if (italic && (t == null || !t.isItalic())) p.setTextSkewX(-0.25f);
            faces[i] = p;
        }
        cell = Math.max(faces[0].measureText("M"), 1);
        for (int i = 0; i < 4; i++) even[i] = Math.abs(faces[i].measureText("W") - cell) < 0.01f && Math.abs(faces[i].measureText("i") - cell) < 0.01f;
    }

    /** Shows what came with the last batch, then fits and scrolls. */
    private void settle() {
        if (pending) build();
        boolean was = picked;
        picked = false;
        fit();
        if (was) selectionChanged();
        invalidate();
    }
    private void build() {
        pending = false;
        byte[] b = args;
        if (b == null || b.length < 64) return;
        VeinRich.In in = new VeinRich.In(b);
        int g = in.u32(), n = in.u32(), c = in.u32(), r = in.u32(), f = in.u32(), sh = in.u32(), cl = in.u32(), cc = in.u32();
        int fl = in.u32(), fc = in.u32(), tl = in.u32(), tc = in.u32(), tu = in.u32(), tp = in.u32(), fi = in.u32(), count = in.u32();
        // Lines count from the first that is kept; a selection that only moved with them is the same one.
        picked = fromLine - gone != fl - g || toLine - gone != tl - g || fromCol != fc || toCol != tc;
        if (sh != cursorShape) invalidate();
        gone = g; lines = n; cols = c; rowsOfScreen = r; flags = f; cursorShape = sh; cursorLine = cl; cursorCol = cc;
        fromLine = fl; fromCol = fc; toLine = tl; toCol = tc; turn = tu; topLine = tp; first = fi;
        // Rows that are the same as before keep what was made of them, wherever they went.
        ArrayList<VeinTermRow> rows = new ArrayList<>(count);
        java.util.HashMap<String, VeinTermRow> old = new java.util.HashMap<>();
        for (VeinTermRow k : known) old.put(key(k.body), k);
        for (int i = 0; i < count && in.more(); i++) {
            byte[] body = in.blob();
            VeinTermRow k = old.get(key(body));
            rows.add(k != null ? k : new VeinTermRow(body));
        }
        known = rows;
        VeinAccessParts.changed(this);
    }
    private static String key(byte[] b) { return new String(b, java.nio.charset.StandardCharsets.ISO_8859_1); }

    private void ended() {
        dismissHandles();
        if (menu != null) { ActionMode m = menu; menu = null; m.finish(); }
        flinger.forceFinished(true);
    }

    // ---- Fitting and scrolling

    private float height() { return lines * row; }

    /** Whole rows, above the keyboard, with what is left over at the top. The end is in sight again after each change when it was before. */
    private void fit() {
        float w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0 || faces[0] == null) return;
        keyboard();
        float room = h - over;
        int c = (int) Math.min(Math.max((w - left - right) / cell + 0.001f, 1), 2000);
        int n = (int) Math.min(Math.max((room - top - bottom) / row + 0.001f, 1), 1000);
        if (c != fitCols || n != high) {
            // Where it is scrolled to has to be known before the lines wrap anew.
            if (fitCols != 0) tellSeen(true);
            fitCols = c; high = n;
            emit(SIZE, new VeinRich.Out().u32(c).u32(n).bytes());
        }
        float highPx = high * row;
        layTop = Math.max(room - bottom - highPx, 0);
        float y = wants(highPx);
        // A finger that scrolls is left alone, and what it pulled past the end comes back by itself.
        boolean held = (touching || !flinger.isFinished()) && (!follows || scrollY > y);
        if (y != scrollY && !held) { flinger.forceFinished(true); scrollY = y; }
        see(false);
    }
    /** Where to scroll to for what is seen to stay in sight; `highPx` show. */
    private float wants(float highPx) {
        float end = Math.max(height() - highPx, 0), y = scrollY;
        boolean turnedNow = turn != turned;
        boolean f = turnedNow ? (flags & FOLLOWS) != 0 : follows;
        if (f) y = end;
        else if (turnedNow) y = topLine * row;
        // Lines that went leave the others where they are.
        else if (gone != goneSeen) y -= (gone - goneSeen) * row;
        turned = turn; follows = f; goneSeen = gone;
        return Math.min(Math.max(y, 0), end);
    }
    private float maxScroll() { return Math.max(height() - high * row, 0); }
    /** It was scrolled, by the user when `moved`. */
    private void see(boolean moved) {
        if (high <= 0) return;
        seenH = high * row;
        if (moved) follows = scrollY + seenH >= height() - 1;
        placeHandles();
        tellSeen(false);
        VeinAccessParts.scrolled(this);
        invalidate();
    }
    /** Tells what shows when Blood has to know: whether that is the end, and before rows come in sight that are not there. */
    private void tellSeen(boolean now) {
        if (pending || high == 0 || seenH <= 0) return;
        int topSeen = (int) Math.max(scrollY / row + 0.001f, 0), near = high / 2, end = first + known.size();
        boolean out = !follows && ((first != 0 && topSeen < first + near) || (end < lines && topSeen + high + near > end));
        if (!out && !(now && !follows) && told && toldFollows == follows && toldRows == high) return;
        told = true; toldFollows = follows; toldRows = high;
        emit(SEEN, new VeinRich.Out().u32(follows ? 1 : 0).u32(topSeen).u32(gone).u32(high).bytes());
    }
    private void scrollTo(float y, boolean moved) {
        float to = Math.min(Math.max(y, 0), maxScroll());
        if (to == scrollY) return;
        scrollY = to;
        see(moved);
    }
    @Override public void computeScroll() {
        if (flinger.computeScrollOffset()) { scrollTo(flinger.getCurrY(), true); postInvalidateOnAnimation(); }
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); fit(); }
    /** After another display size a point has other pixels: the cells are made anew, and the same line stays at the top. */
    @Override protected void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        if (made == dp()) return;
        float line = scrollY / row;
        if (looked != null) look(looked); else { row = 18 * dp(); faces(font, size); }
        flinger.forceFinished(true);
        scrollY = line * row;
        // The next ones are as large as the display wants them now.
        dismissHandles();
        startHandle = endHandle = null;
        post(this::fit);
    }

    /** How far the keyboard on the screen covers the view, while it has the focus. */
    private void keyboard() {
        float was = over;
        over = 0;
        WindowInsets in = getRootWindowInsets();
        if (in != null && hasFocus() && getRootView() != null) {
            int keys;
            if (Build.VERSION.SDK_INT >= 30) keys = in.getInsets(WindowInsets.Type.ime()).bottom;
            else keys = Math.max(0, in.getSystemWindowInsetBottom() - in.getStableInsetBottom());
            int[] at = new int[2];
            getLocationInWindow(at);
            float coverFrom = getRootView().getHeight() - keys;
            over = Math.min(Math.max(at[1] + getHeight() - coverFrom, 0), getHeight());
        }
        if (was != over) invalidate();
    }
    @Override public WindowInsets onApplyWindowInsets(WindowInsets in) {
        float was = over;
        keyboard();
        if (was != over) post(this::fit);
        return super.onApplyWindowInsets(in);
    }

    // ---- Where things are, in pixels of the view

    private float x(int col) { return Math.round(left + col * cell); }
    /** The top of a line in the view. */
    private float y(int line) { return layTop + line * row - scrollY; }
    private boolean selects() { return fromLine != toLine || fromCol != toCol; }
    private VeinTermRow rowOf(int line) { int i = line - first; return i >= 0 && i < known.size() ? known.get(i) : null; }
    private int lineAt(float vy) { return (int) Math.min(Math.max(Math.floor((vy - layTop + scrollY) / row), 0), Math.max(lines, 1) - 1); }
    private float colAt(float vx) { return Math.min(Math.max((vx - left) / cell, 0), 1e6f); }

    // ---- Drawing

    /** `packed` is 0 for the terminal's own color `or`, or has a number or red, green and blue as `TermCell` has them. */
    private int ink(int packed, int or) {
        int n = packed & 0xFF, kind = packed >>> 24, own = or;
        if (kind == 1 && n < 16) own = ANSI + n;
        else if (kind != 0) {
            int rgb = packed & 0xFFFFFF;
            if (kind == 1) {
                int v = n - 16;
                rgb = n >= 232 ? (8 + 10 * (n - 232)) * 0x010101 : (level(v / 36) << 16) | (level(v / 6 % 6) << 8) | level(v % 6);
            }
            return 0xFF000000 | rgb;
        }
        return colors[own].argb();
    }
    private static int level(int x) { return x == 0 ? 0 : 55 + 40 * x; }
    private static int faceOf(int style) { return ((style & VeinTermRow.BOLD) != 0 ? 1 : 0) | ((style & VeinTermRow.ITALIC) != 0 ? 2 : 0); }

    @Override protected void onDraw(Canvas c) {
        if (faces[0] == null || high <= 0) return;
        float w = getWidth(), highPx = high * row;
        c.save();
        c.clipRect(0, layTop, w, layTop + highPx);
        int from = (int) Math.max(Math.floor(scrollY / row), 0), to = (int) Math.min(Math.ceil((scrollY + highPx) / row), first + known.size());
        for (int line = Math.max(from, first); line < to; line++) {
            VeinTermRow r = rowOf(line);
            if (r == null) continue;
            int a = 0, b = 0;
            if (selects() && line >= fromLine && line <= toLine) { a = line == fromLine ? fromCol : 0; b = line == toLine ? toCol : cols; }
            c.save();
            c.translate(0, y(line));
            drawRow(c, r, a, b, w);
            c.restore();
        }
        boolean composes = !composed.isEmpty();
        if (composes) drawComposed(c);
        else if ((flags & HAS_CURSOR) != 0) drawCursor(c);
        c.restore();
    }
    private void drawRow(Canvas c, VeinTermRow r, int selFrom, int selTo, float w) {
        for (int i = 0; i < r.count; i++) {
            int style = r.style(i);
            boolean inverse = (style & VeinTermRow.INVERSE) != 0;
            if (!inverse && r.bg(i) == 0) continue;
            int k = ink(inverse ? r.fg(i) : r.bg(i), TEXT);
            if (k == 0) continue;
            fill.setColor(k);
            c.drawRect(x(r.at(i)), 0, x(r.at(i) + r.cells(i)), row, fill);
        }
        if (selTo > selFrom) {
            int k = colors[SELECTION].argb();
            if (k != 0) { fill.setColor(k); c.drawRect(x(selFrom), 0, x(selTo), row, fill); }
        }
        for (int i = 0; i < r.count; i++) {
            int style = r.style(i);
            if ((style & VeinTermRow.HIDDEN) != 0) continue;
            boolean inverse = (style & VeinTermRow.INVERSE) != 0;
            int k = ink(inverse ? r.bg(i) : r.fg(i), inverse ? BACK : TEXT);
            if (k == 0) continue;
            if ((style & VeinTermRow.DIM) != 0) k = (k & 0xFFFFFF) | (Math.round((k >>> 24) * 0.6f) << 24);
            Paint p = faces[faceOf(style)];
            p.setColor(k);
            if (r.units == null) ascii(c, r, i, p, faceOf(style)); else letters(c, r, i, p);
            float x0 = left + r.at(i) * cell, x1 = x0 + r.cells(i) * cell;
            fill.setColor(k);
            if ((style & VeinTermRow.UNDER) != 0) c.drawRect(x0, base + 2 * dp(), x1, base + 2 * dp() + under, fill);
            if ((style & VeinTermRow.STRIKE) != 0) c.drawRect(x0, base - strike - under, x1, base - strike, fill);
        }
    }
    /** Every character starts at its own cell. */
    private void ascii(Canvas c, VeinTermRow r, int run, Paint p, int face) {
        int from = r.at(run), end = Math.min(from + r.cells(run), r.text.length());
        if (end <= from) return;
        if (even[face]) { c.drawText(r.text, from, end, left + from * cell, base, p); return; }
        for (int k = from; k < end; k++) {
            char ch = r.text.charAt(k);
            if (ch <= 32 || ch > 126) continue;
            c.drawText(r.text, k, k + 1, left + k * cell, base, p);
        }
    }
    /** Every character starts at its own cell; what the font has another width for is put in the middle of its cells. */
    private void letters(Canvas c, VeinTermRow r, int run, Paint p) {
        int from = r.at(run), to = from + r.cells(run), x = 0, n = 0;
        for (int i = 0; i < r.units.length && x < to; i++) {
            int u = r.unit(i), units = u >> 1, wide = 1 + (u & 1);
            if (x >= from && n + units <= r.text.length()) {
                char ch = r.text.charAt(n);
                if (!(units == 1 && ch <= 32)) {
                    float width = p.measureText(r.text, n, n + units), spare = wide * cell - width;
                    c.drawText(r.text, n, n + units, left + x * cell + (Math.abs(spare) > 0.01f ? spare / 2 : 0), base, p);
                }
            }
            n += units;
            x += wide;
        }
    }
    private void drawCursor(Canvas c) {
        int k = colors[AT_CURSOR].argb();
        if (k == 0) return;
        VeinTermRow r = rowOf(cursorLine);
        int wide = r == null ? 1 : r.wide(cursorCol);
        float l = x(cursorCol), t = y(cursorLine), rr = x(cursorCol + wide), b = t + row;
        int sh = cursorShape != 0 ? (cursorShape - 1) / 2 : shape;
        float thick = Math.max(2 * dp(), under * 2);
        fill.setColor(k);
        if (!hasFocus()) {
            fill.setStyle(Paint.Style.STROKE);
            fill.setStrokeWidth(Math.max(1, dp()));
            float half = fill.getStrokeWidth() / 2;
            c.drawRect(l + half, t + half, rr - half, b - half, fill);
            fill.setStyle(Paint.Style.FILL);
        } else if (sh == 0) c.drawRect(l, t, rr, b, fill);
        else if (sh == 1) c.drawRect(l, b - thick, rr, b, fill);
        else c.drawRect(l, t, l + thick, b, fill);
    }
    /** At the cursor, or as far before it as it takes to fit. */
    private RectF composedBox() {
        float w = (float) Math.ceil(faces[0].measureText(composed));
        float l = Math.max(Math.min(x(cursorCol), getWidth() - right - w), left);
        return new RectF(l, y(cursorLine), l + w, y(cursorLine) + row);
    }
    private void drawComposed(Canvas c) {
        RectF box = composedBox();
        int back = colors[BACK].argb(), text = colors[TEXT].argb();
        if (back != 0) { fill.setColor(back); c.drawRect(box, fill); }
        if (text == 0) return;
        Paint p = faces[0];
        p.setColor(text);
        c.drawText(composed, box.left, box.top + base, p);
        fill.setColor(text);
        c.drawRect(box.left, box.top + base + 2 * dp(), box.right, box.top + base + 2 * dp() + under, fill);
    }

    // ---- What is told to Blood

    private void emit(int code, byte[] body) { VeinRich.emit(this, code, 0, body); }
    private void say(int code, String s) { if (s != null && !s.isEmpty()) emit(code, VeinRich.utf8(s)); }
    void typed(String s) {
        if ("\n".equals(s) || "\r".equals(s)) key("return");
        else if ("\t".equals(s)) key("tab");
        else say(TYPED, s);
    }
    void key(String chord) { say(KEY, chord); }
    private void paste() {
        ClipboardManager m = (ClipboardManager) getContext().getSystemService(Context.CLIPBOARD_SERVICE);
        ClipData clip = m == null ? null : m.getPrimaryClip();
        if (clip == null || clip.getItemCount() == 0) return;
        StringBuilder all = new StringBuilder();
        for (int i = 0; i < clip.getItemCount(); i++) { CharSequence t = clip.getItemAt(i).coerceToText(getContext()); if (t != null) all.append(t); }
        say(PASTE, all.toString());
    }
    /** An action of the keyboard's own menu. */
    boolean action(int id) {
        if (id == android.R.id.paste || id == android.R.id.pasteAsPlainText) { paste(); return true; }
        if (id == android.R.id.copy) { if (selects()) emit(COPY, null); return true; }
        if (id == android.R.id.selectAll) { byTouch = true; emit(ALL, null); return true; }
        return false;
    }
    private boolean canPaste() {
        ClipboardManager m = (ClipboardManager) getContext().getSystemService(Context.CLIPBOARD_SERVICE);
        return m != null && m.hasPrimaryClip();
    }
    /** The phases of a press: down 0, moved 1, up 2. */
    private void press(int phase, float vx, float vy, int clicks, boolean extends_) {
        emit(PRESS, new VeinRich.Out().u32(phase).u32(lineAt(vy)).u32(gone).f32(colAt(vx)).u32(Math.max(clicks, 1)).u32(extends_ ? 1 : 0).bytes());
    }
    private void select(int fl, int fc, int tl, int tc) {
        emit(SELECT, new VeinRich.Out().u32(gone).u32(fl).u32(fc).u32(tl).u32(tc).bytes());
    }
    void compose(String s) {
        String now = s == null ? "" : s;
        if (now.equals(composed)) return;
        composed = now;
        invalidate();
    }

    // ---- The focus and the keyboard

    @Override public boolean onCheckIsTextEditor() { return true; }
    @Override public InputConnection onCreateInputConnection(EditorInfo info) {
        // Text a program gets as it is typed: no suggestions, no corrections, no capitals; a keyboard rarely composes so.
        info.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        info.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_ACTION_NONE | EditorInfo.IME_FLAG_NO_ENTER_ACTION;
        info.initialSelStart = 0;
        info.initialSelEnd = 0;
        input = new VeinTermInput(this);
        return new VeinFieldConnection(input, this);
    }
    @Override protected void onFocusChanged(boolean gained, int direction, Rect previous) {
        super.onFocusChanged(gained, direction, previous);
        // ON_FOCUS is A6's, for the focus the node declares.
        if (gained) showKeyboard();
        else { compose(""); if (input != null) input.drop(); }
        post(this::fit);
        invalidate();
    }
    private void showKeyboard() {
        InputMethodManager imm = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) post(() -> imm.showSoftInput(this, InputMethodManager.SHOW_IMPLICIT));
    }
    /** What the keyboard composes, or nothing; and what it typed, which goes to the program. From VeinFieldConnection. */
    @Override public void composed() { if (input != null) input.flush(); }
    @Override public boolean enter(boolean breaks, boolean command) {
        if (input != null) input.commitAll();
        key("return");
        return true;
    }

    // ---- Keys

    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (keyed(e)) return true;
        return super.onKeyDown(code, e);
    }
    @Override public boolean onKeyUp(int code, KeyEvent e) { return name(e) != null || e.getUnicodeChar() != 0 || super.onKeyUp(code, e); }
    @Override public boolean onKeyMultiple(int code, int count, KeyEvent e) {
        if (code == KeyEvent.KEYCODE_UNKNOWN && e.getCharacters() != null) { typed(e.getCharacters()); return true; }
        boolean took = false;
        for (int i = 0; i < count; i++) took |= keyed(e);
        return took || super.onKeyMultiple(code, count, e);
    }
    /** The keys it takes, before the nodes around it (`VeinFieldKeys`). */
    @Override public boolean keeps(KeyEvent e) { return keyed(e, false); }
    private boolean keyed(KeyEvent e) { return keyed(e, true); }
    /** Whether it takes the key; `act` does what it does. */
    private boolean keyed(KeyEvent e, boolean act) {
        int keys = (e.isShiftPressed() ? SHIFT : 0) | (e.isCtrlPressed() ? CONTROL : 0) | (e.isAltPressed() ? OPTION : 0) | (e.isMetaPressed() ? COMMAND : 0);
        String named = name(e);
        if (keys == COMMAND && named == null) {
            int c = Character.toLowerCase(e.getUnicodeChar(0));
            if (c == 'c') { if (act && selects()) emit(COPY, null); return true; }
            if (c == 'v') { if (act) paste(); return true; }
            if (c == 'a') { if (act) { byTouch = true; emit(ALL, null); } return true; }
        }
        if (named != null) {
            String chord = chord(keys, named);
            if (chord != null) { if (act) key(chord); return true; }
            if (named.equals("space")) { if (act) typed(" "); return true; }
            return false;
        }
        if ((keys & CONTROL) != 0) {
            int c = e.getUnicodeChar(e.getMetaState() & KeyEvent.META_SHIFT_MASK);
            if (c == 0) c = e.getUnicodeChar(0);
            String chord = c > 0 ? chord(keys, new String(Character.toChars(Character.toLowerCase(c)))) : null;
            if (chord != null) { if (act) key(chord); return true; }
            return false;
        }
        if ((keys & COMMAND) != 0) return false;
        int c = e.getUnicodeChar();
        if (c == 0 || (c & android.view.KeyCharacterMap.COMBINING_ACCENT) != 0) return false;
        if (act) typed(new String(Character.toChars(c)));
        return true;
    }
    /** The names of `View.keys` for keys that type no text. */
    private static String name(KeyEvent e) {
        switch (e.getKeyCode()) {
            case KeyEvent.KEYCODE_DPAD_UP: return "up";
            case KeyEvent.KEYCODE_DPAD_DOWN: return "down";
            case KeyEvent.KEYCODE_DPAD_LEFT: return "left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "right";
            case KeyEvent.KEYCODE_ENTER: case KeyEvent.KEYCODE_NUMPAD_ENTER: case KeyEvent.KEYCODE_DPAD_CENTER: return "return";
            case KeyEvent.KEYCODE_ESCAPE: return "esc";
            case KeyEvent.KEYCODE_TAB: return "tab";
            case KeyEvent.KEYCODE_DEL: return "delete";
            case KeyEvent.KEYCODE_FORWARD_DEL: return "forward";
            case KeyEvent.KEYCODE_MOVE_HOME: return "home";
            case KeyEvent.KEYCODE_MOVE_END: return "end";
            case KeyEvent.KEYCODE_PAGE_UP: return "pageup";
            case KeyEvent.KEYCODE_PAGE_DOWN: return "pagedown";
            case KeyEvent.KEYCODE_SPACE: return "space";
            default:
                if (e.getKeyCode() >= KeyEvent.KEYCODE_F1 && e.getKeyCode() <= KeyEvent.KEYCODE_F12) return "f" + (e.getKeyCode() - KeyEvent.KEYCODE_F1 + 1);
                return null;
        }
    }
    /** What to send for a key, as host/shared/term.blood has it; null for one that types text or belongs to the app. */
    static String chord(int keys, String key) {
        boolean moves = key.equals("left") || key.equals("right") || key.equals("delete");
        if ((keys & COMMAND) != 0) return keys == COMMAND && moves ? "cmd+" + key : null;
        if (named(key)) {
            if ((keys & OPTION) != 0 && moves) return "alt+" + key;
            return (keys & SHIFT) != 0 && key.equals("tab") ? "shift+tab" : key;
        }
        if ((keys & CONTROL) == 0) return null;
        if (key.equals(" ") || key.equals("space")) return "ctrl+space";
        if (key.length() != 1) return null;
        char c = key.charAt(0);
        return (c >= 'a' && c <= 'z') || "@[\\]^_26-/".indexOf(c) >= 0 ? "ctrl+" + key : null;
    }
    private static boolean named(String key) {
        switch (key) {
            case "return": case "delete": case "tab": case "esc": case "forward": case "pageup": case "pagedown":
            case "up": case "down": case "left": case "right": case "home": case "end":
            case "f1": case "f2": case "f3": case "f4": case "f5": case "f6": case "f7": case "f8": case "f9": case "f10": case "f11": case "f12":
                return true;
            default:
                return false;
        }
    }

    // ---- Touches: a tap brings the keyboard, a finger scrolls, a long press selects words and the finger grows it

    private final GestureDetector.SimpleOnGestureListener gestures = new GestureDetector.SimpleOnGestureListener() {
        @Override public boolean onDown(MotionEvent e) { flinger.forceFinished(true); return true; }
        @Override public boolean onSingleTapUp(MotionEvent e) { tapped(); return true; }
        @Override public boolean onScroll(MotionEvent a, MotionEvent b, float dx, float dy) {
            if (selecting) return false;
            if (menu != null) menu.hide(android.view.ViewConfiguration.getDefaultActionModeHideDuration());
            scrollTo(scrollY + dy, true);
            return true;
        }
        @Override public boolean onFling(MotionEvent a, MotionEvent b, float vx, float vy) {
            if (selecting) return false;
            flinger.fling(0, Math.round(scrollY), 0, Math.round(-vy), 0, 0, 0, Math.round(maxScroll()));
            postInvalidateOnAnimation();
            return true;
        }
        @Override public void onLongPress(MotionEvent e) {
            selecting = true;
            byTouch = true;
            performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
            press(0, e.getX(), e.getY(), 2, false);
        }
    };
    @Override public boolean onTouchEvent(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN) { touching = true; getParent().requestDisallowInterceptTouchEvent(true); }
        if (selecting && (a == MotionEvent.ACTION_MOVE || a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL)) {
            press(a == MotionEvent.ACTION_MOVE ? 1 : 2, e.getX(), e.getY(), 2, false);
            if (a != MotionEvent.ACTION_MOVE) { selecting = false; touching = false; post(this::showMenu); }
            return true;
        }
        touches.onTouchEvent(e);
        if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
            touching = false;
            if (menu != null && selects()) post(this::showMenu);
            fit();
        }
        return true;
    }
    private void tapped() {
        if (selects()) select(cursorLine, cursorCol, cursorLine, cursorCol);
        byTouch = false;
        dismissHandles();
        if (menu != null) { ActionMode m = menu; menu = null; m.finish(); }
        if (!hasFocus()) requestFocus(); else showKeyboard();
    }

    // ---- The selection's handles and its toolbar

    private void selectionChanged() {
        if (!selects()) {
            byTouch = false;
            dismissHandles();
            if (menu != null) { ActionMode m = menu; menu = null; m.finish(); }
            return;
        }
        if (!byTouch) return;
        placeHandles();
        if (!selecting && (startHandle == null || !startHandle.dragging()) && (endHandle == null || !endHandle.dragging())) showMenu();
        else if (menu != null) menu.invalidateContentRect();
    }
    private void placeHandles() {
        if (!byTouch || !selects() || !isAttachedToWindow()) { dismissHandles(); return; }
        if (startHandle == null) startHandle = new VeinTextHandle(this, true, 0, this);
        if (endHandle == null) endHandle = new VeinTextHandle(this, false, 0, this);
        int[] at = new int[2];
        getLocationInWindow(at);
        handle(startHandle, fromLine, fromCol, at);
        handle(endHandle, toLine, toCol, at);
        if (menu != null) menu.invalidateContentRect();
    }
    private void handle(VeinTextHandle h, int line, int col, int[] at) {
        float b = y(line) + row;
        if (b < layTop + row * 0.5f || b > layTop + high * row + 0.5f) { if (!h.dragging()) h.dismiss(); return; }
        h.place(at[0] + x(col), at[1] + b);
    }
    private void dismissHandles() {
        if (startHandle != null) startHandle.dismiss();
        if (endHandle != null) endHandle.dismiss();
    }
    @Override public void handleDown() { if (menu != null) menu.hide(android.view.ViewConfiguration.getDefaultActionModeHideDuration()); }
    @Override public void handleMoved(boolean start, float wx, float wy) {
        int[] at = new int[2];
        getLocationInWindow(at);
        float vx = wx - at[0], vy = wy - at[1] - row / 2;
        int line = lineAt(vy), col = Math.min(Math.round(colAt(vx)), cols);
        int fl = fromLine, fc = fromCol, tl = toLine, tc = toCol;
        if (start) { fl = line; fc = col; } else { tl = line; tc = col; }
        if (tl < fl || (tl == fl && tc < fc)) { int l = fl, c = fc; fl = tl; fc = tc; tl = l; tc = c; }
        if (fl == tl && fc == tc) return;
        select(fl, fc, tl, tc);
    }
    @Override public void handleUp() { showMenu(); }

    private void showMenu() {
        if (!selects() || !isAttachedToWindow()) return;
        if (menu != null) { menu.invalidateContentRect(); menu.hide(0); return; }
        menu = startActionMode(new ActionMode.Callback2() {
            @Override public boolean onCreateActionMode(ActionMode m, Menu items) {
                items.add(Menu.NONE, android.R.id.copy, 0, android.R.string.copy);
                if (canPaste()) items.add(Menu.NONE, android.R.id.paste, 1, android.R.string.paste);
                items.add(Menu.NONE, android.R.id.selectAll, 2, android.R.string.selectAll);
                return true;
            }
            @Override public boolean onPrepareActionMode(ActionMode m, Menu items) { return false; }
            @Override public boolean onActionItemClicked(ActionMode m, MenuItem item) {
                int id = item.getItemId();
                if (id == android.R.id.copy) { emit(COPY, null); m.finish(); }
                else if (id == android.R.id.paste) { paste(); m.finish(); }
                else if (id == android.R.id.selectAll) { byTouch = true; emit(ALL, null); }
                return true;
            }
            @Override public void onDestroyActionMode(ActionMode m) { if (menu == m) menu = null; }
            @Override public void onGetContentRect(ActionMode m, View v, Rect out) {
                float t = Math.max(y(fromLine), layTop), b = Math.min(y(toLine) + row, layTop + high * row);
                float l = fromLine == toLine ? x(fromCol) : left, r = fromLine == toLine ? x(toCol) : getWidth() - right;
                out.set(Math.round(l), Math.round(Math.min(t, b)), Math.round(r), Math.round(Math.max(t, b)));
            }
        }, ActionMode.TYPE_FLOATING);
    }

    // ---- TalkBack (A8): the terminal is a text that is typed in, and each row it knows that shows an element of its own

    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.EditText");
        info.setEditable(true);
        info.setFocusable(true);
    }
    @Override public int parts() { return known.size(); }
    /** Lines count from the first that is kept; with those that went before it a line has its number for good. */
    @Override public int id(int i) { return (gone + first + i) & 0x3FFFFFFF; }
    @Override public void part(int i, AccessibilityNodeInfo info, Rect bounds) {
        info.setClassName("android.widget.TextView");
        info.setText(known.get(i).text);
        int t = Math.round(y(first + i)), b = Math.round(y(first + i) + row);
        if (b > 0 && t < getHeight()) bounds.set(0, Math.max(t, 0), getWidth(), Math.min(b, getHeight()));
    }
    @Override public boolean act(int i, int action, Bundle args) { return false; }
    @Override public boolean dispatchHoverEvent(MotionEvent e) { return VeinAccessParts.hover(this, e) || super.dispatchHoverEvent(e); }

    @Override protected void onDetachedFromWindow() { dismissHandles(); super.onDetachedFromWindow(); }
}
