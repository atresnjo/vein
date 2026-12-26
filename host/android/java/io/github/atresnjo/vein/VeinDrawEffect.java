package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BlendMode;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.RecordingCanvas;
import android.graphics.RenderEffect;
import android.graphics.RenderNode;
import android.graphics.Shader;
import android.graphics.drawable.BitmapDrawable;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.view.Choreographer;
import android.view.MotionEvent;
import android.view.PixelCopy;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.WeakHashMap;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * What nodes are seen through. Filters and blends (facet 203), a shader as a fill (207), and the component `effect`
 * (vein/effect.blood): a shader over a node's children or the window, and a change from what they showed to what they
 * show; pages and overlays that come and go through one (601), and what moves an effect's progress (603).
 *
 * The children are drawn into a node of their own that has the shader as its effect: Android draws it again when what is
 * in it changes, and nothing is copied. Only the side a change leaves is a picture. Shaders need Android 13 (API 33);
 * before it a change fades and effects show the children as they are. Filters need Android 12 (API 31), those that only
 * change colors none.
 */
final class VeinDrawEffect extends VeinBox {
    private static final int FILTERED = 0x7E564E02, THROUGH = 0x7E564E03;

    // ---- Filters

    private static float[] rows(float[] m, float more) { return new float[] {m[0], m[1], m[2], 0, more, m[3], m[4], m[5], 0, more, m[6], m[7], m[8], 0, more, 0, 0, 0, 1, 0}; }
    private static float[] evenly(float k, float more) { return rows(new float[] {k, 0, 0, 0, k, 0, 0, 0, k}, more * 255); }
    /** The changes to colors as CSS has them, one after the other; null when there are none. */
    private static ColorMatrix colors(float brightness, float contrast, float saturate, float gray, float sepia, float invert, float hue) {
        ColorMatrix all = new ColorMatrix();
        boolean any = false;
        if (brightness != 1) { all.postConcat(new ColorMatrix(evenly(Math.max(0, brightness), 0))); any = true; }
        float s = saturate * (1 - Math.max(0, Math.min(1, gray)));
        if (s != 1) {
            float r = 0.2126f * (1 - s), g = 0.7152f * (1 - s), b = 0.0722f * (1 - s);
            all.postConcat(new ColorMatrix(rows(new float[] {r + s, g, b, r, g + s, b, r, g, b + s}, 0)));
            any = true;
        }
        if (contrast != 1) { all.postConcat(new ColorMatrix(evenly(contrast, 0.5f - 0.5f * contrast))); any = true; }
        if (sepia > 0) {
            float k = Math.min(1, sepia), o = 1 - k;
            all.postConcat(new ColorMatrix(rows(new float[] {o + 0.393f * k, 0.769f * k, 0.189f * k, 0.349f * k, o + 0.686f * k, 0.168f * k, 0.272f * k, 0.534f * k, o + 0.131f * k}, 0)));
            any = true;
        }
        if (invert > 0) { float k = Math.min(1, invert); all.postConcat(new ColorMatrix(evenly(1 - 2 * k, k))); any = true; }
        if (hue != 0) {
            float c = (float) Math.cos(Math.toRadians(hue)), n = (float) Math.sin(Math.toRadians(hue));
            all.postConcat(new ColorMatrix(rows(new float[] {0.213f + c * 0.787f - n * 0.213f, 0.715f - c * 0.715f - n * 0.715f, 0.072f - c * 0.072f + n * 0.928f, 0.213f - c * 0.213f + n * 0.143f, 0.715f + c * 0.285f + n * 0.140f,
                0.072f - c * 0.072f - n * 0.283f, 0.213f - c * 0.213f - n * 0.787f, 0.715f - c * 0.715f + n * 0.715f, 0.072f + c * 0.928f + n * 0.072f}, 0)));
            any = true;
        }
        return any ? all : null;
    }
    private static final class Filtered implements VeinDraw.Relook {
        final WeakReference<View> view;
        float blur, dx, dy, soft; long drop; ColorMatrix colors; int blend;
        Paint layer;
        Filtered(View v) { view = new WeakReference<>(v); }
        @Override public void relook() { View v = view.get(); if (v != null) apply(v); }
        void apply(View v) {
            ColorFilter by = colors == null ? null : new ColorMatrixColorFilter(colors);
            boolean effects = Build.VERSION.SDK_INT >= 31;
            if (effects) New.filter(v, this, by);
            else if (blur > 0 || drop != 0) VeinDraw.notYet("blur and drop shadows of a filter, below Android 12");
            layer = null;
            if (blend != 0 || by != null && !effects) {
                layer = new Paint();
                VeinDraw.blendInto(layer, blend);
                if (!effects) layer.setColorFilter(by);
            }
            layer(v);
        }
    }
    /** Facet 203. */
    static void filter(View v, byte[] bytes) {
        if (v == null) return;
        Filtered f = (Filtered) v.getTag(FILTERED);
        if (bytes == null || bytes.length == 0) {
            if (f == null) return;
            v.setTag(FILTERED, null);
            if (Build.VERSION.SDK_INT >= 31) v.setRenderEffect(null);
            layer(v);
            return;
        }
        if (f == null) { v.setTag(FILTERED, f = new Filtered(v)); VeinDraw.looks(v); }
        ByteBuffer b = VeinDraw.wrap(bytes);
        f.blur = VeinDraw.f(b);
        float brightness = VeinDraw.f(b), contrast = VeinDraw.f(b), saturate = VeinDraw.f(b), gray = VeinDraw.f(b), sepia = VeinDraw.f(b), invert = VeinDraw.f(b), hue = VeinDraw.f(b);
        f.colors = colors(brightness, contrast, saturate, gray, sepia, invert, hue);
        f.dx = VeinDraw.f(b); f.dy = VeinDraw.f(b); f.soft = VeinDraw.f(b); f.drop = VeinDraw.pair(b); f.blend = VeinDraw.u(b);
        f.apply(v);
    }
    /** VeinDraw: the look changed. */
    static void relook(View v) { Object f = v.getTag(FILTERED); if (f != null) ((Filtered) f).relook(); }
    /** A mask, a blend and a filter of colors need a layer of the node's own. */
    static void layer(View v) {
        Filtered f = (Filtered) v.getTag(FILTERED);
        VeinDrawDecor d = VeinDrawDecor.of(v);
        Paint p = f == null ? null : f.layer;
        boolean needs = p != null || d != null && d.masks();
        v.setLayerType(needs ? View.LAYER_TYPE_HARDWARE : View.LAYER_TYPE_NONE, needs ? p : null);
    }

    // ---- A shader as a fill

    /** Facet 207: VeinDrawDecor draws it in the shape of the node. */
    static final class Shading {
        private final WeakReference<View> view;
        private String source = "";
        private float[] numbers = new float[0];
        private boolean paused, timed;
        private float fps, x = -1, y = -1;
        private boolean pressed, waits;
        private long start = System.nanoTime();
        private double held;
        private Object program;
        private Paint paint;
        private Shading(View v) { view = new WeakReference<>(v); }

        private void set(ByteBuffer b) {
            String s = VeinDraw.s(b);
            boolean stops = VeinDraw.flag(b);
            fps = VeinDraw.f(b);
            VeinDraw.f(b); // the share of its pixels it is drawn at: here it is always all of them
            float[] n = numbers(b);
            if (stops && !paused) held = (System.nanoTime() - start) / 1e9;
            if (!stops && paused) start = System.nanoTime() - (long) (held * 1e9);
            paused = stops;
            boolean other = !s.equals(source) || n.length != numbers.length;
            numbers = n;
            timed = s.contains("vein.time");
            boolean points = s.contains("vein.pointer") || s.contains("vein.pressed");
            View on = view.get();
            if (on != null) { if (points) { pointed.put(on, this); VeinGesture.attach(); } else pointed.remove(on); }
            if (!other) return;
            source = s;
            program = null;
            VeinSystem.disk.execute(() -> {
                Object p = VeinDrawShader.program(s, n.length);
                Vein.main.post(() -> { View v = view.get(); if (v != null && s.equals(source) && n.length == numbers.length) { program = p; VeinDrawDecor d = VeinDrawDecor.of(v); if (d != null) d.changed(); } });
            });
        }
        /** Over all of the node, on a canvas cut to its shape. */
        void draw(Canvas c, View v) {
            if (program == null || !c.isHardwareAccelerated()) return;
            boolean still = VeinDraw.still();
            VeinDrawShader.Look l = new VeinDrawShader.Look();
            float d = VeinDraw.density();
            l.w = v.getWidth() / d; l.h = v.getHeight() / d; l.x = x; l.y = y; l.pressed = pressed ? 1 : 0;
            l.time = (float) (paused || still ? held : (System.nanoTime() - start) / 1e9);
            if (paint == null) paint = new Paint();
            New.shade(paint, program, l, numbers);
            c.drawRect(0, 0, v.getWidth(), v.getHeight(), paint);
            if (!timed || paused || still || waits) return;
            waits = true;
            VeinDrawDecor of = VeinDrawDecor.of(v);
            Runnable next = () -> { waits = false; if (of != null && of.shading == this) of.redraw(); };
            if (fps > 0 && fps < 60) v.postOnAnimationDelayed(next, (long) (1000 / fps) - 8); else v.postOnAnimation(next);
        }
        /** Where the pointer of the window is over it; `held` while a finger or button is down. */
        private void pointed(View v, boolean on, float wx, float wy, boolean held) {
            if (!on && x == -1 && y == -1 && !pressed) return;
            float[] at = on && v.getWidth() > 0 && v.getHeight() > 0 ? VeinGesture.local(v, wx, wy) : null;
            x = at == null ? -1 : at[0] / v.getWidth();
            y = at == null ? -1 : at[1] / v.getHeight();
            pressed = on && held;
            VeinDrawDecor d = VeinDrawDecor.of(v);
            if (d != null) d.redraw();
        }
    }
    static void shade(View v, byte[] bytes) {
        if (v == null) return;
        boolean gone = bytes == null || bytes.length == 0;
        VeinDrawDecor d = gone ? VeinDrawDecor.of(v) : VeinDrawDecor.ensure(v);
        if (d == null) return;
        if (gone) { d.shading = null; pointed.remove(v); }
        else { if (d.shading == null) d.shading = new Shading(v); d.shading.set(VeinDraw.wrap(bytes)); }
        d.changed();
    }
    /** Nodes whose shader reads where the pointer is, and those the finger went down on. */
    private static final WeakHashMap<View, Shading> pointed = new WeakHashMap<>();
    private static final ArrayList<View> under = new ArrayList<>();
    /** VeinGesture's window: each touch and each move of a mouse, before any view has it. */
    static void pointer(MotionEvent e) {
        if (pointed.isEmpty()) return;
        int what = e.getActionMasked();
        boolean hovers = what == MotionEvent.ACTION_HOVER_ENTER || what == MotionEvent.ACTION_HOVER_MOVE;
        boolean ends = what == MotionEvent.ACTION_UP || what == MotionEvent.ACTION_CANCEL || what == MotionEvent.ACTION_HOVER_EXIT;
        if (!hovers && !ends && what != MotionEvent.ACTION_DOWN && what != MotionEvent.ACTION_MOVE) return;
        // A finger stays with what it went down on; a mouse is over what it is over.
        if (hovers || what == MotionEvent.ACTION_DOWN) { under.clear(); under.addAll(VeinGesture.path(e.getX(), e.getY())); }
        if (ends) under.clear();
        for (View v : new ArrayList<>(pointed.keySet())) { Shading s = pointed.get(v); if (s != null) s.pointed(v, under.contains(v), e.getX(), e.getY(), !hovers); }
    }
    /** Numbers an app gives its shader: how many, and each. */
    private static float[] numbers(ByteBuffer b) {
        float[] n = new float[Math.max(0, Math.min(1024, VeinDraw.u(b)))];
        for (int i = 0; i < n.length; i++) n[i] = VeinDraw.f(b);
        return n;
    }

    // ---- What newer versions of Android have, apart: older ones never load it

    private static final class New {
        // From API 31.
        static void filter(View v, Filtered f, ColorFilter colors) {
            float px = VeinDraw.density();
            RenderEffect e = null;
            if (f.blur > 0) e = blurred(f.blur * px, null);
            if (colors != null) e = e == null ? RenderEffect.createColorFilterEffect(colors) : RenderEffect.createColorFilterEffect(colors, e);
            int ink = VeinDraw.resolve(f.drop);
            if (ink >>> 24 != 0) {
                // What is drawn, in the shadow's color, moved and soft, and then itself over it.
                RenderEffect self = e != null ? e : RenderEffect.createOffsetEffect(0, 0);
                RenderEffect shadow = RenderEffect.createOffsetEffect(f.dx * px, f.dy * px, RenderEffect.createColorFilterEffect(new PorterDuffColorFilter(ink, PorterDuff.Mode.SRC_IN), self));
                if (f.soft > 0) shadow = blurred(f.soft / 2 * px, shadow);
                e = RenderEffect.createBlendModeEffect(shadow, self, BlendMode.SRC_OVER);
            }
            v.setRenderEffect(e);
        }
        /** By a deviation in pixels, which Android wants as a radius. */
        private static RenderEffect blurred(float sigma, RenderEffect in) {
            float r = Math.max(0.01f, (sigma - 0.5f) / 0.57735f);
            return in == null ? RenderEffect.createBlurEffect(r, r, Shader.TileMode.DECAL) : RenderEffect.createBlurEffect(r, r, in, Shader.TileMode.DECAL);
        }
        // From API 33.
        static void shade(Paint p, Object program, VeinDrawShader.Look l, float[] numbers) { p.setShader(((VeinDrawShader.Program) program).with(l, numbers)); }
        static RenderEffect effect(Lens l, VeinDrawShader.Look look) { return RenderEffect.createRuntimeShaderEffect(((VeinDrawShader.Program) l.program).with(look, l.numbers), "vein_" + l.live); }
        /** The children of `v` through its shader, `reach` pixels further than its box. */
        static void draw(VeinDrawEffect v, Canvas c, VeinDrawShader.Look look, int reach) {
            RenderNode n = (RenderNode) v.node;
            if (n == null) v.node = n = new RenderNode("vein.effect");
            int w = v.getWidth() + 2 * reach, h = v.getHeight() + 2 * reach;
            n.setPosition(0, 0, w, h);
            RecordingCanvas r = n.beginRecording(w, h);
            r.translate(reach, reach);
            v.children(r);
            n.endRecording();
            n.setRenderEffect(effect(v.lens, look));
            c.save();
            c.translate(-reach, -reach);
            c.drawRenderNode(n);
            c.restore();
        }
        /** The effects of the window: its own, then changes and passages over that. */
        static void window(View at, ArrayList<Lens> all) {
            RenderEffect e = null;
            for (Lens l : all) {
                VeinDrawShader.Look look = l.look(at.getWidth() / VeinDraw.density(), at.getHeight() / VeinDraw.density());
                RenderEffect one = effect(l, look);
                e = e == null ? one : RenderEffect.createChainEffect(one, e);
            }
            at.setRenderEffect(e);
        }
    }

    // ---- What a shader is over: a box or the window

    private static final class Lens {
        String source = "", live = "content"; // which of its pictures is what is there now
        float[] numbers = new float[0];
        Object program;
        boolean paused, timed;
        float reach;
        long start = System.nanoTime();
        double held;
        /** How far it is now; `moving` is whether that goes on by itself. */
        java.util.function.DoubleUnaryOperator progress = now -> 0;
        boolean moving;

        void pause(boolean on) {
            if (on && !paused) held = (System.nanoTime() - start) / 1e9;
            if (!on && paused) start = System.nanoTime() - (long) (held * 1e9);
            paused = on;
        }
        VeinDrawShader.Look look(float w, float h) {
            VeinDrawShader.Look l = new VeinDrawShader.Look();
            l.w = w; l.h = h; l.reach = reach;
            l.time = (float) (paused || VeinDraw.still() ? held : (System.nanoTime() - start) / 1e9);
            l.progress = (float) progress.applyAsDouble(VeinDrawPlot.now());
            return l;
        }
        boolean runs() { return moving || timed && !paused && !VeinDraw.still(); }
    }
    private void children(Canvas c) { super.dispatchDraw(c); }

    // ---- The component

    private final Lens lens = new Lens();
    private Object node;
    private boolean set, changes, whole, runs, plain;
    private int round;          // of its changes
    private long value;
    private float secs;
    private double begin;       // of a change; 0 until its first frame
    private Bitmap from;        // what a change without a shader fades from
    private BitmapDrawable over; // the same for the window
    // progress
    private double at0, at1;
    private VeinDrawPlot.Way pace;
    private VeinDrawPlot.Move motion;
    // what drives it
    private boolean driven, holds, mirrored;
    private int by, passes, way;
    private long named;
    private float each, delay, rest, low, high, input;
    private double since;
    private VeinDrawPlot.Move shape;
    private boolean follows;
    private float downX, downY;

    private VeinDrawEffect(Context c, int slot) { super(c, slot); setWillNotDraw(true); lens.progress = this::far; }
    static View make(int slot) { return new VeinDrawEffect(Vein.context, slot); }
    static void set(View v, byte[] args) { if (v instanceof VeinDrawEffect) ((VeinDrawEffect) v).take(VeinDraw.wrap(args)); }
    static void gone(View v) { if (v instanceof VeinDrawEffect) ((VeinDrawEffect) v).leave(); }

    private void take(ByteBuffer b) {
        int kind = VeinDraw.u(b);
        changes = (kind & 1) != 0; whole = (kind & 2) != 0;
        String source = VeinDraw.s(b);
        float[] numbers = numbers(b);
        lens.pause(VeinDraw.flag(b));
        float reach = VeinDraw.f(b);
        lens.reach = whole ? 0 : Math.max(0, reach);
        lens.live = changes ? "to" : "content";
        boolean other = !source.equals(lens.source) || numbers.length != lens.numbers.length;
        lens.numbers = numbers;
        if (other) {
            lens.source = source;
            lens.timed = source.contains("vein.time");
            lens.program = null;
            if (!whole && source.contains("sample_backdrop")) VeinDraw.notYet("sample_backdrop in a shader: it is clear");
            // A change waits for its shader when it comes to that; an effect shows the children until it is there.
            if (!changes && !source.isEmpty()) VeinSystem.disk.execute(() -> {
                Object p = VeinDrawShader.program(source, numbers.length);
                Vein.main.post(() -> { if (source.equals(lens.source) && numbers.length == lens.numbers.length) { lens.program = p; again(); } });
            });
        }
        if (changes) {
            long v = VeinDraw.u(b) & 0xffffffffL;
            v |= (long) VeinDraw.u(b) << 32;
            secs = VeinDraw.f(b);
            plain = VeinDraw.flag(b);
            // The children did not change yet: what they show now is where it starts from.
            if (set && v != value) change();
            value = v;
        } else {
            double to = VeinDraw.f(b);
            VeinDraw.u(b); // what of a node the motion is for
            motion = b.hasRemaining() ? new VeinDrawPlot.Move(b) : null;
            if (!set) at0 = at1 = to; else if (to != at1) go(eased(VeinDrawPlot.now()), to);
        }
        set = true;
        again();
    }
    private void leave() {
        finish();
        unfollow();
        wholes.remove(this);
        window();
    }
    /** Something it draws from changed. */
    private void again() { if (whole) window(); else invalidate(); }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); if (whole && !wholes.contains(this)) wholes.add(this); if (driven) follow(); again(); }
    @Override protected void onDetachedFromWindow() { unfollow(); super.onDetachedFromWindow(); wholes.remove(this); finish(); window(); }

    @Override protected void dispatchDraw(Canvas c) {
        if (whole || changes && !runs) { super.dispatchDraw(c); return; }
        int reach = (int) Math.ceil(lens.reach * VeinDraw.density());
        if (from != null) {
            // A fade: the old picture goes over the new children.
            float t = (float) far(VeinDrawPlot.now());
            super.dispatchDraw(c);
            Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
            p.setAlpha(Math.round(255 * (1 - t)));
            c.drawBitmap(from, -reach, -reach, p);
            if (lens.moving) postInvalidateOnAnimation(); else over();
            return;
        }
        int most = Math.min(c.getMaximumBitmapWidth(), c.getMaximumBitmapHeight());
        if (lens.program == null || !c.isHardwareAccelerated() || getWidth() == 0 || getHeight() == 0 || Math.max(getWidth(), getHeight()) + 2 * reach > most) { super.dispatchDraw(c); return; }
        float d = VeinDraw.density();
        VeinDrawShader.Look look = lens.look(getWidth() / d, getHeight() / d);
        look.reach = reach / d;
        New.draw(this, c, look, reach);
        if (changes && !lens.moving) over(); else if (lens.runs()) postInvalidateOnAnimation();
    }

    // ---- A change

    private void change() {
        View at = whole ? ground() : this;
        boolean seen = at != null && at.isAttachedToWindow() && at.isShown() && at.getWidth() > 0 && at.getHeight() > 0;
        if (secs <= 0 || !seen) { finish(); return; }
        Object program = VeinDraw.still() || lens.source.isEmpty() ? null : VeinDrawShader.program(lens.source, lens.numbers.length);
        if (program == null && plain) { finish(); return; }
        Bitmap was = whole ? screen(at, 0) : runs ? screen(this, (int) Math.ceil(lens.reach * VeinDraw.density())) : shot(this, (int) Math.ceil(lens.reach * VeinDraw.density()));
        finish();
        if (was == null) return;
        lens.program = program;
        if (program != null) picture(program, "from", was);
        else if (whole) { over = new BitmapDrawable(getResources(), was); over.setBounds(0, 0, at.getWidth(), at.getHeight()); at.getOverlay().add(over); }
        else from = was;
        begin = 0;
        round++;
        runs = true;
        lens.moving = true;
        again();
    }
    private static void picture(Object program, String name, Bitmap b) { ((VeinDrawShader.Program) program).picture(name, b); }
    /** It is at its end, once the frame that says so is drawn. */
    private void over() { int now = round; Vein.main.post(() -> { if (round == now) finish(); }); }
    private void finish() {
        if (!runs) return;
        runs = false;
        lens.moving = false;
        lens.program = null;
        from = null;
        if (over != null) { View at = ground(); if (at != null) at.getOverlay().remove(over); over = null; }
        again();
    }

    // ---- Progress

    private double far(double now) {
        if (changes) {
            if (begin == 0) begin = now;
            double p = (now - begin) / secs;
            lens.moving = p < 1;
            return Math.min(1, p);
        }
        if (!driven) return eased(now);
        if (by >= 3) { if (!holds) return eased(now); lens.moving = false; return share(rest + input); }
        // As transforms do, it stays with less motion: a clock goes to its end at once, loops and scrolling do nothing.
        boolean rests = VeinDraw.still();
        if (by != 0) { if (rests || followed() == null) return eased(now); lens.moving = false; return share(input); }
        double t = now - since - delay;
        boolean last = each <= 0, turned = (way & 1) != 0;
        double pass = last ? 0 : Math.floor(t / each);
        if (rests) { last = passes != 0; pass = last ? 0 : -1; }
        if (pass < 0) { lens.moving = !rests; return turned ? 1 : 0; }
        boolean ended = passes != 0 && (last || pass >= passes), counts = !last;
        if (ended) { pass = passes - 1; counts = true; }
        double x = ended || !counts ? 1 : t / each - pass;
        if (turned != (way >= 2 && counts && pass % 2 >= 1)) x = 1 - x;
        lens.moving = !ended && counts;
        return shape == null ? x : shape.far(x);
    }
    private double eased(double now) {
        lens.moving = pace != null && !VeinDrawPlot.over(pace, now);
        if (!lens.moving) { pace = null; return at1; }
        return at0 + (at1 - at0) * VeinDrawPlot.progress(pace, now);
    }
    private void go(double from, double to) {
        at0 = from; at1 = to;
        pace = motion == null || VeinDraw.still() ? null : new VeinDrawPlot.Way(motion, VeinDrawPlot.now(), 0, 1);
    }
    private double share(double x) { return high == low ? 0 : Math.max(0, Math.min(1, (x - low) / (high - low))); }

    /** Facet 603, `View.drives_progress`. */
    static void drive(View v, byte[] bytes) {
        if (!(v instanceof VeinDrawEffect)) return;
        VeinDrawEffect e = (VeinDrawEffect) v;
        e.driven = bytes != null && bytes.length > 0;
        e.holds = false;
        if (e.driven) {
            ByteBuffer b = VeinDraw.wrap(bytes);
            int by = VeinDraw.u(b);
            e.by = by & 15; e.mirrored = (by & 16) != 0;
            e.each = VeinDraw.f(b); e.delay = VeinDraw.f(b); e.passes = VeinDraw.u(b); e.way = VeinDraw.u(b);
            VeinDraw.u(b); // a new run only makes the bytes differ
            e.named = VeinDraw.u(b) & 0xffffffffL;
            e.named |= (long) VeinDraw.u(b) << 32;
            e.rest = VeinDraw.f(b); e.low = VeinDraw.f(b); e.high = VeinDraw.f(b);
            VeinDraw.u(b);
            e.shape = b.hasRemaining() ? new VeinDrawPlot.Move(b) : null;
            if (e.by == 0) { e.since = VeinDrawPlot.now(); e.pace = null; }
            if (e.isAttachedToWindow()) e.follow();
        }
        e.again();
    }

    // A scroll view: the one around it, or one by its name.

    private static final HashMap<Long, WeakReference<View>> scrolls = new HashMap<>();
    /** Facet 413 (host/android/motion/drive.blood) gives a scroll view a name others follow it by; 0 takes it away. */
    static void name(View scroll, int low, int high) {
        if (scroll == null) return;
        // One in a list goes by another name with another item.
        scrolls.values().removeIf(v -> v.get() == null || v.get() == scroll);
        long id = (low & 0xffffffffL) | (long) high << 32;
        if (id != 0) scrolls.put(id, new WeakReference<>(scroll));
    }
    private View followed() {
        if (named != 0) { WeakReference<View> v = scrolls.get(named); return v == null ? null : v.get(); }
        for (ViewParent p = getParent(); p instanceof View; p = p.getParent()) if (p instanceof VeinGestureScroll) return (View) p;
        return null;
    }
    private final ViewTreeObserver.OnScrollChangedListener scrolled = this::scrolls;
    private void scrolls() {
        if (!driven || by != 1 && by != 2) return;
        // Points of the content, sideways from the side it starts, as A6's drives have them.
        float now = VeinGestureScroll.at(followed())[by == 1 ? 0 : 1];
        if (now != now || now == input) return;
        input = now;
        again();
    }
    private void unfollow() { if (follows) getViewTreeObserver().removeOnScrollChangedListener(scrolled); follows = false; }
    private void follow() {
        if (by != 1 && by != 2) return;
        if (!follows) { follows = true; getViewTreeObserver().addOnScrollChangedListener(scrolled); }
        post(this::scrolls);
    }

    // A finger along one side.

    private boolean drags() { return driven && by >= 3; }
    private boolean moved(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: downX = e.getRawX(); downY = e.getRawY(); return false;
            case MotionEvent.ACTION_MOVE: {
                float dx = e.getRawX() - downX, dy = e.getRawY() - downY, along = by == 3 ? dx : dy, aside = by == 3 ? dy : dx;
                if (!holds) {
                    if (Math.abs(along) < ViewConfiguration.get(getContext()).getScaledTouchSlop() || Math.abs(along) < Math.abs(aside)) return false;
                    holds = true;
                    VeinGesture.taken();
                    if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
                }
                input = along / VeinDraw.density() * (by == 3 && mirrored ? -1 : 1);
                again();
                return true;
            }
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_CANCEL:
                if (!holds) return false;
                holds = false;
                go(share(rest + input), at1);
                again();
                return true;
            default: return holds;
        }
    }
    @Override public boolean onInterceptTouchEvent(MotionEvent e) { return drags() && moved(e) || super.onInterceptTouchEvent(e); }
    @Override public boolean onTouchEvent(MotionEvent e) { if (!drags()) return super.onTouchEvent(e); return moved(e) | super.onTouchEvent(e) | e.getActionMasked() == MotionEvent.ACTION_DOWN; }

    // ---- The window

    private static final ArrayList<VeinDrawEffect> wholes = new ArrayList<>();
    private static final ArrayList<Passage> passages = new ArrayList<>();
    private static boolean waits;
    /** In the background nothing moves; back in front it goes on. */
    private static final VeinLife.Life life = new VeinLife.Life() { @Override public void life(boolean front) { if (front) window(); } };
    static { VeinLife.on(life); }
    /** What all of the window is in, overlays too. */
    private static View ground() { return Vein.activity == null ? null : Vein.activity.findViewById(android.R.id.content); }
    /** Gives the window its effects as they are now, and again with each frame while one moves. */
    private static void window() {
        View at = ground();
        if (at == null) return;
        ArrayList<Lens> all = new ArrayList<>();
        // Of the effects of a window the last one draws.
        for (int i = wholes.size() - 1; i >= 0; i--) { VeinDrawEffect e = wholes.get(i); if (!e.changes && e.lens.program != null) { all.add(e.lens); break; } }
        ArrayList<VeinDrawEffect> ran = new ArrayList<>();
        boolean moves = false;
        for (VeinDrawEffect e : wholes) {
            if (!e.changes || !e.runs) continue;
            if (e.lens.program != null) all.add(e.lens);
            else if (e.over != null) { e.over.setAlpha(Math.round(255 * (1 - (float) e.far(VeinDrawPlot.now())))); at.invalidate(); }
            ran.add(e);
        }
        for (Passage p : passages) all.add(p.lens);
        if (Build.VERSION.SDK_INT >= 33) New.window(at, all);
        for (Lens l : all) moves |= l.runs();
        for (VeinDrawEffect e : ran) { moves |= e.lens.moving; if (!e.lens.moving) e.over(); }
        for (Passage p : new ArrayList<>(passages)) if (!p.lens.moving) Vein.main.post(p::end);
        if (moves && !waits && VeinLife.front) { waits = true; Choreographer.getInstance().postFrameCallback(t -> { waits = false; window(); }); }
    }

    // ---- Pages and overlays that come and go through a shader

    private static final class Through { String source; float[] numbers; float secs; }
    /** Facet 601, `vein.passes_through`. */
    static void through(View v, byte[] bytes) {
        if (v == null) return;
        if (bytes == null || bytes.length == 0) { v.setTag(THROUGH, null); return; }
        ByteBuffer b = VeinDraw.wrap(bytes);
        Through t = new Through();
        t.source = VeinDraw.s(b); t.numbers = numbers(b); t.secs = VeinDraw.f(b);
        v.setTag(THROUGH, t);
    }
    private static final class Passage {
        final Lens lens = new Lens();
        Runnable then;
        double begin;
        void end() { if (!passages.remove(this)) return; window(); if (then != null) then.run(); }
    }
    /**
     * For what shows pages and overlays: `v` comes or goes, and the window goes from how it looks to how it will look
     * through the shader `v` has. Call it in the turn in which `v` is added or taken out, before the next frame, and
     * without a motion of your own. False when it has no shader that runs here: play your own. `then` runs at the end.
     */
    static boolean passes(View v, boolean comes, Runnable then) {
        Through t = v == null ? null : (Through) v.getTag(THROUGH);
        View at = ground();
        if (t == null || at == null || at.getWidth() == 0 || at.getHeight() == 0 || t.secs <= 0 || VeinDraw.still()) return false;
        Object program = VeinDrawShader.program(t.source, t.numbers.length);
        if (program == null) return false;
        for (Passage p : new ArrayList<>(passages)) p.end();
        Bitmap was = screen(at, 0);
        if (was == null) return false;
        Passage p = new Passage();
        // `from` is the window without it, `to` with it, both ways.
        picture(program, comes ? "from" : "to", was);
        p.lens.program = program;
        p.lens.numbers = t.numbers;
        p.lens.timed = t.source.contains("vein.time");
        p.lens.live = comes ? "to" : "from";
        p.lens.moving = true;
        p.then = then;
        p.lens.progress = now -> {
            if (p.begin == 0) p.begin = now;
            double x = Math.min(1, (now - p.begin) / t.secs);
            p.lens.moving = x < 1;
            return comes ? x : 1 - x;
        };
        passages.add(p);
        window();
        return true;
    }

    // ---- Pictures

    /** A canvas that also takes pictures that are only on the GPU; A6's `VeinMotion.dissolve` draws views into one. */
    static final class Paper extends Canvas {
        Paper(Bitmap b) { super(b); }
        private static Bitmap soft(Bitmap b) { if (b.getConfig() != Bitmap.Config.HARDWARE) return b; Bitmap s = b.copy(Bitmap.Config.ARGB_8888, false); return s == null ? b : s; }
        @Override public void drawBitmap(Bitmap b, float l, float t, Paint p) { super.drawBitmap(soft(b), l, t, p); }
        @Override public void drawBitmap(Bitmap b, Matrix m, Paint p) { super.drawBitmap(soft(b), m, p); }
        @Override public void drawBitmap(Bitmap b, Rect s, Rect d, Paint p) { super.drawBitmap(soft(b), s, d, p); }
        @Override public void drawBitmap(Bitmap b, Rect s, RectF d, Paint p) { super.drawBitmap(soft(b), s, d, p); }
    }
    /** The children of a box as they are now, `more` pixels further than it; null when they can not be drawn into one. */
    private static Bitmap shot(VeinDrawEffect v, int more) {
        try {
            Bitmap b = Bitmap.createBitmap(v.getWidth() + 2 * more, v.getHeight() + 2 * more, Bitmap.Config.ARGB_8888);
            Canvas c = new Paper(b);
            c.translate(more, more);
            v.children(c);
            return b;
        } catch (RuntimeException | OutOfMemoryError e) { return screen(v, more); }
    }
    private static Handler shots;
    /** What the screen shows where `v` is, as its last frame has it; null when that can not be had soon. */
    private static Bitmap screen(View v, int more) {
        if (Vein.activity == null || !v.isAttachedToWindow()) return null;
        try {
            if (shots == null) { HandlerThread t = new HandlerThread("vein-shots"); t.start(); shots = new Handler(t.getLooper()); }
            int[] at = new int[2];
            v.getLocationInWindow(at);
            View window = Vein.activity.getWindow().getDecorView();
            Rect r = new Rect(at[0] - more, at[1] - more, at[0] + v.getWidth() + more, at[1] + v.getHeight() + more), in = new Rect(r);
            if (!in.intersect(0, 0, window.getWidth(), window.getHeight())) return null;
            Bitmap part = Bitmap.createBitmap(in.width(), in.height(), Bitmap.Config.ARGB_8888);
            CountDownLatch done = new CountDownLatch(1);
            int[] said = {PixelCopy.ERROR_UNKNOWN};
            PixelCopy.request(Vein.activity.getWindow(), in, part, n -> { said[0] = n; done.countDown(); }, shots);
            if (!done.await(150, TimeUnit.MILLISECONDS) || said[0] != PixelCopy.SUCCESS) return null;
            if (in.equals(r)) return part;
            Bitmap all = Bitmap.createBitmap(r.width(), r.height(), Bitmap.Config.ARGB_8888);
            new Canvas(all).drawBitmap(part, in.left - r.left, in.top - r.top, null);
            return all;
        } catch (IllegalArgumentException | OutOfMemoryError e) { return null; }
        catch (InterruptedException e) { Thread.currentThread().interrupt(); return null; }
    }
}
