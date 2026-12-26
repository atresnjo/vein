package io.github.atresnjo.vein;

import android.content.ComponentCallbacks;
import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.BlendMode;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.Typeface;
import android.os.Build;
import android.provider.Settings;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.View;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.WeakHashMap;

/**
 * Drawing for part A3: the colors of the app as the host resolves them, a canvas (K_CANVAS) and the operations of
 * vein/canvas.blood, which masks and pictures draw too, and the gradients of `color.shade`. Canvases and charts read
 * their bytes here: they are drawn in onDraw, where a call back into Blood for every field would cost more than reading
 * them. Sizes in the bytes are points; a view's canvas is scaled to them.
 */
public final class VeinDraw extends View {
    // ---- Colors

    /** The color for a pair of the app (light, dark), a system color 1..14 or a mix of plot/color.blood, as 0xAARRGGBB:
     *  host/android/color.blood answers, registered by host/android/draw/draw.blood. `night` is 1 for the dark look. */
    static native int color(int light, int dark, int night);

    static boolean night;
    /** What Blood answered, by the pair, for the light look and the dark one. */
    @SuppressWarnings({"unchecked", "rawtypes"}) private static final HashMap<Long, Integer>[] colors = new HashMap[] {new HashMap<Long, Integer>(), new HashMap<Long, Integer>()};
    private static final WeakHashMap<View, Boolean> lookers = new WeakHashMap<>();
    private static boolean hearing;

    /** The color as it looks now; 0 is clear. Any thread may ask, but only the main thread asks Blood. */
    static int argb(int light, int dark) { return argb(light, dark, night); }
    /** A color in the light or the dark look, whichever the app has. */
    static int argb(int light, int dark, boolean night) {
        if ((light >>> 24) != 0 || (dark >>> 24) != 0) return night ? dark : light;
        if (light == 0 && dark == 0) return 0;
        long key = ((long) light << 32) | (dark & 0xffffffffL);
        HashMap<Long, Integer> known = colors[night ? 1 : 0];
        synchronized (known) {
            Integer got = known.get(key);
            if (got != null) return got;
        }
        if (android.os.Looper.myLooper() != android.os.Looper.getMainLooper()) return night ? 0xFFFFFFFF : 0xFF000000;
        int c = color(light, dark, night ? 1 : 0);
        synchronized (known) { known.put(key, c); }
        return c;
    }
    /** Operations with every color in them as it is in one look, for another thread to draw. Main thread. */
    static byte[] inked(byte[] ops, boolean dark) {
        argb(1, 1, dark); // LABEL, which symbols have
        byte[] out = ops.clone();
        ByteBuffer b = wrap(out);
        while (b.remaining() >= 4) {
            String spec = fields(b.getInt());
            if (spec == null) break;
            int star = spec.indexOf('*');
            for (int i = 0; i < (star < 0 ? spec.length() : star); i++) ink(b, spec.charAt(i), dark);
            if (star >= 0) for (int n = u(b); n > 0 && b.hasRemaining(); n--) for (int i = star + 1; i < spec.length(); i++) ink(b, spec.charAt(i), dark);
        }
        return out;
    }
    private static void ink(ByteBuffer b, char field, boolean dark) {
        if (field == 's') { bytes(b); return; }
        if (field != 'c' || b.remaining() < 8) { u(b); return; }
        int at = b.position(), c = argb(b.getInt(at), b.getInt(at + 4), dark);
        if (c >>> 24 == 0) c = 0;
        b.putInt(c).putInt(c);
    }
    static int alpha(int argb, float a) {
        if (a >= 1f) return argb;
        int n = Math.round((argb >>> 24) * Math.max(0f, a));
        return (n << 24) | (argb & 0xFFFFFF);
    }

    /** `v` draws colors of the app and is drawn again when the look turns light or dark. */
    static void looks(View v) {
        lookers.put(v, Boolean.TRUE);
        if (hearing || Vein.context == null) return;
        hearing = true;
        Context c = Vein.activity != null ? Vein.activity : Vein.context;
        night = VeinSystemApp.dark(c, (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES);
        Vein.context.getApplicationContext().registerComponentCallbacks(new ComponentCallbacks() {
            @Override public void onConfigurationChanged(Configuration now) {}
            @Override public void onLowMemory() { VeinImage.trim(); }
        });
    }
    /** The look turned light or dark, or the system's colors are others: what draws in them draws again. */
    static void relook(boolean dark) {
        night = dark;
        for (HashMap<Long, Integer> known : colors) synchronized (known) { known.clear(); }
        for (View v : new ArrayList<>(lookers.keySet())) {
            if (v instanceof Relook) ((Relook) v).relook();
            VeinDrawDecor d = VeinDrawDecor.of(v);
            if (d != null) d.relook();
            VeinDrawEffect.relook(v);
            v.invalidate();
        }
    }
    /** What is told that the look changed. */
    interface Relook { void relook(); }

    /** Whether the user asked for less motion: Android's animator scale set to 0. */
    static boolean still() {
        Context c = Vein.context;
        return c != null && Settings.Global.getFloat(c.getContentResolver(), Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f;
    }
    private static final java.util.HashSet<String> said = new java.util.HashSet<>();
    /** Says once per name that something is not on Android yet, as the host's `plug.not_yet` does. */
    static void notYet(String what) { synchronized (said) { if (said.add(what)) android.util.Log.i("vein", "not on Android yet: " + what); } }
    static float density() { return Vein.density > 0 ? Vein.density : 1f; }
    /** Body text: 16 points times the user's font scale, as the core measures size 0. */
    static float textSize(float points) {
        if (points > 0) return points;
        Context c = Vein.context;
        return 16f * (c != null ? c.getResources().getConfiguration().fontScale : 1f);
    }

    // ---- Reading bytes

    static ByteBuffer wrap(byte[] b) { return ByteBuffer.wrap(b == null ? new byte[0] : b).order(ByteOrder.LITTLE_ENDIAN); }
    static int u(ByteBuffer b) { return b.remaining() >= 4 ? b.getInt() : 0; }
    static float f(ByteBuffer b) { return b.remaining() >= 4 ? b.getFloat() : 0f; }
    static boolean flag(ByteBuffer b) { return u(b) != 0; }
    /** A color of the app, resolved for the look now. */
    static int c(ByteBuffer b) { int light = u(b), dark = u(b); return argb(light, dark); }
    static long pair(ByteBuffer b) { int light = u(b), dark = u(b); return ((long) light << 32) | (dark & 0xffffffffL); }
    static int resolve(long pair) { return argb((int) (pair >>> 32), (int) pair); }
    /** A length and that many bytes, padded to four. */
    static byte[] bytes(ByteBuffer b) {
        int n = u(b);
        if (n < 0 || n > b.remaining()) { b.position(b.limit()); return new byte[0]; }
        byte[] out = new byte[n];
        b.get(out);
        int pad = (4 - n % 4) % 4;
        b.position(Math.min(b.limit(), b.position() + pad));
        return out;
    }
    static String s(ByteBuffer b) { return new String(bytes(b), StandardCharsets.UTF_8); }

    // ---- The view of a canvas

    final int slot;
    private byte[] ops = new byte[0], from, shown;
    private float morph = -1;
    private long morphStart;
    private boolean layered;

    VeinDraw(Context c, int slot) {
        super(c);
        this.slot = slot;
        setWillNotDraw(false);
        looks(this);
    }
    static View make(int slot) { return new VeinDraw(Vein.context, slot); }

    /** OP_TEXT of a canvas: its operations. */
    static void ops(View v, byte[] b) { if (v instanceof VeinDraw) ((VeinDraw) v).set(b == null ? new byte[0] : b); }
    /** Facet 208: a new path with as many points travels to its place over `secs`; below 0 none does. */
    static void morph(View v, float secs) { if (v instanceof VeinDraw) ((VeinDraw) v).morph = secs; }

    void set(byte[] b) {
        if (java.util.Arrays.equals(b, ops)) return;
        byte[] now = shown != null ? shown : ops;
        from = morph > 0 && !still() && now.length > 0 && sameShape(now, b) ? now : null;
        morphStart = System.nanoTime();
        ops = b;
        boolean needs = needsLayer(b);
        if (needs != layered) { layered = needs; setLayerType(needs ? LAYER_TYPE_HARDWARE : LAYER_TYPE_NONE, null); }
        invalidate();
    }
    @Override protected void onDraw(Canvas canvas) {
        byte[] b = ops;
        if (from != null) {
            float t = Math.min(1f, (System.nanoTime() - morphStart) / 1e9f / morph);
            float e = t < 0.5f ? 2 * t * t : 1 - (float) Math.pow(-2 * t + 2, 2) / 2;
            b = t >= 1f ? ops : blend(from, ops, e);
            if (t >= 1f) from = null; else postInvalidateOnAnimation();
        }
        shown = b;
        canvas.save();
        float d = density();
        canvas.scale(d, d);
        paint(canvas, wrap(b), night, d);
        canvas.restore();
    }

    // ---- Operations

    /** The fields of each operation: f a number, u a whole one, c a color, s a text, `*` a count and then what follows
     *  it that many times. Null for an unknown operation. */
    static String fields(int op) {
        switch (op) {
            case 1: case 2: case 3: case 5: case 6: return "cfffff";
            case 4: return "cffffff";
            case 16: case 22: case 50: case 51: return "";
            case 17: case 18: case 52: case 53: return "ff";
            case 19: case 23: case 25: case 34: return "ffff";
            case 20: case 55: return "ffffff";
            case 21: return "fffffu";
            case 24: return "fffff";
            case 30: return "cu";
            case 31: return "c";
            case 32: case 41: case 42: case 58: return "u";
            case 33: return "uuffff*cf";
            case 40: case 43: case 54: case 56: return "f";
            case 44: return "f*f";
            case 57: return "cfff";
            case 60: return "cfffuuufs";
            case 61: return "ffffs";
            case 62: return "cfffss";
            default: return null;
        }
    }
    /** Whether each four bytes of the operations are a number that may travel: null when it cannot be walked. */
    private static boolean[] numbers(byte[] ops) {
        ByteBuffer b = wrap(ops);
        boolean[] out = new boolean[ops.length / 4];
        while (b.remaining() >= 4) {
            String spec = fields(b.getInt());
            if (spec == null) return null;
            for (int i = 0; i < spec.length(); i++) {
                char k = spec.charAt(i);
                if (k == '*') {
                    int n = u(b);
                    String each = spec.substring(i + 1);
                    for (int j = 0; j < n; j++) for (char e : each.toCharArray()) if (!field(b, e, out)) return null;
                    break;
                }
                if (!field(b, k, out)) return null;
            }
        }
        return out;
    }
    private static boolean field(ByteBuffer b, char k, boolean[] out) {
        if (k == 's') { int n = u(b); if (n < 0 || n > b.remaining()) return false; b.position(Math.min(b.limit(), b.position() + ((n + 3) & ~3))); return true; }
        int words = k == 'c' ? 2 : 1;
        if (b.remaining() < words * 4) return false;
        if (k == 'f') out[b.position() / 4] = true;
        b.position(b.position() + words * 4);
        return true;
    }
    /** Two drawings of the same operations with other numbers: one may travel to the other. */
    static boolean sameShape(byte[] a, byte[] b) {
        if (a.length != b.length) return false;
        boolean[] n = numbers(a);
        if (n == null) return false;
        ByteBuffer x = wrap(a), y = wrap(b);
        for (int i = 0; i < n.length; i++) if (!n[i] && x.getInt(i * 4) != y.getInt(i * 4)) return false;
        return numbers(b) != null;
    }
    static byte[] blend(byte[] a, byte[] b, float t) {
        boolean[] n = numbers(b);
        byte[] out = b.clone();
        if (n == null) return out;
        ByteBuffer x = wrap(a), y = wrap(b), o = wrap(out);
        for (int i = 0; i < n.length; i++) if (n[i]) { float p = x.getFloat(i * 4), q = y.getFloat(i * 4); o.putFloat(i * 4, p + (q - p) * t); }
        return out;
    }
    private static boolean needsLayer(byte[] ops) {
        ByteBuffer b = wrap(ops);
        while (b.remaining() >= 4) {
            int op = b.getInt();
            String spec = fields(op);
            if (spec == null) return false;
            if (op == 34) return true;
            if (op == 58) { if (b.remaining() >= 4 && b.getInt(b.position()) != 0) return true; }
            skip(b, spec);
        }
        return false;
    }
    static void skip(ByteBuffer b, String spec) {
        boolean[] none = new boolean[b.limit() / 4 + 1];
        for (int i = 0; i < spec.length(); i++) {
            char k = spec.charAt(i);
            if (k == '*') {
                int n = u(b);
                String each = spec.substring(i + 1);
                for (int j = 0; j < n; j++) for (char e : each.toCharArray()) field(b, e, none);
                return;
            }
            field(b, k, none);
        }
    }

    /** What strokes and fills look like, which save and restore keep. */
    private static final class State {
        float width = 1, miter = 10, alpha = 1, phase;
        Paint.Cap cap = Paint.Cap.BUTT;
        Paint.Join join = Paint.Join.MITER;
        float[] dash;
        int shadow;
        float sx, sy, sblur;
        int blend;
        final Matrix m = new Matrix();
        State copy() {
            State s = new State();
            s.width = width; s.miter = miter; s.alpha = alpha; s.phase = phase; s.cap = cap; s.join = join; s.dash = dash;
            s.shadow = shadow; s.sx = sx; s.sy = sy; s.sblur = sblur; s.blend = blend; s.m.set(m);
            return s;
        }
    }

    /** Draws canvas operations in points, y down, on a canvas already scaled to points. `dark` picks the colors; `px`
     *  is pixels a point, for shadows that Android measures in pixels. Another thread than the main one draws
     *  what `inked` made of them. */
    static void paint(Canvas canvas, ByteBuffer b, boolean dark, float px) {
        Path path = new Path();
        State st = new State();
        ArrayList<State> saved = new ArrayList<>();
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        int base = canvas.save();
        while (b.remaining() >= 4) {
            int op = b.getInt();
            String spec = fields(op);
            if (spec == null) break;
            if (op >= 1 && op <= 6) {
                int color = colorOf(b, dark);
                float[] f = new float[6];
                for (int i = 0; i < (op == 4 ? 6 : 5); i++) f[i] = f(b);
                one(canvas, p, op, alpha(color, st.alpha), f);
                continue;
            }
            if (pathOp(path, op, b, st.m)) continue;
            switch (op) {
                case 16: path.reset(); break;
                case 30: {
                    int color = colorOf(b, dark);
                    boolean even = flag(b);
                    Path here = local(path, st.m);
                    here.setFillType(even ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
                    canvas.drawPath(here, fill(p, st, alpha(color, st.alpha)));
                    break;
                }
                case 31: canvas.drawPath(local(path, st.m), stroke(p, st, alpha(colorOf(b, dark), st.alpha))); break;
                case 32: {
                    Path here = local(path, st.m);
                    here.setFillType(flag(b) ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
                    canvas.clipPath(here);
                    break;
                }
                case 33: gradient(canvas, b, path, st, p, dark); break;
                case 34: {
                    Paint clear = new Paint();
                    clear.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.CLEAR));
                    float x = f(b), y = f(b), w = f(b), h = f(b);
                    canvas.drawRect(x, y, x + w, y + h, clear);
                    break;
                }
                case 40: st.width = f(b); break;
                case 41: { int n = Math.min(2, u(b)); st.cap = n == 0 ? Paint.Cap.BUTT : n == 1 ? Paint.Cap.ROUND : Paint.Cap.SQUARE; break; }
                case 42: { int n = Math.min(2, u(b)); st.join = n == 0 ? Paint.Join.MITER : n == 1 ? Paint.Join.ROUND : Paint.Join.BEVEL; break; }
                case 43: st.miter = f(b); break;
                case 44: {
                    st.phase = f(b);
                    int n = Math.min(32, u(b));
                    float[] d = new float[n % 2 == 0 ? n : n * 2];
                    for (int i = 0; i < n; i++) d[i] = Math.max(0.01f, f(b));
                    if (n % 2 == 1) System.arraycopy(d, 0, d, n, n);
                    st.dash = n > 0 ? d : null;
                    break;
                }
                case 50: saved.add(st.copy()); canvas.save(); break;
                case 51: if (!saved.isEmpty()) { st = saved.remove(saved.size() - 1); canvas.restore(); } break;
                case 52: { float x = f(b), y = f(b); canvas.translate(x, y); st.m.preTranslate(x, y); break; }
                case 53: { float x = f(b), y = f(b); canvas.scale(x, y); st.m.preScale(x, y); break; }
                case 54: { float a = (float) Math.toDegrees(f(b)); canvas.rotate(a); st.m.preRotate(a); break; }
                case 55: {
                    Matrix t = new Matrix();
                    float a = f(b), bb = f(b), c = f(b), d = f(b), tx = f(b), ty = f(b);
                    t.setValues(new float[] {a, c, tx, bb, d, ty, 0, 0, 1});
                    canvas.concat(t);
                    st.m.preConcat(t);
                    break;
                }
                case 56: st.alpha = Math.max(0f, Math.min(1f, f(b))); break;
                case 57: {
                    st.shadow = colorOf(b, dark);
                    st.sx = f(b); st.sy = f(b); st.sblur = f(b);
                    break;
                }
                case 58: st.blend = u(b); break;
                case 60: text(canvas, b, st, dark); break;
                case 61: image(canvas, b, st, dark); break;
                case 62: glyph(canvas, b, st, dark); break;
                default: skip(b, spec);
            }
        }
        canvas.restoreToCount(base);
    }
    private static int colorOf(ByteBuffer b, boolean dark) { int light = u(b), d = u(b); return argb(light, d, dark); }

    private static Paint dressed(Paint p, State st, int color) {
        p.reset();
        p.setAntiAlias(true);
        p.setColor(color);
        if (st.shadow != 0 && (st.shadow >>> 24) != 0) p.setShadowLayer(Math.max(0.01f, st.sblur / 2), st.sx, st.sy, alpha(st.shadow, st.alpha));
        blendInto(p, st.blend);
        return p;
    }
    private static Paint fill(Paint p, State st, int color) { dressed(p, st, color).setStyle(Paint.Style.FILL); return p; }
    private static Paint stroke(Paint p, State st, int color) {
        dressed(p, st, color);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(st.width);
        p.setStrokeCap(st.cap);
        p.setStrokeJoin(st.join);
        p.setStrokeMiter(st.miter);
        if (st.dash != null) p.setPathEffect(new android.graphics.DashPathEffect(st.dash, st.phase));
        return p;
    }
    /** How what is drawn mixes with what is under it: vein's `Blend`, in Core Graphics' order. */
    static void blendInto(Paint p, int code) {
        if (code == 0) return;
        if (Build.VERSION.SDK_INT >= 29) { p.setBlendMode(blendMode(code)); return; }
        PorterDuff.Mode m = porterDuff(code);
        if (m != null) p.setXfermode(new PorterDuffXfermode(m)); else notYet("this blend mode, on Android 9");
    }
    /** From API 29. */
    static BlendMode blendMode(int code) {
        switch (code) {
            case 1: return BlendMode.MULTIPLY; case 2: return BlendMode.SCREEN; case 3: return BlendMode.OVERLAY;
            case 4: return BlendMode.DARKEN; case 5: return BlendMode.LIGHTEN; case 6: return BlendMode.COLOR_DODGE;
            case 7: return BlendMode.COLOR_BURN; case 8: return BlendMode.SOFT_LIGHT; case 9: return BlendMode.HARD_LIGHT;
            case 10: return BlendMode.DIFFERENCE; case 11: return BlendMode.EXCLUSION; case 12: return BlendMode.HUE;
            case 13: return BlendMode.SATURATION; case 14: return BlendMode.COLOR; case 15: return BlendMode.LUMINOSITY;
            case 16: return BlendMode.CLEAR; case 17: return BlendMode.SRC; case 18: return BlendMode.SRC_IN;
            case 19: return BlendMode.SRC_OUT; case 20: return BlendMode.SRC_ATOP; case 21: return BlendMode.DST_OVER;
            case 22: return BlendMode.DST_IN; case 23: return BlendMode.DST_OUT; case 24: return BlendMode.DST_ATOP;
            case 25: return BlendMode.XOR; case 26: return BlendMode.MULTIPLY; case 0: return BlendMode.SRC_OVER;
            default: return BlendMode.PLUS;
        }
    }
    static PorterDuff.Mode porterDuff(int code) {
        switch (code) {
            case 1: case 26: return PorterDuff.Mode.MULTIPLY; case 2: return PorterDuff.Mode.SCREEN; case 3: return PorterDuff.Mode.OVERLAY;
            case 4: return PorterDuff.Mode.DARKEN; case 5: return PorterDuff.Mode.LIGHTEN; case 16: return PorterDuff.Mode.CLEAR;
            case 17: return PorterDuff.Mode.SRC; case 18: return PorterDuff.Mode.SRC_IN; case 19: return PorterDuff.Mode.SRC_OUT;
            case 20: return PorterDuff.Mode.SRC_ATOP; case 21: return PorterDuff.Mode.DST_OVER; case 22: return PorterDuff.Mode.DST_IN;
            case 23: return PorterDuff.Mode.DST_OUT; case 24: return PorterDuff.Mode.DST_ATOP; case 25: return PorterDuff.Mode.XOR;
            case 0: return PorterDuff.Mode.SRC_OVER;
            case 6: case 7: case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15: return null;
            default: return PorterDuff.Mode.ADD;
        }
    }

    /** The path, built in the space of the canvas when each part was added, in the space the canvas has now. */
    private static Path local(Path path, Matrix m) {
        if (m.isIdentity()) return new Path(path);
        Matrix back = new Matrix();
        if (!m.invert(back)) return new Path(path);
        Path out = new Path();
        path.transform(back, out);
        return out;
    }
    /** Adds a path operation, transformed by `m`; false when `op` is none. */
    private static boolean pathOp(Path path, int op, ByteBuffer b, Matrix m) {
        if (op < 17 || op > 25) return false;
        Path part = new Path();
        boolean empty = path.isEmpty();
        float[] at = new float[2];
        switch (op) {
            case 17: case 18: {
                float x = f(b), y = f(b);
                at[0] = x; at[1] = y; m.mapPoints(at);
                if (op == 17 || empty) path.moveTo(at[0], at[1]); else path.lineTo(at[0], at[1]);
                return true;
            }
            case 19: {
                float[] q = {f(b), f(b), f(b), f(b)};
                m.mapPoints(q);
                if (empty) path.moveTo(q[0], q[1]);
                path.quadTo(q[0], q[1], q[2], q[3]);
                return true;
            }
            case 20: {
                float[] c = {f(b), f(b), f(b), f(b), f(b), f(b)};
                m.mapPoints(c);
                if (empty) path.moveTo(c[0], c[1]);
                path.cubicTo(c[0], c[1], c[2], c[3], c[4], c[5]);
                return true;
            }
            case 21: {
                float x = f(b), y = f(b), r = f(b), from = f(b), to = f(b);
                boolean back = flag(b);
                if (r <= 0) return true;
                Matrix back_ = new Matrix();
                boolean turned = !m.isIdentity() && m.invert(back_);
                if (turned) path.transform(back_);
                arc(path, x, y, r, from, to, back, !empty);
                if (turned) path.transform(m);
                return true;
            }
            case 22: if (!empty) path.close(); return true;
            case 23: {
                float x = f(b), y = f(b), w = f(b), h = f(b);
                part.addRect(Math.min(x, x + w), Math.min(y, y + h), Math.max(x, x + w), Math.max(y, y + h), Path.Direction.CW);
                break;
            }
            case 24: {
                float x = f(b), y = f(b), w = f(b), h = f(b), r = f(b);
                RectF box = new RectF(Math.min(x, x + w), Math.min(y, y + h), Math.max(x, x + w), Math.max(y, y + h));
                float radius = Math.max(0, Math.min(r, Math.min(box.width(), box.height()) / 2));
                part.addRoundRect(box, radius, radius, Path.Direction.CW);
                break;
            }
            default: {
                float x = f(b), y = f(b), rx = f(b), ry = f(b);
                part.addOval(new RectF(x - rx, y - ry, x + rx, y + ry), Path.Direction.CW);
            }
        }
        part.transform(m);
        path.addPath(part);
        return true;
    }
    /** An arc as Core Graphics adds one: around x, y from angle `from` to `to` in radians, y down, clockwise unless `back`.
     *  `joined` draws a line to its start instead of a new figure. */
    static void arc(Path p, float x, float y, float r, float from, float to, boolean back, boolean joined) {
        float start = (float) Math.toDegrees(from);
        float sweep = (float) Math.toDegrees(to - from);
        if (!back) { while (sweep < 0) sweep += 360; if (to - from >= 2 * Math.PI) sweep = 360; }
        else { while (sweep > 0) sweep -= 360; if (from - to >= 2 * Math.PI) sweep = -360; }
        RectF box = new RectF(x - r, y - r, x + r, y + r);
        float sx = x + r * (float) Math.cos(from), sy = y + r * (float) Math.sin(from);
        if (joined) p.lineTo(sx, sy); else p.moveTo(sx, sy);
        if (Math.abs(sweep) >= 360) { p.arcTo(box, start, sweep > 0 ? 180 : -180, false); p.arcTo(box, start + (sweep > 0 ? 180 : -180), sweep > 0 ? 180 : -180, false); }
        else p.arcTo(box, start, sweep, false);
    }

    /** A shape drawn in one call: a line, a dot, an S-curve, an arc of turns, a rounded rectangle, an elbow. */
    private static void one(Canvas c, Paint p, int op, int color, float[] f) {
        p.reset();
        p.setAntiAlias(true);
        p.setColor(color);
        boolean filled = op == 2 || op == 5;
        p.setStyle(filled ? Paint.Style.FILL : Paint.Style.STROKE);
        p.setStrokeWidth(f[0]);
        p.setStrokeCap(Paint.Cap.ROUND);
        p.setStrokeJoin(Paint.Join.MITER);
        switch (op) {
            case 1: c.drawLine(f[1], f[2], f[3], f[4], p); break;
            case 2: c.drawCircle(f[1], f[2], f[0], p); break;
            case 3: {
                Path s = new Path();
                float mid = (f[2] + f[4]) / 2;
                s.moveTo(f[1], f[2]);
                s.cubicTo(f[1], mid, f[3], mid, f[3], f[4]);
                c.drawPath(s, p);
                break;
            }
            case 4: {
                if (f[4] <= f[3]) break;
                RectF box = new RectF(f[1] - f[5], f[2] - f[5], f[1] + f[5], f[2] + f[5]);
                c.drawArc(box, (f[3] - 0.25f) * 360f, Math.min(360f, (f[4] - f[3]) * 360f), false, p);
                break;
            }
            case 5: {
                float w = Math.max(0, f[3]), h = Math.max(0, f[4]);
                float r = Math.max(0, Math.min(f[0], Math.min(w, h) / 2));
                if (r <= 0) c.drawRect(f[1], f[2], f[1] + w, f[2] + h, p);
                else c.drawRoundRect(f[1], f[2], f[1] + w, f[2] + h, r, r, p);
                break;
            }
            default: {
                float r = Math.min(6f, Math.min(Math.abs(f[3] - f[1]), Math.abs(f[4] - f[2])));
                Path e = new Path();
                e.moveTo(f[1], f[2]);
                float dx = Math.signum(f[3] - f[1]), dy = Math.signum(f[4] - f[2]);
                e.lineTo(f[3] - dx * r, f[2]);
                e.quadTo(f[3], f[2], f[3], f[2] + dy * r);
                e.lineTo(f[3], f[4]);
                c.drawPath(e, p);
            }
        }
    }

    /** Colors and their places along a gradient, two at least. */
    static final class Ramp {
        int[] colors;
        float[] at;
        static Ramp read(ByteBuffer b, boolean dark, int most) {
            int n = Math.min(most, u(b));
            if (n <= 0) return null;
            Ramp r = new Ramp();
            r.colors = new int[Math.max(2, n)];
            r.at = new float[Math.max(2, n)];
            for (int i = 0; i < n; i++) { r.colors[i] = colorOf(b, dark); r.at[i] = Math.max(0f, Math.min(1f, f(b))); }
            if (n == 1) { r.colors[1] = r.colors[0]; r.at[1] = 1f; }
            for (int i = 1; i < r.at.length; i++) if (r.at[i] < r.at[i - 1]) r.at[i] = r.at[i - 1];
            return r;
        }
        int[] faded(float a) { int[] out = colors.clone(); for (int i = 0; i < out.length; i++) out[i] = alpha(out[i], a); return out; }
    }
    private static void gradient(Canvas c, ByteBuffer b, Path path, State st, Paint p, boolean dark) {
        boolean stroke = flag(b);
        int kind = u(b);
        float x0 = f(b), y0 = f(b), x1 = f(b), y1 = f(b);
        Ramp r = Ramp.read(b, dark, 64);
        if (r == null) return;
        Path here = local(path, st.m);
        if (stroke) { Path out = new Path(); stroke(p, st, 0xFF000000).getFillPath(here, out); here = out; }
        if (here.isEmpty()) return;
        Shader s;
        int[] colors = r.faded(st.alpha);
        if (kind == 0) s = new LinearGradient(x0, y0, x1, y1, colors, r.at, Shader.TileMode.CLAMP);
        else if (kind == 1) s = new RadialGradient(x0, y0, Math.max(0.01f, x1), colors, r.at, Shader.TileMode.CLAMP);
        else {
            s = new SweepGradient(x0, y0, colors, r.at);
            Matrix turn = new Matrix();
            turn.setRotate((float) Math.toDegrees(x1), x0, y0);
            s.setLocalMatrix(turn);
        }
        Paint g = fill(p, st, 0xFF000000);
        g.setShader(s);
        c.drawPath(here, g);
    }

    private static final HashMap<Integer, Typeface> faces = new HashMap<>();
    /** The app's font in points, as Vein.paintFor has it in pixels; for the caller alone, on any thread. */
    static TextPaint font(float size, int weight, boolean mono) {
        int heavy = Math.max(1, Math.min(1000, weight == 0 ? 400 : weight)), key = heavy * 2 + (mono ? 1 : 0);
        Typeface t;
        synchronized (faces) {
            t = faces.get(key);
            if (t == null) faces.put(key, t = Typeface.create(mono ? Typeface.MONOSPACE : Typeface.DEFAULT, heavy, false));
        }
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
        p.setTextSize(textSize(size));
        p.setTypeface(t);
        return p;
    }
    private static void text(Canvas c, ByteBuffer b, State st, boolean dark) {
        int color = colorOf(b, dark);
        float x = f(b), y = f(b), size = f(b);
        int weight = u(b), mono = u(b), align = u(b);
        float max = f(b);
        String s = s(b);
        if (s.isEmpty()) return;
        TextPaint p = font(size, weight, mono != 0);
        p.setColor(alpha(color, st.alpha));
        if (st.shadow != 0) p.setShadowLayer(Math.max(0.01f, st.sblur / 2), st.sx, st.sy, alpha(st.shadow, st.alpha));
        blendInto(p, st.blend);
        CharSequence line = s;
        float w = p.measureText(s);
        if (max > 0 && w > max) { line = TextUtils.ellipsize(s, p, max, TextUtils.TruncateAt.END); w = p.measureText(line, 0, line.length()); }
        if (align == 1) x -= w / 2; else if (align == 2) x -= w;
        c.drawText(line, 0, line.length(), x, y - p.getFontMetrics().ascent, p);
    }
    private static void image(Canvas c, ByteBuffer b, State st, boolean dark) {
        float x = f(b), y = f(b), w = f(b), h = f(b);
        String name = s(b);
        RectF to = new RectF(x, y, x + w, y + h);
        if (name.startsWith("sf:")) {
            int ink = alpha(argb(1, 1, dark), st.alpha); // LABEL
            VeinImageSymbol.draw(c, name.substring(3), to, Math.min(w, h) / VeinImageSymbol.SQUARE, 400, ink, false);
            return;
        }
        Bitmap bm = VeinImage.named(name);
        if (bm == null) return;
        Paint p = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
        p.setAlpha(Math.round(255 * st.alpha));
        blendInto(p, st.blend);
        c.drawBitmap(bm, null, to, p);
    }
    private static final HashMap<String, Typeface> families = new HashMap<>();
    /** A font family by its name: one of the app's in assets/fonts, else the system's. */
    static synchronized Typeface family(String name) {
        Typeface t = families.get(name);
        if (t != null) return t;
        for (String end : new String[] {".ttf", ".otf", ".ttc"}) {
            try { t = Typeface.createFromAsset(Vein.context.getAssets(), "fonts/" + name + end); break; } catch (RuntimeException e) { t = null; }
            try { t = Typeface.createFromAsset(Vein.context.getAssets(), "fonts/" + name.replace(" ", "") + end); break; } catch (RuntimeException e) { t = null; }
        }
        if (t == null) t = Typeface.create(name, Typeface.NORMAL);
        families.put(name, t);
        return t;
    }
    private static void glyph(Canvas c, ByteBuffer b, State st, boolean dark) {
        int color = colorOf(b, dark);
        float x = f(b), y = f(b), size = f(b);
        String from = s(b), name = s(b);
        if (name.isEmpty() || from.isEmpty() || !(size > 0)) return;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setColor(alpha(color, st.alpha));
        if (name.codePointCount(0, name.length()) != 1) {
            // By its name: in a font of the app's own, from Android 12 (VeinDrawGlyphs).
            if (!VeinDrawGlyphs.draw(c, from, name, x, y, size, p)) notYet("glyphs by their names in a canvas, before Android 12 or in a font that is not the app's");
            return;
        }
        p.setTypeface(family(from));
        p.setTextSize(size);
        c.drawText(name, x, y, p);
    }

    // ---- Shapes others share

    /** Radii cut down together, as CSS does, so that none overlaps its neighbour: tl, tr, br, bl. */
    static float[] fit(float[] c, float w, float h) {
        float k = 1;
        if (c[0] + c[1] > w) k = Math.min(k, w / (c[0] + c[1]));
        if (c[3] + c[2] > w) k = Math.min(k, w / (c[3] + c[2]));
        if (c[0] + c[3] > h) k = Math.min(k, h / (c[0] + c[3]));
        if (c[1] + c[2] > h) k = Math.min(k, h / (c[1] + c[2]));
        return new float[] {Math.max(0, c[0] * k), Math.max(0, c[1] * k), Math.max(0, c[2] * k), Math.max(0, c[3] * k)};
    }
    /** A rectangle with a radius for each corner: tl, tr, br, bl. */
    static Path rounded(RectF r, float[] c) {
        Path p = new Path();
        if (r.width() <= 0 || r.height() <= 0) return p;
        float[] radii = {c[0], c[0], c[1], c[1], c[2], c[2], c[3], c[3]};
        for (int i = 0; i < 8; i++) radii[i] = Math.max(0, radii[i]);
        p.addRoundRect(r, radii, Path.Direction.CW);
        return p;
    }

    // ---- `color.shade`: gradients over a color over a checkerboard, for base's color pickers

    /** The view of `color.shade`. It takes no touch. */
    static final class Shade extends View {
        private float radius, square;
        private int check, base;
        private int[][] ramps = new int[0][];
        private int[] axes = new int[0];
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        Shade(Context c) { super(c); setWillNotDraw(false); }
        void set(byte[] args) {
            ByteBuffer b = wrap(args);
            radius = f(b); check = u(b); square = f(b); base = u(b);
            int n = Math.min(4, u(b));
            ramps = new int[n][];
            axes = new int[n];
            for (int i = 0; i < n; i++) {
                axes[i] = Math.min(3, u(b));
                int k = Math.min(64, u(b));
                ramps[i] = new int[Math.max(2, k)];
                for (int j = 0; j < k; j++) ramps[i][j] = u(b);
                if (k == 1) ramps[i][1] = ramps[i][0];
            }
            invalidate();
        }
        @Override protected void onDraw(Canvas c) {
            float d = density(), w = getWidth(), h = getHeight();
            Path clip = new Path();
            clip.addRoundRect(new RectF(0, 0, w, h), radius * d, radius * d, Path.Direction.CW);
            c.save();
            c.clipPath(clip);
            if (check != 0) {
                int q = Math.max(1, Math.round(Math.max(1f, square) * d));
                Bitmap tile = Bitmap.createBitmap(q * 2, q * 2, Bitmap.Config.ARGB_8888);
                Canvas t = new Canvas(tile);
                t.drawColor(0xFFFFFFFF);
                Paint sq = new Paint();
                sq.setColor(check);
                t.drawRect(0, 0, q, q, sq);
                t.drawRect(q, q, 2 * q, 2 * q, sq);
                p.reset();
                p.setShader(new BitmapShader(tile, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT));
                c.drawRect(0, 0, w, h, p);
            }
            if (base != 0) { p.reset(); p.setColor(base); c.drawRect(0, 0, w, h, p); }
            for (int i = 0; i < ramps.length; i++) {
                float[][] ends = {{0, h / 2, w, h / 2}, {w, h / 2, 0, h / 2}, {w / 2, 0, w / 2, h}, {w / 2, h, w / 2, 0}};
                float[] e = ends[axes[i]];
                p.reset();
                p.setShader(new LinearGradient(e[0], e[1], e[2], e[3], ramps[i], null, Shader.TileMode.CLAMP));
                c.drawRect(0, 0, w, h, p);
            }
            c.restore();
        }
    }
    static View shade(int slot) { Shade s = new Shade(Vein.context); s.setClickable(false); return s; }
    static void shadeSet(View v, byte[] args) { if (v instanceof Shade) ((Shade) v).set(args); }
}
