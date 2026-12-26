package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.Choreographer;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.WeakHashMap;

/**
 * What the host's Blood calls, and what it is told. Every method is for the main thread. The host, in
 * libveinhost.so, registers the native methods in JNI_OnLoad and finds the static ones by name: their
 * names and signatures are a contract with host/android/api.blood and host/android/main.blood.
 * Sizes and places are pixels here; the host turns points into pixels.
 */
public final class Vein {
    private Vein() {}

    // ---- What Java tells the host

    /** The activity has its root view; `files` is the app's own folder. */
    static native void begin(Activity activity, View root, String files, float density);
    /** Size, safe area and look, in pixels: see VeinActivity.room. */
    static native void room(float[] values);
    /** An event of a node: EV_* of vein/runtime.blood. Only through `event`, `later`, `reply` and `app` below. */
    private static native void event(int kind, int slot, float a, float b, byte[] body);
    static native void timer(int id);
    static native void frame(long nanos);
    /** True when the app took the back gesture. */
    static native boolean back();
    /** 1 resumed, 2 paused, 3 stopped, 4 low on memory, 5 asleep in the background, 6 awake again (VeinLife). */
    static native void life(int what);

    static final int EV_TAP = 2, EV_SCROLL = 6, EV_REPLY = 8, EV_DOUBLE = 13;
    static final int F_TAP = 1, F_DOUBLE = 2, F_PRESS = 128, F_SHADOW = 256;

    static VeinActivity activity;
    static android.content.MutableContextWrapper context;
    static VeinBox root;
    static float density = 1f;
    /** How high what the host shows on top of the keyboard is, in pixels: the safe area counts it to the keyboard. */
    static int above;
    static final Handler main = new Handler(Looper.getMainLooper());
    private static final WeakHashMap<View, Integer> slots = new WeakHashMap<>();
    /** The holder each holder's `inside()` belongs to: a sheet's or an overlay's box, painted and touched for its node. */
    // The holder holds its inside: kept weakly too, or the entry and the holder with all in it would never go.
    private static final WeakHashMap<View, java.lang.ref.WeakReference<View>> holders = new WeakHashMap<>();

    // ---- Telling a node
    //
    // The runtime finds a node by its slot alone, and a slot whose node went is another node's after a later batch. So
    // nothing here tells a slot by its number. A view tells as itself, and only while it is its node's (`make`, `mark`,
    // or the inside of a holder that is; `remove` forgets it, also when it stays to play its exit). What tells later and
    // has no view of the node (a source, a request, a timer, another thread) keeps a ticket, taken when its node came:
    // the slot and the slot's generation then. Each node that goes ends its slot's generation (`went`, from
    // host/android/node.blood), and tickets of an ended one tell nothing. All of it on the main thread.

    /** The generation of each slot; a ticket holds it plus one, so that a bare slot is never a ticket. */
    private static int[] generations = new int[256];
    private static int generation(int slot) { return slot < generations.length ? generations[slot] : 0; }
    /** The slot's node went, or its source starts again with other arguments: its tickets tell nothing from now on. */
    static void went(int slot) {
        if (slot <= 0) return;
        if (slot >= generations.length) generations = java.util.Arrays.copyOf(generations, Math.max(slot + 1, generations.length * 2));
        generations[slot]++;
    }
    /** What tells the node in `slot` later: take it when the node comes, never when it tells. 0 for slot 0. */
    static long ticket(int slot) { return slot <= 0 ? 0 : ((long) (generation(slot) + 1) << 32) | slot; }
    /** The slot of the node whose view, or holder's inside, `v` is; 0 when it is no node's (any more). */
    private static int slotOf(View v) {
        if (v == null) return 0;
        Integer s = slots.get(v);
        if (s == null) { java.lang.ref.WeakReference<View> w = holders.get(v); View h = w == null ? null : w.get(); s = h == null ? null : slots.get(h); }
        return s == null ? 0 : s;
    }
    /** Whether the node the ticket was taken for is still there. */
    static boolean live(long ticket) { int slot = (int) ticket; return slot > 0 && (int) (ticket >>> 32) == generation(slot) + 1; }

    /** An event of the node whose view `node` is: nothing once it is no node's. */
    static void event(View node, int kind, float a, float b, byte[] body) {
        int s = slotOf(node);
        if (s != 0) event(kind, s, a, b, body);
    }
    /** An event of the node the ticket was taken for: nothing once that node went. */
    static void later(long ticket, int kind, float a, float b, byte[] body) { if (live(ticket)) event(kind, (int) ticket, a, b, body); }
    /** The answer to a request (EV_REPLY); none for request 0. */
    static void reply(int request, int status, byte[] body) { if (request != 0) event(EV_REPLY, request, status, 0, body); }
    /** An event of no node, such as EV_WORK. */
    static void app(int kind, byte[] body) { event(kind, 0, 0, 0, body); }

    // ---- What the host asks

    /** A view for a node: 0 a box, 1 a text, 2 a scroll view. */
    static View make(int kind, int slot) {
        Context c = context;
        View v = kind == 1 ? new VeinText(c, slot) : kind == 2 ? new VeinScroll(c, slot) : new VeinBox(c, slot);
        slots.put(v, slot);
        VeinAccess.adopt(v);
        return v;
    }
    /** The slot of a view made elsewhere, for `remove`. TalkBack hears of it through A8's delegate. */
    static void mark(View v, int slot) {
        if (v == null) return;
        slots.put(v, slot);
        VeinAccess.adopt(v);
        ViewGroup in = v instanceof Holder ? ((Holder) v).inside() : null;
        if (in != null && in != v) holders.put(in, new java.lang.ref.WeakReference<>(v));
    }
    /** Whether the view is still a node's: `remove` forgets its slot before it takes it out, `order` does not. */
    static boolean known(View v) { return slots.containsKey(v); }

    /**
     * A view of a part that keeps a node's children somewhere inside it and puts itself where it belongs: a sheet, an
     * overlay, a page. Its paint goes to `inside()`, and its frame from Blood to `frame`.
     */
    interface Holder {
        /** Where the node's children go. */
        ViewGroup inside();
        /** The node's frame from Blood, in pixels of its parent. */
        void frame(int l, int t, int r, int b);
    }

    /** Where the children of a node go: the content of a scroll view or of a holder, or the view itself. */
    static ViewGroup inside(View v) {
        if (v == null) return root;
        if (v instanceof Holder) return ((Holder) v).inside();
        if (v instanceof VeinScroll) return ((VeinScroll) v).content;
        return v instanceof ViewGroup ? (ViewGroup) v : null;
    }
    static void add(View parent, View child) {
        ViewGroup g = inside(parent);
        if (g == null || child == null) return;
        if (child.getParent() instanceof ViewGroup) ((ViewGroup) child.getParent()).removeView(child);
        g.addView(child);
    }
    /** Takes the view out, and answers the slots of it and of all views in it. */
    static int[] remove(View v) {
        ArrayList<Integer> all = new ArrayList<>();
        collect(v, all);
        if (v.getParent() instanceof ViewGroup) ((ViewGroup) v.getParent()).removeView(v);
        int[] out = new int[all.size()];
        for (int i = 0; i < out.length; i++) out[i] = all.get(i);
        return out;
    }
    private static void collect(View v, ArrayList<Integer> all) {
        Integer s = slots.remove(v);
        if (s != null) all.add(s);
        ViewGroup g = v instanceof VeinScroll ? ((VeinScroll) v).content : v instanceof ViewGroup ? (ViewGroup) v : null;
        if (g != null) for (int i = 0; i < g.getChildCount(); i++) collect(g.getChildAt(i), all);
        // A holder may keep its node's children outside of itself; a view seen twice has no slot the second time.
        ViewGroup in = v instanceof Holder ? inside(v) : null;
        if (in != null && in != v) for (int i = 0; i < in.getChildCount(); i++) collect(in.getChildAt(i), all);
    }
    /** The children of a node in this order; the first is the lowest. What is not in it, a sheet or an overlay, stays where it is. */
    static void order(View parent, View[] kids) {
        ViewGroup g = inside(parent);
        if (g == null) return;
        int at = 0;
        for (View k : kids) {
            if (k == null || k.getParent() != g) continue;
            if (g.indexOfChild(k) != at) {
                if (k.getParent() instanceof ViewGroup) ((ViewGroup) k.getParent()).removeView(k);
                g.addView(k, Math.min(at, g.getChildCount()));
            }
            at++;
        }
    }
    /** A view of a part that shows OP_PAINT its own way; the opacity is the core's. */
    interface Painted { void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags); }

    static void frame(View v, int l, int t, int r, int b) { if (v instanceof Holder) ((Holder) v).frame(l, t, r, b); else VeinBox.place(v, l, t, r, b); }
    static void paint(View v, int bg, int hover, int border, float borderPx, float radiusPx, float alpha, int flags) {
        // A holder's children get the paint, but for a stack, tabs and columns: their frame is around their bars too.
        if (v instanceof Holder && !(v instanceof VeinNav.Owner)) v = ((Holder) v).inside();
        if (v instanceof VeinBox) ((VeinBox) v).paint(bg, hover, border, borderPx, radiusPx, flags);
        else if (v instanceof VeinScroll) ((VeinScroll) v).paint(bg, border, borderPx, radiusPx);
        else if (v instanceof VeinText) ((VeinText) v).paint(bg, border, borderPx, radiusPx, flags);
        else if (v instanceof VeinField) ((VeinField) v).paint(bg, hover, border, borderPx, radiusPx, flags);
        else if (v instanceof VeinArea) ((VeinArea) v).paint(bg, hover, border, borderPx, radiusPx, flags);
        else if (v instanceof Painted) ((Painted) v).paint(bg, hover, border, borderPx, radiusPx, flags);
        else VeinDrawDecor.plain(v, bg, border, borderPx, radiusPx, flags);
        v.setAlpha(alpha);
    }
    static void text(View v, String s, float sizePx, int weight, int flags, int color, int align, int lines) {
        if (v instanceof VeinText) ((VeinText) v).set(s, sizePx, weight, flags, color, align, lines);
    }
    static void ink(View v, int color) { if (v instanceof VeinText) ((VeinText) v).ink(color); }
    static void pad(View v, int l, int t, int r, int b) { if (v instanceof VeinText) ((VeinText) v).pad(l, t, r, b); }
    static void content(View v, int w, int h) { if (v instanceof VeinScroll) ((VeinScroll) v).content(w, h); }
    static void transform(View v, float tx, float ty, float sx, float sy, float degrees, float ox, float oy) {
        v.setPivotX(ox * v.getWidth());
        v.setPivotY(oy * v.getHeight());
        v.setTranslationX(tx);
        v.setTranslationY(ty);
        v.setScaleX(sx);
        v.setScaleY(sy);
        v.setRotation(degrees);
    }
    static void clip(View v, boolean on) { if (v instanceof VeinBox) ((VeinBox) v).clip(on); else v.setClipToOutline(on); }
    static void shown(View v, boolean on) { v.setVisibility(on ? View.VISIBLE : View.INVISIBLE); }

    // ---- Text: what is measured is what VeinText draws

    private static final HashMap<Long, TextPaint> paints = new HashMap<>();
    /** flags: 1 monospaced. */
    static TextPaint paintFor(float sizePx, int weight, int flags) {
        long key = ((long) Float.floatToIntBits(sizePx) << 32) | ((long) VeinTextFonts.generation << 15) | ((long) weight << 4) | flags;
        TextPaint p = paints.get(key);
        if (p != null) return p;
        p = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        p.setTextSize(sizePx);
        p.setTypeface(VeinTextFonts.face("", weight, false, (flags & 1) != 0));
        paints.put(key, p);
        return p;
    }
    /** 0 start, 1 center, 2 end; in a view that runs right to left the side itself: 3 left, 4 center, 5 right. */
    static Layout.Alignment alignment(int align) {
        switch (align) {
            case 1: case 4: return Layout.Alignment.ALIGN_CENTER;
            case 2: case 3: return Layout.Alignment.ALIGN_OPPOSITE;
            default: return Layout.Alignment.ALIGN_NORMAL;
        }
    }
    /** `lines` 0 wraps without a limit, 1 is one line cut with an ellipsis, more wrap up to that many. */
    static StaticLayout layout(CharSequence s, TextPaint p, int width, int align, int lines) {
        StaticLayout.Builder b = StaticLayout.Builder.obtain(s, 0, s.length(), p, Math.max(1, width))
            .setAlignment(alignment(align))
            .setIncludePad(false)
            .setBreakStrategy(Layout.BREAK_STRATEGY_SIMPLE)
            .setHyphenationFrequency(Layout.HYPHENATION_FREQUENCY_NONE);
        if (lines > 0) b.setMaxLines(lines).setEllipsize(TextUtils.TruncateAt.END);
        return b.build();
    }
    /** The width and the height, as the bits of two floats, the width above. */
    static long measure(String s, float sizePx, int weight, int flags, float maxPx, int lines) {
        TextPaint p = paintFor(sizePx, weight, flags);
        int width = (int) Math.min(Math.ceil(maxPx), 10000000);
        if (lines == 1) width = (int) Math.min(Math.ceil(Layout.getDesiredWidth(s, p)) + 1, width);
        StaticLayout l = layout(s, p, width, 0, lines);
        float w = 0;
        for (int i = 0; i < l.getLineCount(); i++) w = Math.max(w, l.getLineWidth(i));
        float h = s.isEmpty() ? p.getFontMetrics().descent - p.getFontMetrics().ascent : l.getHeight();
        return ((long) Float.floatToIntBits(w) << 32) | (Float.floatToIntBits(h) & 0xFFFFFFFFL);
    }
    /** How far under the top the first line stands. */
    static float base(String s, float sizePx, int weight, int flags) { return -paintFor(sizePx, weight, flags).getFontMetrics().ascent; }

    // ---- Time

    static void after(int id, int ms) { main.postDelayed(() -> timer(id), Math.max(0, ms)); }
    private static boolean ticking;
    private static final Choreographer.FrameCallback tick = new Choreographer.FrameCallback() {
        @Override public void doFrame(long nanos) {
            if (!ticking || !VeinLife.front) return;
            frame(nanos);
            beat();
        }
    };
    static void frames(boolean on) {
        if (on == ticking) return;
        ticking = on;
        beat();
    }
    /** The next frame, when one is wanted: none in the background, as iOS' display link has none there. */
    static void beat() {
        Choreographer.getInstance().removeFrameCallback(tick);
        if (ticking && VeinLife.front) Choreographer.getInstance().postFrameCallback(tick);
    }

    // ---- The app

    static boolean open(String url) {
        try {
            activity.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            return true;
        } catch (Exception e) {
            return false;
        }
    }
    static void title(String t) { activity.setTitle(t); }
    static void copy(String t) {
        ClipboardManager m = (ClipboardManager) activity.getSystemService(Context.CLIPBOARD_SERVICE);
        if (m != null) m.setPrimaryClip(ClipData.newPlainText("", t));
    }
    static void focus(View v) { if (v != null) { v.setFocusableInTouchMode(true); v.requestFocus(); } }
    static void scroll(View v, int y, boolean animated) { if (v instanceof VeinScroll) ((VeinScroll) v).scrollTo(y, animated); }
    static void finish() { activity.finish(); }
    /** 1 a tick, 2 success, 3 a warning. */
    static void haptic(int kind) {
        int k = HapticFeedbackConstants.CLOCK_TICK;
        if (kind == 2) k = android.os.Build.VERSION.SDK_INT >= 30 ? HapticFeedbackConstants.CONFIRM : HapticFeedbackConstants.LONG_PRESS;
        if (kind == 3) k = android.os.Build.VERSION.SDK_INT >= 30 ? HapticFeedbackConstants.REJECT : HapticFeedbackConstants.LONG_PRESS;
        if (root != null) root.performHapticFeedback(k);
    }

    // Last, once every static field above has its value: the host's JNI_OnLoad runs inside this, and the parts' `load`
    // may already call into Java.
    static {
        System.loadLibrary("veinhost");
        System.loadLibrary("veinapp");
    }
}
