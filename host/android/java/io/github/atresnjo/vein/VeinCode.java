package io.github.atresnjo.vein;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.Build;
import android.os.Bundle;
import android.os.SystemClock;
import android.text.TextPaint;
import android.view.ActionMode;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.WindowInsets;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.OverScroller;
import java.util.ArrayList;
import java.util.HashMap;

/**
 * The code editor, the component "code" (base/code_view.blood, base/code_editor.blood): a view that scrolls by itself
 * and draws the rows Blood sends, the numbers beside them, rulers, marks and carets, as host/shared/code.blood does for
 * the Apple hosts. Places are bytes of the text; points are the editor's own, the canvas scaled to them. It takes text
 * through `VeinCodeInput`, keys of a hardware keyboard through the editor's commands, and touches: a tap puts the
 * caret, a double tap or a long press selects words, handles move the ends, and the floating toolbar has Cut, Copy,
 * Paste and Select all. host/android/rich/code.blood registers it and hands it the bytes.
 */
final class VeinCode extends View implements VeinFieldConnection.Listener, VeinFieldKeys.Editor, VeinAccessParts.Parts, VeinDraw.Relook, VeinGestureEdges.Sideways {
    // Events, as base/code_editor.blood hears them.
    static final int SEE = 6400, LOOK = 6401, RUN = 6402, TYPE = 6403, COMPOSE = 6404, COMMIT = 6405, PRESS = 6406,
        SELECT = 6407, PASTE = 6408, HOVER = 6409, MORE = 6410, GOT = 6411, LOST = 6412, FACES = 6413;
    static final int CF_READ_ONLY = 1, CF_MORE = 2, CF_TELL = 4, CF_ESCAPE = 8, CF_BLANKS = 16, CF_FRESH = 32, CF_MENU = 64,
        CF_FOLDS = 128, CF_UNDOES = 256, CF_REDOES = 512;
    static final int CP_TEXT = 0, CP_NUMBERS = 1, CP_FOLDS = 2;
    static final int PRESS_DOWN = 0, PRESS_MOVED = 1, PRESS_UP = 2, PRESS_MENU = 3, PRESS_TAP = 4, PRESS_SELECTED = 5;
    static final int HOVER_REST = 0, HOVER_MOVED = 1, HOVER_LEFT = 2;
    static final int NOWHERE = 0xFFFFFFFF;
    // The colors in the order of `code_facets` in base/code_view.blood; from 64 on those the frame brought.
    static final int C_TEXT = 0, C_GHOST = 10, C_NUMBER = 11, C_NUMBER_ON = 12, C_FOLD = 13, C_GUTTER = 14, C_ACTIVE = 15,
        C_SELECTION = 16, C_CARET = 17, C_FIND = 18, C_FOUND = 19, C_BRACKET = 20, C_GUIDE = 21, C_DOTS = 22, C_HINT = 23,
        C_ERROR = 24, C_BLANK = 28, C_RULER = 29, C_LINK = 30, C_COUNT = 31, C_OWN = 64;
    static final int BOX_SELECTION = 1, BOX_LINE = 2, BOX_FIND = 3, BOX_FOUND = 4, BOX_BRACKET = 5, BOX_NOTE = 6, BOX_LINK = 10, BOX_COMPOSED = 11;
    private static final int FRAME_BYTES = 88;

    /** What the node's arguments begin with. */
    static final class Frame {
        int flags, rev;
        float width, height, gutter, row, tab, pad, around;
        int anchor, head, marked, markedTo, turn;
        float x, y, tall;
        int how;
        float left, top, right, bottom;
        static Frame read(VeinRich.In r) {
            Frame f = new Frame();
            f.flags = r.u32(); f.rev = r.u32();
            f.width = r.f32(); f.height = r.f32(); f.gutter = r.f32(); f.row = r.f32(); f.tab = r.f32(); f.pad = r.f32(); f.around = r.f32();
            f.anchor = r.u32(); f.head = r.u32(); f.marked = r.u32(); f.markedTo = r.u32(); f.turn = r.u32();
            f.x = r.f32(); f.y = r.f32(); f.tall = r.f32(); f.how = r.u32();
            f.left = r.f32(); f.top = r.f32(); f.right = r.f32(); f.bottom = r.f32();
            return f;
        }
    }

    final int slot;
    final VeinCodeText text = new VeinCodeText();
    Frame f = new Frame();
    private byte[] args;
    private boolean due, dead;
    private boolean pending, stale, stirred, changed, look, measured, asked;
    private ArrayList<VeinCodeFace> faces;
    private byte[] named;
    private String font = "";
    private float size;
    private final VeinRich.Pair[] colors = new VeinRich.Pair[C_COUNT];
    private VeinRich.Pair[] own = new VeinRich.Pair[0];
    private float[] rulers = new float[0], marks = new float[0];
    private int[] carets = new int[0];
    private float tab, row, tall;
    private ArrayList<VeinCodeRow> rows = new ArrayList<>();
    private String hint = "", rest = "";
    private float under;
    private float coveredY, coveredH;
    private float[] told;
    private int turned;
    private boolean active, readOnly;
    /** The pixels of a point when it was last shown. */
    private float made = d();

    /** What shows, in the editor's points; the keyboard covers `over` of it from below. */
    private float sx, sy, over;
    private final OverScroller scroller;
    private long scrolledAt;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int[] resolved = new int[0];
    private boolean[] known = new boolean[0];

    VeinCode(Context c, int slot) {
        super(c);
        this.slot = slot;
        for (int i = 0; i < C_COUNT; i++) colors[i] = new VeinRich.Pair();
        scroller = new OverScroller(c);
        line.setStyle(Paint.Style.STROKE);
        setFocusable(true);
        setFocusableInTouchMode(true);
        setWillNotDraw(false);
        setClipToOutline(false);
        Vein.mark(this, slot);
        VeinDraw.looks(this);
        VeinGestureEdges.keep(this, VeinGestureEdges.OWN, true);
    }

    /** Light or dark, the system's or the app's own: the colors are asked for as it draws, only the handles keep theirs. */
    @Override public void relook() { java.util.Arrays.fill(known, false); forgetHandles(); placeHandles(); }
    /** After another display size it shows more or less of the text, though its pixels may be as many as before. */
    @Override protected void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        if (made == d()) return;
        made = d();
        forgetHandles();
        post(() -> { if (dead) return; fit(); placeHandles(); invalidate(); tellSeen(); });
    }
    private void forgetHandles() { hideHandles(); startHandle = endHandle = null; }

    // ---- What the host's Blood calls

    static View make(int slot) { return new VeinCode(Vein.context, slot); }
    /** The node's arguments; true when the editor wants to settle after the batch and has not asked yet. */
    static boolean set(View v, byte[] b) { return v instanceof VeinCode && ((VeinCode) v).set(b); }
    /** Facets 540, 541 and 542; the same answer. */
    static boolean facet(View v, int id, byte[] b) { return v instanceof VeinCode && ((VeinCode) v).facet(id, b); }
    /** After the batch: shows what came. */
    static void settle(View v) { if (v instanceof VeinCode) ((VeinCode) v).settle(); }
    static void gone(View v) { if (v instanceof VeinCode) ((VeinCode) v).end(); }

    private boolean ask() { boolean first = !due; due = true; return first; }

    private boolean set(byte[] b) {
        if (b == null) b = new byte[0];
        Frame now = Frame.read(new VeinRich.In(b));
        Frame was = f;
        if (now.anchor != was.anchor || now.head != was.head || now.marked != was.marked || now.markedTo != was.markedTo || now.rev != was.rev) { stirred = true; changed = true; }
        boolean fresh = (now.flags & CF_FRESH) != 0 && (was.flags & CF_FRESH) == 0;
        if (fresh) { told = null; look = true; }
        f = now;
        args = b;
        pending = true;
        asked = false;
        return ask();
    }

    private boolean facet(int id, byte[] b) {
        boolean empty = b == null || b.length == 0;
        if (id != 542 && empty) return false;
        if (id == 540) { if (text.mirror(new VeinRich.In(b))) stirred = true; }
        else if (id == 541) lookOf(new VeinRich.In(b));
        else facesOf(empty ? null : b);
        return ask();
    }

    /** Facet 541: the font and the colors. */
    private void lookOf(VeinRich.In r) {
        String name = r.str();
        float s = r.f32();
        for (int i = 0; i < C_COUNT; i++) colors[i] = r.color();
        if (faces == null || s != size || !name.equals(font)) { font = name; size = s; look = true; makeFaces(); }
        invalidate();
    }
    /** Facet 542: the fonts that marks ask for. */
    private void facesOf(byte[] b) {
        if (b == named || (b != null && named != null && java.util.Arrays.equals(b, named))) return;
        named = b;
        if (faces != null) makeFaces();
    }
    private void makeFaces() {
        ArrayList<VeinCodeFace> all = new ArrayList<>();
        all.add(new VeinCodeFace(font, size));
        if (named != null) {
            VeinRich.In r = new VeinRich.In(named);
            r.u32();
            while (r.more() && all.size() < 1000) {
                String name = r.str();
                float s = r.f32();
                all.add(new VeinCodeFace(name.isEmpty() ? font : name, s));
            }
        }
        measured = named != null;
        faces = all;
        stale = true;
        pending = args != null;
    }

    private void end() {
        dead = true;
        stopBlink();
        hideHandles();
        if (menu != null) menu.finish();
        removeCallbacks(resting);
    }

    // ---- Showing what came

    private void settle() {
        due = false;
        if (dead) return;
        boolean moved = changed || stirred;
        if (pending && faces != null) build();
        stirred = false;
        changed = false;
        boolean ro = (f.flags & CF_READ_ONLY) != 0;
        if (ro != readOnly) {
            readOnly = ro;
            if (isFocused()) { InputMethodManager imm = imm(); if (imm != null) imm.restartInput(this); }
        }
        fit();
        float[] to = wants();
        if (to != null) { sx = to[0]; sy = to[1]; VeinAccessParts.scrolled(this); }
        if (moved) { caretOn = true; if (active) startBlink(); }
        invalidate();
        placeHandles();
        if (menu != null) menu.invalidateContentRect();
        keyboard();
        tellSeen();
    }

    private static int[] take(VeinRich.In r, int n, int each) {
        if (n < 0 || (long) n * each * 4 > r.left()) n = 0;
        int[] out = new int[n * each];
        for (int i = 0; i < out.length; i++) out[i] = r.u32();
        return out;
    }

    private void build() {
        pending = false;
        VeinRich.In r = new VeinRich.In(args, Math.min(FRAME_BYTES, args.length), args.length);
        hint = r.str();
        rest = r.str();
        under = r.f32();
        int[] ru = take(r, r.u32(), 1);
        float[] rl = new float[ru.length];
        for (int i = 0; i < ru.length; i++) rl[i] = Float.intBitsToFloat(ru[i]);
        int[] ow = take(r, r.u32(), 2);
        VeinRich.Pair[] o = new VeinRich.Pair[ow.length / 2];
        for (int i = 0; i < o.length; i++) o[i] = new VeinRich.Pair(ow[i * 2], ow[i * 2 + 1]);
        int[] ca = take(r, r.u32(), 1);
        int[] mk = take(r, r.u32(), 4);
        float[] m = new float[mk.length];
        for (int i = 0; i < mk.length; i++) m[i] = (i % 4 < 2) ? Float.intBitsToFloat(mk[i]) : mk[i];
        carets = ca;
        rulers = rl;
        marks = m;
        own = o;
        tall = f.height;
        if (tab != f.tab || row != f.row) { tab = f.tab; row = f.row; stale = true; }

        // Rows that look the same keep their layout, wherever they went.
        HashMap<VeinCodeRow.Key, ArrayList<VeinCodeRow>> old = new HashMap<>();
        if (!stale) for (VeinCodeRow k : rows) { ArrayList<VeinCodeRow> l = old.get(k.key); if (l == null) old.put(k.key, l = new ArrayList<>()); l.add(k); }
        ArrayList<VeinCodeRow> all = new ArrayList<>();
        int n = r.u32();
        float y = (r.u32() & 0xFFFFFFFFL) + r.f32();
        for (int i = 0; i < n && r.more(); i++) {
            int rowN = r.u32(), lineN = r.u32(), at = r.u32(), sizeN = r.u32(), number = r.u32();
            if (sizeN < 4 || sizeN - 4 > r.left()) break;
            byte[] body = new byte[sizeN - 4];
            r.b.get(body);
            VeinCodeRow.Key key = new VeinCodeRow.Key(body);
            ArrayList<VeinCodeRow> same = old.get(key);
            VeinCodeRow k;
            if (same != null && !same.isEmpty()) k = same.remove(same.size() - 1);
            else { k = new VeinCodeRow(body); k.lay(faces, tab, f.width > 0 ? k.x : 0); }
            k.row = rowN; k.line = lineN; k.at = at; k.number = number; k.y = y;
            y += k.high;
            all.add(k);
        }
        rows = all;
        stale = false;
        VeinAccessParts.changed(this);
        if (all.isEmpty()) { coveredY = 0; coveredH = 0; }
        else { VeinCodeRow a = all.get(0), z = all.get(all.size() - 1); coveredY = a.y; coveredH = z.y + z.high - a.y; }
    }

    // ---- Where it is scrolled

    private float d() { return Vein.density > 0 ? Vein.density : 1; }
    private float seenW() { return getWidth() / d(); }
    private float seenH() { return Math.max(0, getHeight() / d() - over); }
    private float contentW() { return Math.max(f.width, seenW()); }
    private float contentH() { return Math.max(f.height, seenH()); }
    private float maxX() { return f.width > 0 ? Math.max(0, contentW() - seenW()) : 0; }
    private float maxY() { return Math.max(0, contentH() - seenH()); }
    @Override public boolean sideways() { return maxX() > 0; }
    private boolean scrolls() { return maxX() > 0 || maxY() > 0; }

    private void fit() {
        sx = Math.max(0, Math.min(sx, maxX()));
        sy = Math.max(0, Math.min(sy, maxY()));
    }

    /** Where the app wants to scroll to since the last time this was asked; null for nowhere else. */
    private float[] wants() {
        float w = seenW(), h = seenH();
        if (f.turn == turned || h <= 0 || w <= 0 || pending || faces == null) return null;
        turned = f.turn;
        float px = sx, py = sy;
        float gutter = f.gutter, pad = f.pad, fx = f.x, fy = f.y;
        float x = gutter + pad + fx, y = pad + fy;
        if (f.how == 3) { px = fx; py = fy; }
        else {
            float room = faces.get(0).space * 3;
            if (x - gutter - pad - room < px) px = fx < w / 2 ? 0 : x - gutter - pad - room;
            else if (x + room > px + w) px = x + room - w;
            float tallR = f.tall, around = f.around;
            if (f.how == 1) py = y - (h - tallR) / 2;
            else if (f.how == 2) py = y;
            else if (y - around < py) py = y - around;
            else if (y + tallR + around > py + h) py = y + tallR + around - h;
        }
        px = f.width > 0 ? Math.max(0, Math.min(px, contentW() - w)) : 0;
        py = Math.max(0, Math.min(py, contentH() - h));
        return px != sx || py != sy ? new float[] {px, py} : null;
    }

    private void scrollToPoints(float x, float y) {
        float nx = Math.max(0, Math.min(x, maxX())), ny = Math.max(0, Math.min(y, maxY()));
        if (nx == sx && ny == sy) return;
        sx = nx;
        sy = ny;
        scrolledAt = SystemClock.uptimeMillis();
        unhover();
        invalidate();
        placeHandles();
        if (menu != null) menu.invalidateContentRect();
        VeinAccessParts.scrolled(this);
        tellSeen();
        postInvalidateDelayed(1300);
    }

    @Override public void computeScroll() {
        if (scroller.computeScrollOffset()) {
            scrollToPoints(scroller.getCurrX() / d(), scroller.getCurrY() / d());
            postInvalidateOnAnimation();
        }
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        fit();
        tellSeen();
    }

    // ---- What Blood is told

    private void tell(int code, float b, byte[] body) { if (!dead) VeinRich.emit(this, code, b, body); }

    /** Tells Blood what shows, when that matters to it. */
    private void tellSeen() {
        if (pending || dead) return;
        if (text.got) { text.got = false; tell(GOT, 0, new VeinRich.Out().u32(text.rev).bytes()); }
        if (text.lost) { text.lost = false; tell(LOST, 0, null); }
        if (look && faces != null) {
            look = false;
            VeinCodeFace p = faces.get(0);
            VeinRich.Out o = new VeinRich.Out();
            for (float a : p.advances) o.f32(a);
            o.f32((float) Math.max(Math.round(size * 1.5), Math.ceil(p.ascent + p.descent)));
            tell(LOOK, 0, o.bytes());
        }
        if (measured && faces != null && named != null && named.length >= 4) {
            measured = false;
            VeinRich.Out o = new VeinRich.Out();
            o.raw(java.util.Arrays.copyOf(named, 4));
            for (int i = 1; i < faces.size(); i++) for (float a : faces.get(i).advances) o.f32(a);
            tell(FACES, 0, o.bytes());
        }
        float w = seenW(), h = seenH();
        if (w > 0 && h > 0) {
            float pad = f.pad;
            float above = sy - pad - coveredY, below = coveredY + coveredH + pad - (sy + h), near = h / 4;
            boolean out = (above < near && coveredY > 0) || (below < near && coveredY + coveredH + pad * 2 < f.height - row && coveredY + coveredH > 0);
            boolean moved = told == null || sx != told[0] || sy != told[1];
            if (told == null || w != told[2] || h != told[3] || (moved && (out || (f.flags & CF_TELL) != 0 || Math.abs(sy - told[1]) > near))) {
                told = new float[] {sx, sy, w, h};
                tell(SEE, 0, new VeinRich.Out().f32(sx).f32(sy).f32(w).f32(h).bytes());
            }
        }
        if ((f.flags & CF_MORE) != 0 && !asked) {
            asked = true;
            post(() -> { if (!dead) tell(MORE, 0, null); });
        }
    }

    boolean readOnly() { return readOnly; }
    private boolean marked() { return f.markedTo > f.marked; }

    void run(int command, boolean grow) {
        unhover();
        tell(RUN, command, new VeinRich.Out().u32(grow ? 1 : 0).bytes());
    }
    /** The bytes `from` to `to`, or none (-1): what is composed, or the selection. */
    private void add(VeinRich.Out o, int from, int to) {
        boolean m = marked();
        boolean none = from < 0 || to < from || (m && from == f.marked && to == f.markedTo) || (m && from == to);
        o.u32(none ? NOWHERE : from).u32(none ? NOWHERE : to);
    }
    /** Text in the place of the bytes `from` to `to`, or of the selection (or what is composed) with -1. */
    void typeOver(String s, int from, int to) {
        if (s.isEmpty() && from < 0) { if (marked()) commit(); return; }
        VeinRich.Out o = new VeinRich.Out();
        add(o, from, to);
        o.str(s);
        tell(TYPE, 0, o.bytes());
    }
    /** What an input method composes, with the part of it that is selected in UTF-16 units, in the place of `from` to `to` or of what is composed or selected. */
    void compose(String s, int selFrom, int selLen, int from, int to) {
        VeinRich.Out o = new VeinRich.Out();
        add(o, from, to);
        int n = s.length();
        int a = Math.max(0, Math.min(selFrom, n)), b = Math.max(a, Math.min(a + Math.max(0, selLen), n));
        o.u32(VeinRich.utf8(s.substring(0, a)).length).u32(VeinRich.utf8(s.substring(a, b)).length).str(s);
        tell(COMPOSE, 0, o.bytes());
    }
    void commit() { if (marked()) tell(COMMIT, 0, null); }
    void paste() {
        ClipboardManager cm = (ClipboardManager) getContext().getSystemService(Context.CLIPBOARD_SERVICE);
        if (cm == null || !cm.hasPrimaryClip()) return;
        ClipData clip = cm.getPrimaryClip();
        if (clip == null || clip.getItemCount() == 0) return;
        StringBuilder s = new StringBuilder();
        for (int i = 0; i < clip.getItemCount(); i++) { CharSequence t = clip.getItemAt(i).coerceToText(getContext()); if (t != null) s.append(t); }
        if (s.length() == 0) return;
        tell(PASTE, 0, new VeinRich.Out().str(s.toString()).bytes());
    }
    void selectFromTo(int anchor, int head, boolean touch) {
        if (anchor == f.anchor && head == f.head && carets.length <= 1) return;
        if (!touch && anchor == Math.min(f.anchor, f.head) && head == Math.max(f.anchor, f.head)) return;
        tell(SELECT, 0, new VeinRich.Out().u32(anchor).u32(head).bytes());
    }
    private void press(int phase, float x, float y, int clicks, int keys) {
        int[] placed = placeAt(x, y, true);
        if (phase == PRESS_MOVED && placed[2] != CP_TEXT) {
            float edge = sx + f.gutter + f.pad;
            int[] again = placeAt(Math.max(x, edge), y, false);
            placed = new int[] {again[0], again[1], placed[2]};
        }
        VeinRich.Out o = new VeinRich.Out();
        o.u32(phase).u32(placed[0]).u32(placed[1]).u32(clicks).u32(keys).f32(x - f.gutter - f.pad).f32(y - f.pad).u32(placed[2]);
        tell(PRESS, 0, o.bytes());
    }
    private void hover(int what, float x, float y, int keys) {
        int[] placed = what == HOVER_LEFT ? new int[] {0, 0, CP_TEXT} : placeAt(x, y, false);
        tell(HOVER, 0, new VeinRich.Out().u32(placed[0]).u32(placed[1] != 0 ? what : HOVER_LEFT).u32(keys).bytes());
    }

    // ---- Where things are

    private float left(VeinCodeRow r) { return f.gutter + f.pad + r.x; }
    private int rowAt(int place) {
        int lo = 0, hi = rows.size();
        while (lo < hi) { int mid = (lo + hi) >>> 1; if (Integer.compareUnsigned(rows.get(mid).at, place) <= 0) lo = mid + 1; else hi = mid; }
        if (lo == 0) return -1;
        VeinCodeRow r = rows.get(lo - 1);
        return place <= r.at + r.length ? lo - 1 : -1;
    }
    /** The caret at a place: x, y, w, h; null when its row is not there. */
    private float[] caretAt(int at) {
        int i = rowAt(at);
        if (i < 0) return null;
        VeinCodeRow r = rows.get(i);
        return new float[] {left(r) + r.xOfPlace(at - r.at), f.pad + r.y, 2, r.high};
    }
    /** The dots after a folded line, in the editor's points, or null. */
    private RectF dots(VeinCodeRow r) {
        if ((r.flags & VeinCodeRow.ROW_DOTS) == 0) return null;
        float x = left(r) + r.end + 6, y = f.pad + r.y + (r.high - row * 0.6f) / 2;
        return new RectF(x, y, x + 24, y + row * 0.6f);
    }
    /** The place nearest to a point, whether that is on a letter (1), and the part of the editor. */
    private int[] placeAt(float px, float py, boolean parts) {
        int n = rows.size();
        if (n == 0) return new int[] {0, 0, CP_TEXT};
        float y = py - f.pad;
        VeinCodeRow top = rows.get(0);
        if (y < 0 && top.row == 0) return new int[] {top.at, 0, CP_TEXT};
        int lo = 0, hi = n;
        while (lo + 1 < hi) { int mid = (lo + hi) >>> 1; if (rows.get(mid).y <= y) lo = mid; else hi = mid; }
        VeinCodeRow r = rows.get(lo);
        float side = px - sx, x = px - left(r), gutter = f.gutter;
        if (side < gutter && gutter > 0 && parts) {
            boolean folds = (f.flags & CF_FOLDS) != 0 && side >= gutter - 16 && (r.flags & (VeinCodeRow.ROW_FOLDS | VeinCodeRow.ROW_FOLDED)) != 0;
            return new int[] {r.at, 0, folds ? CP_FOLDS : CP_NUMBERS};
        }
        RectF dt = dots(r);
        if (parts && dt != null && px >= dt.left - 3 && px < dt.right + 3 && py >= dt.top - 3 && py < dt.bottom + 3) return new int[] {r.at, 0, CP_FOLDS};
        boolean here = y >= r.y && y < r.y + r.high;
        if (y >= r.y + r.high && r.at + r.length == text.length) return new int[] {r.at + r.length, 0, CP_TEXT};
        return new int[] {r.at + r.placeAtX(x), here && x >= 0 && x < r.end ? 1 : 0, CP_TEXT};
    }
    /** The boxes of the bytes `at` to `to` on the rows that are there: x, y, w, h each. */
    private ArrayList<float[]> boxes(int at, int to) {
        ArrayList<float[]> all = new ArrayList<>();
        float space = faces == null ? 8 : faces.get(0).space;
        for (VeinCodeRow r : rows) {
            if (r.at > to || r.at + r.length < at || (r.at == to && to > at)) continue;
            float a = r.xOfPlace(at > r.at ? at - r.at : 0);
            float z = to > r.at + r.length ? Math.max(r.end + space, a) : r.xOfPlace(to - r.at);
            all.add(new float[] {left(r) + a, f.pad + r.y, Math.max(0, z - a), r.high});
        }
        return all;
    }

    // ---- Drawing

    private int color(int n) {
        int i = n < C_COUNT ? n : n >= C_OWN && n - C_OWN < own.length ? C_COUNT + n - C_OWN : 0;
        if (i >= resolved.length) return 0;
        if (!known[i]) { VeinRich.Pair p = i < C_COUNT ? colors[i] : own[i - C_COUNT]; resolved[i] = p == null ? 0 : p.argb(); known[i] = true; }
        return resolved[i];
    }
    private void use(int n) { fill.setColor(color(n)); }
    private void box(Canvas c, float x, float y, float w, float h) { if (w > 0 && h > 0) c.drawRect(x, y, x + w, y + h, fill); }

    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        if (faces == null) return;
        int need = C_COUNT + own.length;
        if (resolved.length != need) { resolved = new int[need]; known = new boolean[need]; }
        else java.util.Arrays.fill(known, false);
        float dd = d(), w = seenW(), h = seenH();
        c.save();
        c.scale(dd, dd);
        c.translate(-sx, -sy);
        float pad = f.pad;
        for (VeinCodeRow r : rows) {
            float top = pad + r.y;
            if (top > sy + h || top + r.high < sy) continue;
            c.save();
            c.translate(0, top);
            drawRow(c, r);
            c.restore();
        }
        if (rulers.length > 0) { use(C_RULER); for (float x : rulers) box(c, f.gutter + pad + x, sy, 1, h); }
        note(c, hint, false, 0);
        note(c, rest, true, under);
        if (sx > 0 && f.gutter > 0) { use(C_GUTTER); box(c, sx, sy, f.gutter, h); }
        if (f.gutter > 0) for (VeinCodeRow r : rows) {
            float top = pad + r.y;
            if (top > sy + h || top + r.high < sy) continue;
            c.save();
            c.translate(sx, top);
            drawSide(c, r);
            c.restore();
        }
        drawCarets(c);
        if (marks.length > 0) drawStrip(c);
        c.restore();
        drawBars(c);
    }

    private void drawRow(Canvas c, VeinCodeRow r) {
        float bandAt = sx, bandW = seenW(), edge = bandAt + bandW, left = left(r);
        if ((r.flags & VeinCodeRow.ROW_ACTIVE) != 0) { use(C_ACTIVE); box(c, bandAt, 0, bandW, r.high); }
        if (r.behind != 0) { use(r.behind); box(c, bandAt, 0, bandW, r.high); }
        if (r.guides != 0) {
            use(C_GUIDE);
            float base = f.gutter + f.pad;
            for (int i = 0; i < Math.min(r.guides, 200); i++) box(c, (float) Math.floor(base + i * tab), 0, 1, r.high);
        }
        for (int i = 0; i < r.runCount(); i++) {
            int colorsN = r.runs[i * 4 + 2];
            if ((colorsN >>> 16) == 0) continue;
            use(colorsN >>> 16);
            float x = r.xOfUnit(r.unit(r.runs[i * 4]));
            box(c, left + x, 0, r.xOfUnit(r.unit(r.runs[i * 4] + r.runs[i * 4 + 1])) - x, r.high);
        }
        for (int i = 0; i < r.insertCount(); i++) {
            int bg = r.inserts[i * 6 + 5];
            if (bg == 0) continue;
            use(bg);
            float x = r.xOfUnit(r.unit(r.inserts[i * 6])), wd = r.xOfUnit(r.unit(r.inserts[i * 6] + r.inserts[i * 6 + 1])) - x;
            float rad = Math.min(wd / 2, 3);
            c.drawRoundRect(left + x, 1, left + x + wd, r.high - 1, rad, rad, fill);
        }
        float space = faces.get(0).space;
        for (int pass = 0; pass < 2; pass++) {
            boolean over = pass == 1;
            if (over) letters(c, r, left);
            for (int i = 0; i < r.boxCount(); i++) {
                int at = r.boxes[i * 3], to = r.boxes[i * 3 + 1], kind = r.boxes[i * 3 + 2];
                if ((kind >= BOX_BRACKET) != over) continue;
                float x = left + r.xOfPlace(at), toX = left + r.xOfPlace(to);
                if (kind == BOX_LINE) toX = edge; else if (at == to) toX = x + space;
                if (kind == BOX_SELECTION || kind == BOX_LINE) {
                    use(C_SELECTION);
                    if (!active) fill.setAlpha(fill.getAlpha() / 2);
                    box(c, x, 0, toX - x, r.high);
                } else if (kind == BOX_FIND || kind == BOX_FOUND) {
                    use(kind == BOX_FIND ? C_FIND : C_FOUND);
                    box(c, x, 1, toX - x, r.high - 2);
                } else if (kind == BOX_BRACKET) {
                    line.setColor(color(C_BRACKET));
                    line.setStrokeWidth(1);
                    c.drawRect(x + 0.5f, 1.5f, toX - 0.5f, r.high - 1.5f, line);
                } else if (kind == BOX_LINK || kind == BOX_COMPOSED) {
                    use(kind == BOX_LINK ? C_LINK : C_TEXT);
                    box(c, x, Math.min(r.base + 2, r.high - 1), toX - x, 1);
                } else if (kind >= BOX_NOTE) {
                    int level = kind - BOX_NOTE;
                    if (level <= 3) { use(C_ERROR + level); underline(c, r, x, toX, level < 3); }
                }
            }
        }
        RectF dt = dots(r);
        if (dt != null) {
            dt.offset(0, -(f.pad + r.y));
            use(C_DOTS);
            for (int i = 0; i < 3; i++) { float cx = dt.centerX() - 5 + i * 5, cy = dt.centerY(); c.drawCircle(cx, cy, 1.5f, fill); }
            line.setColor(color(C_DOTS));
            line.setAlpha(line.getAlpha() / 2);
            line.setStrokeWidth(1);
            c.drawRoundRect(dt.left + 0.5f, dt.top + 0.5f, dt.right - 0.5f, dt.bottom - 0.5f, 3, 3, line);
        }
    }

    /** A line under `x` to `to`: a wave, or dots. */
    private void underline(Canvas c, VeinCodeRow r, float x, float to, boolean wave) {
        float y = Math.min(r.base + 3, r.high - 1.5f);
        if (wave) {
            Path p = new Path();
            p.moveTo(x, y);
            boolean up = true;
            for (float at = x; at < to; ) { float next = Math.min(at + 2, to); p.lineTo(next, up ? y - 1.5f : y + 1); at = next; up = !up; }
            line.setColor(fill.getColor());
            line.setStrokeWidth(1);
            c.drawPath(p, line);
        } else for (float at = x; at < to; at += 4) box(c, at, y - 0.5f, 1.5f, 1.5f);
    }

    private void letters(Canvas c, VeinCodeRow r, float left) {
        float from = sx - left, to = from + seenW();
        for (int i = 0; i < r.pieceCount; i++) {
            int a = r.pieces[i * 4], b = r.pieces[i * 4 + 1], lk = r.pieces[i * 4 + 2], tint = r.pieces[i * 4 + 3];
            if (r.xs[a] > to || r.xs[b] < from) continue;
            TextPaint p = faces.get(Math.min(lk >> 2, faces.size() - 1)).paint(lk & 3);
            p.setColor(color(tint));
            c.drawText(r.shown, a, b, left + r.xs[a], r.base, p);
        }
        for (int i = 0; i < r.runCount(); i++) {
            int fl = r.runs[i * 4 + 3];
            if ((fl & (VeinCodeRow.RUN_UNDER | VeinCodeRow.RUN_THROUGH)) == 0) continue;
            use(r.runs[i * 4 + 2] & 0xFFFF);
            float x = r.xOfUnit(r.unit(r.runs[i * 4])), w = r.xOfUnit(r.unit(r.runs[i * 4] + r.runs[i * 4 + 1])) - x;
            if ((fl & VeinCodeRow.RUN_UNDER) != 0) box(c, left + x, Math.min(r.base + 2, r.high - 1), w, 1);
            if ((fl & VeinCodeRow.RUN_THROUGH) != 0) box(c, left + x, r.base - faces.get(Math.min(fl >>> 8, faces.size() - 1)).xHeight / 2, w, 1);
        }
        if ((f.flags & CF_BLANKS) == 0) return;
        use(C_BLANK);
        line.setColor(fill.getColor());
        line.setStrokeWidth(1);
        byte[] sb = r.shownBytes;
        for (int i = 0; i < sb.length; i++) {
            if (sb[i] != ' ' && sb[i] != '\t') continue;
            int u = r.unit(i);
            float x = left + r.xOfUnit(u), w = left + r.xOfUnit(u + 1) - x, y = r.high / 2;
            if (sb[i] == ' ') c.drawCircle(x + w / 2, y, 1, fill);
            else {
                Path p = new Path();
                p.moveTo(x + 2, y); p.lineTo(x + w - 3, y); p.lineTo(x + w - 6, y - 2.5f); p.moveTo(x + w - 3, y); p.lineTo(x + w - 6, y + 2.5f);
                c.drawPath(p, line);
            }
        }
    }

    private void drawSide(Canvas c, VeinCodeRow r) {
        float w = f.gutter;
        float column = (f.flags & CF_FOLDS) != 0 ? 14 : 4;
        if ((r.flags & VeinCodeRow.ROW_ACTIVE) != 0) { use(C_ACTIVE); box(c, 0, 0, w, r.high); }
        for (int bar : r.bars) {
            use(bar >>> 8);
            int kind = bar & 255;
            if (kind == 0) box(c, 0, 0, 3, r.high); else if (kind == 1) box(c, 0, 0, 8, 2); else if (kind == 2) box(c, 0, r.high - 2, 8, 2);
        }
        if (r.number != 0) {
            int worst = r.flags >>> 4;
            TextPaint p = faces.get(0).paint(0);
            p.setColor(color(worst != 0 ? C_ERROR + worst - 1 : (r.flags & VeinCodeRow.ROW_ACTIVE) != 0 ? C_NUMBER_ON : C_NUMBER));
            String s = Integer.toUnsignedString(r.number);
            c.drawText(s, w - column - 4 - p.measureText(s), r.base, p);
        }
        if ((r.flags & (VeinCodeRow.ROW_FOLDS | VeinCodeRow.ROW_FOLDED)) != 0 && (f.flags & CF_FOLDS) != 0) {
            float x = w - 8, y = r.high / 2;
            line.setColor(color(C_FOLD));
            line.setStrokeWidth(1.25f);
            line.setStrokeCap(Paint.Cap.ROUND);
            line.setStrokeJoin(Paint.Join.ROUND);
            Path p = new Path();
            if ((r.flags & VeinCodeRow.ROW_FOLDED) != 0) { p.moveTo(x - 1.5f, y - 3); p.lineTo(x + 1.5f, y); p.lineTo(x - 1.5f, y + 3); }
            else { p.moveTo(x - 3, y - 1.5f); p.lineTo(x, y + 1.5f); p.lineTo(x + 3, y - 1.5f); }
            c.drawPath(p, line);
            line.setStrokeCap(Paint.Cap.BUTT);
        }
    }

    /** Words over the rows from `y` on: the hint, or the rest of a ghost. */
    private void note(Canvas c, String s, boolean isRest, float y) {
        if (s == null || s.isEmpty()) return;
        String[] parts = s.split("\n", -1);
        int widest = 0;
        for (String p : parts) widest = Math.max(widest, p.length());
        VeinCodeFace face = faces.get(0);
        float w = Math.max(40, Math.min(4000, (widest + 2) * face.advances[96]));
        float x0 = f.gutter + f.pad, y0 = f.pad + y;
        if (isRest) { use(C_GUTTER); box(c, x0, y0, w, parts.length * row); }
        TextPaint p = face.paint(0);
        p.setColor(color(isRest ? C_GHOST : C_HINT));
        float base = Math.round((row - face.ascent - face.descent) / 2 + face.ascent);
        for (String part : parts) {
            c.drawText(part.replace("\t", "    "), x0, y0 + base, p);
            y0 += row;
        }
    }

    private void drawStrip(Canvas c) {
        float h = Math.max(0, seenH() - f.top - f.bottom), w = 10;
        float x0 = sx + seenW() - w - f.right, y0 = sy + f.top;
        float scale = Math.min(h / Math.max(f.height, 1), 1);
        float third = w / 3;
        for (int i = 0; i + 3 < marks.length; i += 4) {
            use((int) marks[i + 3]);
            float tallM = Math.max(6, Math.min(marks[i + 1] * scale, h));
            boolean whole = (int) marks[i + 2] == 3;
            float y = Math.min((f.pad + marks[i]) * scale, h - tallM);
            box(c, x0 + (whole ? 0 : (int) marks[i + 2] * third), y0 + y, whole ? w : third, tallM);
        }
    }

    // ---- Carets

    private boolean caretOn = true;
    private final Runnable blink = new Runnable() {
        @Override public void run() { caretOn = !caretOn; invalidate(); postDelayed(this, 500); }
    };
    private void startBlink() { removeCallbacks(blink); caretOn = true; postDelayed(blink, 500); }
    private void stopBlink() { removeCallbacks(blink); caretOn = true; }

    private void drawCarets(Canvas c) {
        if (!active || !caretOn || readOnly) return;
        use(C_CARET);
        float edge = sx + f.gutter;
        if (f.anchor == f.head) { float[] k = caretAt(f.head); if (k != null && k[0] >= edge) box(c, k[0], k[1], k[2], k[3]); }
        if (carets.length > 1) for (int i = 0; i < Math.min(carets.length, 200); i++) {
            if (carets[i] == f.head) continue;
            float[] k = caretAt(carets[i]);
            if (k != null && k[0] >= edge) box(c, k[0], k[1], k[2], k[3]);
        }
    }

    /** Thin bars at the edges while it scrolls, inside the insets the app gave them. */
    private void drawBars(Canvas c) {
        long since = SystemClock.uptimeMillis() - scrolledAt;
        if (since > 1200 || faces == null) return;
        float dd = d();
        int alpha = since < 900 ? 110 : (int) (110 * (1200 - since) / 300f);
        fill.setColor(VeinRich.dark(getContext()) ? 0xFFFFFFFF : 0xFF000000);
        fill.setAlpha(Math.max(0, alpha));
        float w = seenW(), h = seenH();
        if (maxY() > 0) {
            float room = h - f.top - f.bottom, len = Math.max(24, room * h / contentH()), at = f.top + (room - len) * sy / maxY();
            c.drawRoundRect((w - f.right - 4) * dd, at * dd, (w - f.right - 1) * dd, (at + len) * dd, 1.5f * dd, 1.5f * dd, fill);
        }
        if (maxX() > 0) {
            float room = w - f.left - f.right, len = Math.max(24, room * w / contentW()), at = f.left + (room - len) * sx / maxX();
            c.drawRoundRect(at * dd, (h - f.bottom - 4) * dd, (at + len) * dd, (h - f.bottom - 1) * dd, 1.5f * dd, 1.5f * dd, fill);
        }
        postInvalidateDelayed(50);
    }

    // ---- The focus and the keyboard

    private InputMethodManager imm() { return (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE); }
    private VeinCodeInput input;

    @Override public boolean onCheckIsTextEditor() { return !readOnly; }
    @Override public InputConnection onCreateInputConnection(EditorInfo out) {
        if (readOnly) return null;
        input = new VeinCodeInput(this);
        out.inputType = EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_FLAG_MULTI_LINE | EditorInfo.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        out.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_ENTER_ACTION | EditorInfo.IME_ACTION_NONE;
        out.initialSelStart = input.selStart();
        out.initialSelEnd = input.selEnd();
        out.initialCapsMode = 0;
        return new VeinFieldConnection(input, this);
    }
    /** The window of text the keyboard reads, made again after a batch, and the selection it is told. */
    private void keyboard() {
        if (input == null || !isFocused()) return;
        if (input.fill(true)) { InputMethodManager imm = imm(); if (imm != null) imm.restartInput(this); return; }
        if (!input.holds()) tellKeyboard();
    }
    void tellKeyboard() {
        InputMethodManager imm = imm();
        if (imm == null || input == null || !isFocused()) return;
        imm.updateSelection(this, input.selStart(), input.selEnd(), input.composingStart(), input.composingEnd());
    }
    // A1's connection: what is composed is read after each batch; Return is a command.
    @Override public void composed() {}
    @Override public boolean enter(boolean breaks, boolean command) {
        if (marked() || readOnly) return false;
        run(command ? VeinCodeKeys.NEWLINE_BELOW : VeinCodeKeys.NEWLINE, false);
        return true;
    }
    private void showKeyboard() {
        if (readOnly) return;
        post(() -> { InputMethodManager imm = imm(); if (imm != null && isFocused()) imm.showSoftInput(this, InputMethodManager.SHOW_IMPLICIT); });
    }

    @Override protected void onFocusChanged(boolean now, int direction, Rect from) {
        super.onFocusChanged(now, direction, from);
        active = now;
        leaving = false;
        if (now) { startBlink(); showKeyboard(); } else { stopBlink(); hideHandles(); if (menu != null) menu.finish(); }
        invalidate();
        // A6 tells of the focus of a node that declared it; the editor does for itself otherwise.
        VeinGesture.Hand h = VeinGesture.findHand(this);
        if (h == null || !h.declared) VeinRich.emit(this, VeinRich.ON_FOCUS, now ? (isInTouchMode() ? 1 : 2) : 0);
        avoid();
    }

    /** How much of it the keyboard covers, in points. */
    private float keyboardOver() {
        if (!isFocused() || !isAttachedToWindow()) return 0;
        WindowInsets wi = getRootWindowInsets();
        if (wi == null) return 0;
        int ime = Build.VERSION.SDK_INT >= 30 ? wi.getInsets(WindowInsets.Type.ime()).bottom : Math.max(0, wi.getSystemWindowInsetBottom() - wi.getStableInsetBottom());
        if (ime <= 0) return 0;
        int[] at = new int[2];
        getLocationInWindow(at);
        int rootH = getRootView().getHeight();
        float px = at[1] + getHeight() - (rootH - ime);
        return Math.max(0, Math.min(px / d(), getHeight() / d()));
    }
    /** Keeps the end of the text, and the caret, above the keyboard. */
    private void avoid() {
        float now = keyboardOver(), was = over;
        if (now == over) return;
        over = now;
        fit();
        // Covered less, after the page brought it up: what it scrolled for the keyboard comes back.
        if (now < was) sy = Math.max(0, Math.min(sy - (was - now), maxY()));
        float[] k = caretAt(f.head);
        if (over > 0 && k != null && k[1] + k[3] > sy + seenH()) sy = Math.max(0, Math.min(k[1] + k[3] + f.pad - seenH(), maxY()));
        invalidate();
        placeHandles();
        tellSeen();
    }
    private final ViewTreeObserver.OnGlobalLayoutListener laid = this::avoid;
    private final ViewTreeObserver.OnScrollChangedListener moved = this::avoid; // a scroll view around it brought it above the keyboard
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); getViewTreeObserver().addOnGlobalLayoutListener(laid); getViewTreeObserver().addOnScrollChangedListener(moved); }
    @Override protected void onDetachedFromWindow() {
        getViewTreeObserver().removeOnGlobalLayoutListener(laid);
        getViewTreeObserver().removeOnScrollChangedListener(moved);
        stopBlink();
        hideHandles();
        if (menu != null) menu.finish();
        super.onDetachedFromWindow();
    }

    // ---- Keys of a hardware keyboard

    /** Escape had nothing to do: the next Tab leaves. */
    private boolean leaving;
    private final java.util.HashSet<Integer> took = new java.util.HashSet<>();

    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (doKey(code, e)) { took.add(code); return true; }
        return super.onKeyDown(code, e);
    }
    @Override public boolean onKeyUp(int code, KeyEvent e) {
        if (took.remove(code)) return true;
        return super.onKeyUp(code, e);
    }
    /** The keys it takes, before the nodes around it (`VeinFieldKeys`): its commands, Android's shortcuts, what types. */
    @Override public boolean keeps(KeyEvent e) {
        if (faces == null) return false;
        if (marked()) return true;
        String key = VeinCodeKeys.named(e);
        if (key == null) return false;
        boolean ctrl = e.isCtrlPressed(), meta = e.isMetaPressed(), alt = e.isAltPressed();
        if (ctrl && !meta && !alt && key.length() == 1 && "acxvzy".contains(key)) return true;
        if ("esc".equals(key)) return (f.flags & CF_ESCAPE) != 0;
        if (VeinCodeKeys.keyFor(VeinCodeKeys.chord(e, key, ctrl, meta)) != null) return true;
        if (ctrl && !meta && VeinCodeKeys.keyFor(VeinCodeKeys.chord(e, key, false, true)) != null) return true;
        return !ctrl && !meta && !alt && e.getUnicodeChar() != 0;
    }
    private boolean doKey(int code, KeyEvent e) {
        if (marked() || faces == null) return false; // the input method's
        String key = VeinCodeKeys.named(e);
        if (key == null) return false;
        boolean ctrl = e.isCtrlPressed(), meta = e.isMetaPressed(), alt = e.isAltPressed(), shift = e.isShiftPressed();
        boolean wasLeaving = leaving;
        if (!"esc".equals(key)) leaving = false;
        // Android's own shortcuts, with Control.
        if (ctrl && !meta && !alt) {
            switch (key) {
                case "a": run(VeinCodeKeys.SELECT_ALL, false); return true;
                case "c": run(VeinCodeKeys.COPY, false); return true;
                case "x": if (!readOnly) run(VeinCodeKeys.CUT, false); return true;
                case "v": if (!readOnly) paste(); return true;
                case "z": if (!readOnly) run(shift ? VeinCodeKeys.REDO : VeinCodeKeys.UNDO, false); return true;
                case "y": if (!readOnly) run(VeinCodeKeys.REDO, false); return true;
                default: break;
            }
        }
        if ("esc".equals(key) && !ctrl && !meta && !alt) {
            if ((f.flags & CF_ESCAPE) != 0) { leaving = false; run(VeinCodeKeys.SINGLE, false); return true; }
            leaving = true;
            return false;
        }
        String chord = VeinCodeKeys.chord(e, key, ctrl, meta);
        VeinCodeKeys.Key k = VeinCodeKeys.keyFor(chord);
        // Control does what Command does on the Mac, where nothing else has it.
        if (k == null && ctrl && !meta) k = VeinCodeKeys.keyFor(VeinCodeKeys.chord(e, key, false, true));
        if (k != null && k.does == VeinCodeKeys.SINGLE) k = null;
        if (k != null) {
            if (wasLeaving && (k.does == VeinCodeKeys.INDENT || k.does == VeinCodeKeys.OUTDENT)) return false; // Tab goes on to the next stop
            if (readOnly && VeinCodeKeys.edits(k.does)) return true;
            unhover();
            run(k.does, shift && k.grows && !k.chord.contains("shift"));
            return true;
        }
        if (ctrl || meta) return false;
        if (readOnly) return false;
        switch (key) {
            case "return": run(VeinCodeKeys.NEWLINE, false); return true;
            case "delete": run(VeinCodeKeys.BACKSPACE, false); return true;
            case "space": typeOver(" ", -1, -1); return true;
            default: break;
        }
        int u = e.getUnicodeChar(e.getMetaState());
        if (u == 0 || (u & COMBINING) != 0 || alt && u < 32) return false;
        typeOver(new String(Character.toChars(u)), -1, -1);
        return true;
    }
    private static final int COMBINING = android.view.KeyCharacterMap.COMBINING_ACCENT;

    // ---- Touches

    private final int slop;
    { slop = ViewConfiguration.get(getContext()).getScaledTouchSlop(); }
    private float downX, downY, lastX, lastY;
    private boolean dragging, selecting, longPressed, mouse;
    private long lastTapAt;
    private float lastTapX, lastTapY;
    private int clicks;
    private VelocityTracker speed;
    private final Runnable longPress = this::longPressed;

    private float pointX(float px) { return px / d() + sx; }
    private float pointY(float py) { return py / d() + sy; }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (faces == null) return super.onTouchEvent(e);
        if (e.isFromSource(InputDevice.SOURCE_MOUSE) && e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) return mouse(e);
        int action = e.getActionMasked();
        if (speed == null) speed = VelocityTracker.obtain();
        speed.addMovement(e);
        float x = e.getX(), y = e.getY();
        switch (action) {
            case MotionEvent.ACTION_DOWN: {
                scroller.forceFinished(true);
                downX = lastX = x; downY = lastY = y;
                dragging = false; selecting = false; longPressed = false;
                ViewParent p = getParent();
                if (p != null && scrolls()) p.requestDisallowInterceptTouchEvent(true);
                postDelayed(longPress, ViewConfiguration.getLongPressTimeout());
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                if (selecting) { press(PRESS_MOVED, pointX(x), pointY(y), 2, 0); lastX = x; lastY = y; return true; }
                if (!dragging && Math.hypot(x - downX, y - downY) > slop) {
                    dragging = true;
                    removeCallbacks(longPress);
                    if (menu != null) menu.hide(ViewConfiguration.getDefaultActionModeHideDuration());
                    ViewParent p = getParent();
                    if (p != null) p.requestDisallowInterceptTouchEvent(true);
                }
                if (dragging) scrollToPoints(sx - (x - lastX) / d(), sy - (y - lastY) / d());
                lastX = x; lastY = y;
                return true;
            }
            case MotionEvent.ACTION_UP: {
                removeCallbacks(longPress);
                if (selecting) { press(PRESS_UP, pointX(x), pointY(y), 2, 0); selecting = false; showMenu(); }
                else if (dragging) {
                    speed.computeCurrentVelocity(1000, ViewConfiguration.get(getContext()).getScaledMaximumFlingVelocity());
                    float vx = f.width > 0 ? -speed.getXVelocity() : 0, vy = -speed.getYVelocity();
                    float dd = d();
                    scroller.fling(Math.round(sx * dd), Math.round(sy * dd), Math.round(vx), Math.round(vy), 0, Math.round(maxX() * dd), 0, Math.round(maxY() * dd));
                    postInvalidateOnAnimation();
                } else if (!longPressed) tap(x, y);
                done();
                return true;
            }
            case MotionEvent.ACTION_CANCEL:
                removeCallbacks(longPress);
                if (selecting) { press(PRESS_UP, pointX(x), pointY(y), 2, 0); selecting = false; }
                done();
                return true;
            default:
                return true;
        }
    }
    private void done() { if (speed != null) { speed.recycle(); speed = null; } dragging = false; }

    private void tap(float x, float y) {
        long now = SystemClock.uptimeMillis();
        boolean again = now - lastTapAt < ViewConfiguration.getDoubleTapTimeout() && Math.hypot(x - lastTapX, y - lastTapY) < slop * 2;
        clicks = again ? Math.min(clicks + 1, 3) : 1;
        lastTapAt = now; lastTapX = x; lastTapY = y;
        boolean had = isFocused();
        if (!had) requestFocus(); else showKeyboard();
        float px = pointX(x), py = pointY(y);
        int[] placed = placeAt(px, py, true);
        boolean onCaret = had && clicks == 1 && placed[2] == CP_TEXT && f.anchor == f.head && placed[0] == f.head;
        byTouch = true;
        press(PRESS_DOWN, px, py, clicks, 0);
        press(PRESS_UP, px, py, clicks, 0);
        if (clicks >= 2 || onCaret) showMenu();
        else if (menu != null) menu.finish();
    }
    private void longPressed() {
        if (dragging) return;
        int[] placed = placeAt(pointX(downX), pointY(downY), true);
        if (placed[2] != CP_TEXT) return;
        longPressed = true;
        selecting = true;
        byTouch = true;
        ViewParent p = getParent();
        if (p != null) p.requestDisallowInterceptTouchEvent(true); // the finger now selects: no list or sheet takes it
        if (!isFocused()) requestFocus();
        performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        press(PRESS_DOWN, pointX(downX), pointY(downY), 2, 0);
    }

    /** A mouse: presses and drags as on the Mac, the other button for the menu. */
    private boolean mouse(MotionEvent e) {
        float px = pointX(e.getX()), py = pointY(e.getY());
        int keys = VeinCodeKeys.mods(e.getMetaState());
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                if (!isFocused()) requestFocus();
                byTouch = false;
                if ((e.getButtonState() & MotionEvent.BUTTON_SECONDARY) != 0) { press(PRESS_MENU, px, py, 1, keys); return true; }
                long now = SystemClock.uptimeMillis();
                boolean again = now - lastTapAt < ViewConfiguration.getDoubleTapTimeout() && Math.hypot(e.getX() - lastTapX, e.getY() - lastTapY) < slop;
                clicks = again ? Math.min(clicks + 1, 3) : 1;
                lastTapAt = now; lastTapX = e.getX(); lastTapY = e.getY();
                mouse = true;
                ViewParent p = getParent();
                if (p != null) p.requestDisallowInterceptTouchEvent(true);
                press(PRESS_DOWN, px, py, clicks, keys);
                return true;
            }
            case MotionEvent.ACTION_MOVE:
                if (mouse) press(PRESS_MOVED, px, py, clicks, keys);
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                if (mouse) press(PRESS_UP, px, py, clicks, keys);
                mouse = false;
                return true;
            default:
                return true;
        }
    }

    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_SCROLL && faces != null) {
            float step = 48;
            float dy = -e.getAxisValue(MotionEvent.AXIS_VSCROLL) * step, dx = e.getAxisValue(MotionEvent.AXIS_HSCROLL) * step;
            if ((e.getMetaState() & KeyEvent.META_SHIFT_ON) != 0 && dx == 0) { dx = dy; dy = 0; }
            float ox = sx, oy = sy;
            scrollToPoints(sx + dx, sy + dy);
            if (ox != sx || oy != sy) return true;
        }
        return super.onGenericMotionEvent(e);
    }

    // ---- Hovering of a mouse

    private float hoverX, hoverY;
    private int hoverKeys;
    private boolean hovering;
    private final Runnable resting = () -> { hovering = true; hover(HOVER_REST, hoverX, hoverY, hoverKeys); };

    @Override public boolean onHoverEvent(MotionEvent e) {
        if (faces == null) return super.onHoverEvent(e);
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_HOVER_EXIT) { unhover(); return true; }
        if (a == MotionEvent.ACTION_HOVER_MOVE || a == MotionEvent.ACTION_HOVER_ENTER) {
            hoverX = pointX(e.getX()); hoverY = pointY(e.getY());
            hoverKeys = VeinCodeKeys.mods(e.getMetaState());
            if ((hoverKeys & 8) != 0 || (hoverKeys & 2) != 0) hover(HOVER_MOVED, hoverX, hoverY, hoverKeys);
            removeCallbacks(resting);
            postDelayed(resting, hovering ? 50 : 150);
            return true;
        }
        return super.onHoverEvent(e);
    }
    private void unhover() {
        removeCallbacks(resting);
        if (!hovering) return;
        hovering = false;
        hover(HOVER_LEFT, hoverX, hoverY, 0);
    }

    // ---- Handles and the floating toolbar

    private boolean byTouch;
    private VeinTextHandle startHandle, endHandle;
    private ActionMode menu;

    private final VeinTextHandle.Owner owner = new VeinTextHandle.Owner() {
        @Override public void handleDown() { if (menu != null) menu.hide(ViewConfiguration.getDefaultActionModeHideDuration()); }
        @Override public void handleMoved(boolean start, float wx, float wy) {
            int[] at = new int[2];
            getLocationInWindow(at);
            float px = (wx - at[0]) / d() + sx, py = (wy - at[1]) / d() + sy - row / 2;
            int to = placeAt(px, py, false)[0];
            int lo = Math.min(f.anchor, f.head), hi = Math.max(f.anchor, f.head);
            if (start) { if (to < hi) selectFromTo(hi, to, true); }
            else if (to > lo) selectFromTo(lo, to, true);
        }
        @Override public void handleUp() { showMenu(); }
    };

    private void hideHandles() {
        if (startHandle != null) startHandle.dismiss();
        if (endHandle != null) endHandle.dismiss();
    }
    /** Where the handles go: at the ends of the selection, while it was made by a finger and shows. */
    private void placeHandles() {
        if (!active || !byTouch || f.anchor == f.head || !isAttachedToWindow() || faces == null) { hideHandles(); return; }
        int lo = Math.min(f.anchor, f.head), hi = Math.max(f.anchor, f.head);
        int color = color(C_CARET);
        if (startHandle == null) startHandle = new VeinTextHandle(this, true, color, owner);
        if (endHandle == null) endHandle = new VeinTextHandle(this, false, color, owner);
        handle(startHandle, caretAt(lo));
        handle(endHandle, caretAt(hi));
    }
    private void handle(VeinTextHandle hd, float[] k) {
        if (k == null || k[1] + k[3] < sy || k[1] + k[3] > sy + seenH() + 1 || k[0] < sx + f.gutter - 1 || k[0] > sx + seenW() + 1) { if (!hd.dragging()) hd.dismiss(); return; }
        int[] at = new int[2];
        getLocationInWindow(at);
        hd.place(at[0] + (k[0] - sx) * d(), at[1] + (k[1] + k[3] - sy) * d());
    }

    /** The menu for what is selected: the system's floating toolbar, or the app's own when it has one. */
    private void showMenu() {
        if ((f.flags & CF_MENU) == 0) { press(PRESS_SELECTED, sx, sy, 1, 0); return; }
        if (menu != null) { menu.invalidate(); menu.invalidateContentRect(); return; }
        menu = startActionMode(new ActionMode.Callback2() {
            @Override public boolean onCreateActionMode(ActionMode m, Menu items) { return true; }
            @Override public boolean onPrepareActionMode(ActionMode m, Menu items) {
                items.clear();
                boolean some = f.anchor != f.head;
                ClipboardManager cm = (ClipboardManager) getContext().getSystemService(Context.CLIPBOARD_SERVICE);
                boolean pastes = cm != null && cm.hasPrimaryClip();
                if (some && !readOnly) items.add(Menu.NONE, android.R.id.cut, 0, android.R.string.cut);
                if (some) items.add(Menu.NONE, android.R.id.copy, 1, android.R.string.copy);
                if (pastes && !readOnly) items.add(Menu.NONE, android.R.id.paste, 2, android.R.string.paste);
                if (text.length > 0) items.add(Menu.NONE, android.R.id.selectAll, 3, android.R.string.selectAll);
                return true;
            }
            @Override public boolean onActionItemClicked(ActionMode m, MenuItem item) {
                int id = item.getItemId();
                if (id == android.R.id.cut) { run(VeinCodeKeys.CUT, false); m.finish(); return true; }
                if (id == android.R.id.copy) { run(VeinCodeKeys.COPY, false); m.finish(); return true; }
                if (id == android.R.id.paste) { paste(); m.finish(); return true; }
                if (id == android.R.id.selectAll) { byTouch = true; run(VeinCodeKeys.SELECT_ALL, false); m.invalidate(); return true; }
                return false;
            }
            @Override public void onDestroyActionMode(ActionMode m) { if (menu == m) menu = null; }
            @Override public void onGetContentRect(ActionMode m, View v, Rect out) {
                int lo = Math.min(f.anchor, f.head), hi = Math.max(f.anchor, f.head);
                ArrayList<float[]> all = lo == hi ? new ArrayList<>() : boxes(lo, hi);
                if (all.isEmpty()) { float[] k = caretAt(f.head); if (k != null) all.add(k); }
                if (all.isEmpty()) { out.set(0, 0, getWidth(), Math.min(getHeight(), 1)); return; }
                float l = Float.MAX_VALUE, t = Float.MAX_VALUE, r = -Float.MAX_VALUE, b = -Float.MAX_VALUE;
                for (float[] k : all) { l = Math.min(l, k[0]); t = Math.min(t, k[1]); r = Math.max(r, k[0] + k[2]); b = Math.max(b, k[1] + k[3]); }
                float dd = d();
                int L = Math.round((l - sx) * dd), T = Math.round((t - sy) * dd), R = Math.round((r - sx) * dd), B = Math.round((b - sy) * dd);
                out.set(Math.max(0, L), Math.max(0, T), Math.min(getWidth(), Math.max(L + 1, R)), Math.min(getHeight(), Math.max(T + 1, B)));
            }
        }, ActionMode.TYPE_FLOATING);
    }

    // ---- TalkBack (A8): the editor is a text that is typed in, and each row that is there an element of its own

    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.EditText");
        info.setEditable(!readOnly);
        info.setFocusable(true);
    }
    @Override public int parts() { return rows.size(); }
    /** Its number among all the rows of the text, not among those that are here. */
    @Override public int id(int i) { return rows.get(i).row & 0x3FFFFFFF; }
    @Override public void part(int i, AccessibilityNodeInfo info, Rect bounds) {
        VeinCodeRow k = rows.get(i);
        info.setClassName("android.widget.TextView");
        info.setText(k.shown);
        float d = d();
        int t = Math.round((k.y - sy) * d), b = Math.round((k.y + k.high - sy) * d);
        if (b > 0 && t < getHeight()) bounds.set(0, Math.max(t, 0), getWidth(), Math.min(b, getHeight()));
    }
    @Override public boolean act(int i, int action, Bundle args) { return false; }
    @Override public boolean dispatchHoverEvent(MotionEvent e) { return VeinAccessParts.hover(this, e) || super.dispatchHoverEvent(e); }

}
