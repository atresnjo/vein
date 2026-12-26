package io.github.atresnjo.vein;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.graphics.Rect;
import android.os.SystemClock;
import android.view.ActionMode;
import android.view.HapticFeedbackConstants;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import java.io.ByteArrayOutputStream;
import java.text.BreakIterator;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.WeakHashMap;

/**
 * Selecting texts that nobody types in: a text whose `Type` is `selectable`, and the texts of a view that select
 * together (facet 680, `View.select_together`, and facet 530, a text view of base/md_view.blood), from a place in one
 * to a place in another. A long press selects a word and the finger then moves its end; two handles move either end,
 * and the system's floating toolbar copies or selects all. One selection at a time.
 *
 * It hears every touch of the activity first (`VeinActivity.dispatchTouchEvent`), so that a press on a text in a box
 * that takes taps still selects, and takes the touch from the box once it does.
 */
final class VeinTextSelect {
    private VeinTextSelect() {}

    /** Views whose texts select together: 1 a text view (530), 2 `select_together` (680). */
    private static final WeakHashMap<View, Integer> areas = new WeakHashMap<>();
    /** A text view's slot, which hears what is selected of its texts (6300). */
    private static final WeakHashMap<View, Integer> groups = new WeakHashMap<>();
    /** What each text of a text view shows: its block, the byte of the block it starts at, whether it can be selected. */
    private static final WeakHashMap<View, int[]> tags = new WeakHashMap<>();
    /** The row of a list an item is (681): kept for when a list keeps a selection of rows that scrolled away. */
    private static final WeakHashMap<View, long[]> rows = new WeakHashMap<>();

    static void area(View v, int bits, boolean on) {
        if (v == null) return;
        Integer had = areas.get(v);
        int now = (had == null ? 0 : had) & ~bits | (on ? bits : 0);
        if (now == 0) areas.remove(v); else areas.put(v, now);
    }
    static void group(View v, int slot) { if (v != null) { if (slot == 0) groups.remove(v); else groups.put(v, slot); } }
    static void tag(View v, int block, int start, int selectable, boolean on) {
        if (v == null) return;
        if (on) tags.put(v, new int[] {block, start, selectable}); else tags.remove(v);
        if (v instanceof VeinText) known((VeinText) v);
    }
    /** The texts that can be selected now, so that a touch need not look through every view. */
    private static final WeakHashMap<VeinText, Boolean> selectable = new WeakHashMap<>();
    private static void known(VeinText t) {
        int[] tag = tags.get(t);
        if (t.selectable() || tag != null && tag[2] != 0) selectable.put(t, true); else selectable.remove(t);
    }
    static void row(View v, long key, int row, boolean on) { if (v != null) { if (on) rows.put(v, new long[] {key, row}); else rows.remove(v); } }

    // ---- The selection

    private static View area;
    private static final ArrayList<VeinText> texts = new ArrayList<>();
    /** Where it began and where it goes to: a text of `texts` and a place in its words. */
    private static int fromText, fromAt, toText, toAt;
    private static boolean shown, held;
    private static VeinTextHandle startHandle, endHandle;
    private static ActionMode menu;
    private static final HashMap<View, byte[]> told = new HashMap<>();
    private static final ViewTreeObserver.OnPreDrawListener follow = () -> { if (shown && !held) place(); return true; };

    private static boolean takes(VeinText t) {
        if (t == null || t.getVisibility() != View.VISIBLE || t.words() == null) return false;
        if (t.selectable()) return true;
        int[] tag = tags.get(t);
        return tag != null && tag[2] != 0;
    }
    private static View areaOf(View t) {
        for (View v = t; v != null; v = v.getParent() instanceof View ? (View) v.getParent() : null) if (areas.containsKey(v)) return v;
        return t;
    }
    private static void collect(View v, ArrayList<VeinText> out) {
        if (v.getVisibility() != View.VISIBLE) return;
        if (v instanceof VeinText && takes((VeinText) v)) out.add((VeinText) v);
        if (v instanceof ViewGroup) { ViewGroup g = (ViewGroup) v; for (int i = 0; i < g.getChildCount(); i++) collect(g.getChildAt(i), out); }
    }
    private static int[] at(View v) { int[] p = new int[2]; v.getLocationInWindow(p); return p; }

    /** The texts of the area in the order one reads them: top to bottom, then from the side lines start. */
    private static void gather(View a) {
        texts.clear();
        collect(a, texts);
        final HashMap<VeinText, int[]> where = new HashMap<>();
        for (VeinText t : texts) where.put(t, at(t));
        boolean rtl = a.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL;
        texts.sort((p, q) -> {
            int[] x = where.get(p), y = where.get(q);
            if (x[1] + p.getHeight() <= y[1]) return -1;
            if (y[1] + q.getHeight() <= x[1]) return 1;
            return rtl ? Integer.compare(y[0] + q.getWidth(), x[0] + p.getWidth()) : Integer.compare(x[0], y[0]);
        });
    }

    /** The place nearest to the point of the window: which text, and where in it. */
    private static int[] spot(float x, float y) {
        int last = texts.size() - 1;
        for (int i = 0; i <= last; i++) {
            VeinText t = texts.get(i);
            int[] p = at(t);
            if (y < p[1]) return new int[] {i, 0};
            if (y < p[1] + t.getHeight()) return new int[] {i, t.offsetAt(x - p[0], y - p[1])};
        }
        return last < 0 ? new int[] {0, 0} : new int[] {last, texts.get(last).length()};
    }
    private static boolean before(int ta, int oa, int tb, int ob) { return ta < tb || ta == tb && oa <= ob; }

    /** What of text `t` is selected, from and to, or null. */
    static int[] range(VeinText t) {
        if (!shown) return null;
        int k = texts.indexOf(t);
        if (k < 0) return null;
        boolean forward = before(fromText, fromAt, toText, toAt);
        int at = forward ? fromText : toText, ao = forward ? fromAt : toAt, bt = forward ? toText : fromText, bo = forward ? toAt : fromAt;
        if (k < at || k > bt) return null;
        int a = k == at ? ao : 0, b = k == bt ? bo : t.length();
        a = Math.max(0, Math.min(a, t.length()));
        b = Math.max(0, Math.min(b, t.length()));
        return new int[] {Math.min(a, b), Math.max(a, b)};
    }
    /** A text that takes part was set again: the selection no longer fits it. */
    static void changed(VeinText t) {
        known(t);
        if (shown && texts.contains(t)) clear();
    }

    static void clear() {
        if (!shown) return;
        shown = false;
        held = false;
        if (startHandle != null) startHandle.dismiss();
        if (endHandle != null) endHandle.dismiss();
        startHandle = endHandle = null;
        ActionMode m = menu;
        menu = null;
        if (m != null) m.finish();
        if (Vein.root != null && Vein.root.getViewTreeObserver().isAlive()) Vein.root.getViewTreeObserver().removeOnPreDrawListener(follow);
        for (VeinText t : texts) t.invalidate();
        tell();
        texts.clear();
        area = null;
    }

    private static void begin(VeinText t, float x, float y) {
        if (shown) clear();
        area = areaOf(t);
        gather(area);
        int k = texts.indexOf(t);
        if (k < 0) { texts.clear(); return; }
        int[] p = at(t);
        int off = t.offsetAt(x - p[0], y - p[1]);
        String s = t.words().text.toString();
        BreakIterator words = BreakIterator.getWordInstance();
        words.setText(s);
        int a = off, b = off;
        if (off < s.length() && Character.isLetterOrDigit(s.codePointAt(off))) {
            a = words.isBoundary(off) ? off : words.preceding(off);
            b = words.following(off);
        } else if (off > 0 && Character.isLetterOrDigit(s.codePointBefore(off))) {
            a = words.preceding(off);
            b = off;
        } else {
            b = Math.min(s.length(), off + 1);
        }
        if (a == BreakIterator.DONE) a = 0;
        if (b == BreakIterator.DONE) b = s.length();
        fromText = k; fromAt = a; toText = k; toAt = b;
        shown = true;
        held = true;
        int color = t.selectionColor();
        startHandle = new VeinTextHandle(Vein.root, true, color, owner);
        endHandle = new VeinTextHandle(Vein.root, false, color, owner);
        Vein.root.getViewTreeObserver().addOnPreDrawListener(follow);
        Vein.root.performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        redraw();
    }
    private static void redraw() { for (VeinText t : texts) t.invalidate(); place(); tell(); }

    /** Where an end is in the window: the bottom of its line, where a handle hangs. */
    private static float[] point(int k, int off) {
        if (k < 0 || k >= texts.size()) return null;
        VeinText t = texts.get(k);
        android.text.Layout l = t.layout();
        if (l == null || !t.isAttachedToWindow()) return null;
        int o = Math.max(0, Math.min(off, t.length()));
        int line = l.getLineForOffset(o);
        float s = t.shrunk();
        int[] p = at(t);
        return new float[] {p[0] + t.left() + l.getPrimaryHorizontal(o) * s, p[1] + t.top() + l.getLineBottom(line) * s, p[1] + t.top() + l.getLineTop(line) * s};
    }
    private static void place() {
        if (!shown || startHandle == null) return;
        boolean forward = before(fromText, fromAt, toText, toAt);
        float[] a = forward ? point(fromText, fromAt) : point(toText, toAt);
        float[] b = forward ? point(toText, toAt) : point(fromText, fromAt);
        if (a != null) startHandle.place(a[0], a[1]); else startHandle.dismiss();
        if (b != null) endHandle.place(b[0], b[1]); else endHandle.dismiss();
        if (menu != null) menu.invalidateContentRect();
    }

    private static final VeinTextHandle.Owner owner = new VeinTextHandle.Owner() {
        @Override public void handleDown() { held = true; if (menu != null) menu.hide(ViewConfiguration.getDefaultActionModeHideDuration()); }
        @Override public void handleMoved(boolean start, float x, float y) {
            int[] s = spot(x, y);
            boolean forward = before(fromText, fromAt, toText, toAt);
            // The start handle moves the end that comes first.
            if (start == forward) { fromText = s[0]; fromAt = s[1]; } else { toText = s[0]; toAt = s[1]; }
            redraw();
        }
        @Override public void handleUp() { held = false; showMenu(); place(); tell(); }
    };

    // ---- The toolbar

    private static void showMenu() {
        if (!shown || Vein.root == null) return;
        if (menu != null) { menu.invalidate(); menu.invalidateContentRect(); return; }
        menu = Vein.root.startActionMode(new ActionMode.Callback2() {
            @Override public boolean onCreateActionMode(ActionMode m, Menu items) {
                items.add(Menu.NONE, android.R.id.copy, 0, android.R.string.copy);
                items.add(Menu.NONE, android.R.id.selectAll, 1, android.R.string.selectAll);
                return true;
            }
            @Override public boolean onPrepareActionMode(ActionMode m, Menu items) { return true; }
            @Override public boolean onActionItemClicked(ActionMode m, MenuItem item) {
                if (item.getItemId() == android.R.id.copy) { copy(); clear(); return true; }
                if (item.getItemId() == android.R.id.selectAll) { all(); return true; }
                return false;
            }
            @Override public void onDestroyActionMode(ActionMode m) { if (menu == m) menu = null; }
            @Override public void onGetContentRect(ActionMode m, View v, Rect out) {
                boolean forward = before(fromText, fromAt, toText, toAt);
                float[] a = forward ? point(fromText, fromAt) : point(toText, toAt);
                float[] b = forward ? point(toText, toAt) : point(fromText, fromAt);
                if (a == null || b == null) { out.set(0, 0, 1, 1); return; }
                int[] p = at(v);
                int left = Math.round(Math.min(a[0], b[0])) - p[0], right = Math.round(Math.max(a[0], b[0])) - p[0];
                out.set(left, Math.round(a[2]) - p[1], Math.max(left + 1, right), Math.round(b[1]) - p[1]);
            }
        }, ActionMode.TYPE_FLOATING);
    }
    private static void all() {
        if (texts.isEmpty()) return;
        fromText = 0; fromAt = 0; toText = texts.size() - 1; toAt = texts.get(toText).length();
        redraw();
        if (menu != null) menu.invalidateContentRect();
    }
    /** What Copy takes: the words of each text that is selected, a line between texts, views as the words they stand for. */
    static String copied() {
        StringBuilder out = new StringBuilder();
        for (VeinText t : texts) {
            int[] r = range(t);
            if (r == null) continue;
            if (out.length() > 0) out.append('\n');
            out.append(t.words().copied(r[0], r[1]));
        }
        return out.toString();
    }
    private static void copy() {
        ClipboardManager board = (ClipboardManager) Vein.context.getSystemService(Context.CLIPBOARD_SERVICE);
        if (board != null) board.setPrimaryClip(ClipData.newPlainText("", copied()));
    }

    // ---- What a text view hears: the parts of its texts that are selected (6300)

    private static void tell() {
        HashMap<View, ByteArrayOutputStream> bodies = new HashMap<>();
        HashMap<View, Integer> counts = new HashMap<>();
        if (shown) {
            for (VeinText t : texts) {
                int[] tag = tags.get(t);
                int[] r = range(t);
                if (tag == null || r == null || r[0] == r[1]) continue;
                View g = t;
                while (g != null && !groups.containsKey(g)) g = g.getParent() instanceof View ? (View) g.getParent() : null;
                if (g == null) continue;
                ByteArrayOutputStream b = bodies.get(g);
                if (b == null) { b = new ByteArrayOutputStream(); put(b, held ? 1 : 0); put(b, 0); bodies.put(g, b); counts.put(g, 0); }
                VeinTextSet.Words w = t.words();
                put(b, tag[0]); put(b, tag[1]);
                put(b, VeinTextSet.utf8(w.copied(0, r[0])).length); put(b, VeinTextSet.utf8(w.copied(0, r[1])).length);
                counts.put(g, counts.get(g) + 1);
            }
        }
        HashMap<View, byte[]> now = new HashMap<>();
        for (View g : bodies.keySet()) {
            byte[] b = bodies.get(g).toByteArray();
            int n = counts.get(g);
            b[4] = (byte) n; b[5] = (byte) (n >> 8); b[6] = (byte) (n >> 16); b[7] = (byte) (n >> 24);
            now.put(g, b);
        }
        for (View g : told.keySet()) {
            if (now.containsKey(g)) continue;
            if (groups.containsKey(g)) Vein.event(g, 16, 6300, 0, new byte[8]);
        }
        for (View g : now.keySet()) {
            if (Arrays.equals(now.get(g), told.get(g))) continue;
            if (groups.containsKey(g)) Vein.event(g, 16, 6300, 0, now.get(g));
        }
        told.clear();
        told.putAll(now);
    }
    private static void put(ByteArrayOutputStream b, int n) { b.write(n); b.write(n >> 8); b.write(n >> 16); b.write(n >> 24); }

    // ---- Touches, before anything else has them

    private static VeinText down;
    private static float downX, downY;
    private static boolean taking;
    private static final Runnable longPress = () -> {
        if (down == null || !down.isAttachedToWindow()) return;
        begin(down, downX, downY);
        if (!shown) return;
        taking = true;
        // The rest of the touch is the selection's: whatever had it hears that it ended.
        long now = SystemClock.uptimeMillis();
        MotionEvent cancel = MotionEvent.obtain(now, now, MotionEvent.ACTION_CANCEL, downX, downY, 0);
        if (Vein.activity != null) Vein.activity.getWindow().superDispatchTouchEvent(cancel);
        cancel.recycle();
    };

    /** A text that can be selected under the point of the window, the one drawn last where texts lie on each other. */
    private static VeinText textAt(float x, float y) {
        VeinText best = null;
        for (VeinText t : selectable.keySet()) {
            if (t == null || !t.isShown() || !takes(t)) continue;
            int[] p = at(t);
            if (x < p[0] || y < p[1] || x >= p[0] + t.getWidth() || y >= p[1] + t.getHeight()) continue;
            if (best == null || below(best, t)) best = t;
        }
        return best;
    }
    /** Whether `a` is drawn before `b`: an ancestor before what is in it, else by their places among siblings. */
    private static boolean below(View a, View b) {
        ArrayList<View> pa = new ArrayList<>(), pb = new ArrayList<>();
        for (View v = a; v != null; v = v.getParent() instanceof View ? (View) v.getParent() : null) pa.add(0, v);
        for (View v = b; v != null; v = v.getParent() instanceof View ? (View) v.getParent() : null) pb.add(0, v);
        int i = 0;
        while (i < pa.size() && i < pb.size() && pa.get(i) == pb.get(i)) i++;
        if (i == pa.size()) return true;
        if (i == pb.size() || i == 0) return false;
        ViewGroup g = (ViewGroup) pa.get(i - 1);
        return g.indexOfChild(pa.get(i)) < g.indexOfChild(pb.get(i));
    }

    /** Every touch of the activity, in the window's points; true when the selection took it. */
    static boolean touch(MotionEvent e) {
        if (Vein.root == null) return false;
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                taking = false;
                if (shown) clear();
                float x = e.getX(), y = e.getY();
                down = selectable.isEmpty() ? null : textAt(x, y);
                downX = x; downY = y;
                if (down != null) Vein.main.postDelayed(longPress, ViewConfiguration.getLongPressTimeout());
                return false;
            }
            case MotionEvent.ACTION_MOVE:
                if (taking) {
                    int[] s = spot(e.getX(), e.getY());
                    toText = s[0]; toAt = s[1];
                    redraw();
                    return true;
                }
                if (down != null) {
                    int slop = ViewConfiguration.get(Vein.root.getContext()).getScaledTouchSlop();
                    if (Math.abs(e.getX() - downX) > slop || Math.abs(e.getY() - downY) > slop) { Vein.main.removeCallbacks(longPress); down = null; }
                }
                return false;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                Vein.main.removeCallbacks(longPress);
                down = null;
                if (taking) {
                    taking = false;
                    held = false;
                    showMenu();
                    place();
                    tell();
                    return true;
                }
                return false;
            default:
                return taking;
        }
    }
}
