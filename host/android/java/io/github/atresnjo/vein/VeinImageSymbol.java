package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.SystemClock;
import android.view.View;
import java.util.HashMap;
import java.util.Locale;

/**
 * Symbols by the names SF Symbols has for them: the kind `K_ICON`, what facet 190 adds (weight, layers in colors, a value,
 * effects), and `draw` for the other parts. VeinImageSymbols has the icons and which of them shows a name.
 *
 * A name it does not have is put together as SF Symbols' names are: `NAME.circle`, `.square` and `.rectangle`, also
 * `.fill`, have NAME small inside of that; `NAME.slash` is crossed out; `NAME.badge.OTHER` has OTHER small in its lower
 * corner, `NAME.badge` a dot in the upper one; a letter or a number up to two digits is written: `12.circle.fill`. What is
 * still not found loses its last words until something is, and says so once.
 */
final class VeinImageSymbol extends View {
    /** A symbol's square on the grid of its paths, and how many times as large as the letters around it it is. */
    static final float GRID = 1200, SQUARE = 1.3f;
    /** How wide the lines of the icons are, and how much a step of weight adds. */
    private static final float LINE = 75, STEP = 14, WHOLE = GRID * 20 / 24;

    // ---- Shapes, all on the grid

    /** A part of a symbol. The first (0) is what it is about, the next what that lies on or is marked with. */
    private static final class Layer { final Path shape; final int rank; Layer(Path shape, int rank) { this.shape = shape; this.rank = rank; } }
    private static final class Symbol {
        /** For one color: what lies on something filled is cut out of it. For several it is drawn over it. */
        Layer[] flat, layered;
        /** It is what was asked for, and not only close to it. */
        boolean exact = true;
        Symbol(Layer[] flat, Layer[] layered, boolean exact) { this.flat = flat; this.layered = layered; this.exact = exact; }
    }
    private static Symbol plain(Path p) { Layer[] one = {new Layer(p, 0)}; return new Symbol(one, one, true); }
    private static Path moved(Path p, Matrix m) { Path out = new Path(); p.transform(m, out); return out; }
    private static Path without(Path a, Path b) { Path p = new Path(); return p.op(a, b, Path.Op.DIFFERENCE) ? p : a; }
    private static Path both(Path a, Path b) { Path p = new Path(); return p.op(a, b, Path.Op.UNION) ? p : a; }
    private static Path stroked(Path p, float by) {
        Paint k = new Paint();
        k.setStyle(Paint.Style.STROKE);
        k.setStrokeWidth(by);
        k.setStrokeCap(Paint.Cap.ROUND);
        k.setStrokeJoin(Paint.Join.ROUND);
        Path out = new Path();
        k.getFillPath(p, out);
        return out;
    }
    /** Its lines so much wider, all around. */
    private static Path thicker(Path p, float by) { return by <= 0 ? p : both(p, stroked(p, by)); }
    /** There are no thinner ones than the regular one. */
    private static int stepsOf(int weight) { return weight < 450 ? 0 : weight < 550 ? 1 : weight < 650 ? 2 : weight < 750 ? 3 : 4; }
    private static Path disc(float x, float y, float r) { Path p = new Path(); p.addCircle(x, y, r, Path.Direction.CW); return p; }
    /** `part` of its size around x, y, which is where the middle of the grid goes. */
    private static Matrix within(float part, float x, float y) { Matrix m = new Matrix(); m.setScale(part, part); m.postTranslate(x - GRID / 2 * part, y - GRID / 2 * part); return m; }
    private static Path icon(String name) { String d = VeinImageSymbols.path(name); return d == null ? null : VeinImageSvg.path(d); }
    private static Path written(String text) {
        Paint f = new Paint();
        f.setTypeface(Typeface.create(Typeface.DEFAULT, 600, false));
        f.setTextSize(GRID);
        Path p = new Path();
        f.getTextPath(text, 0, text.length(), 0, 0, p);
        RectF r = new RectF();
        p.computeBounds(r, true);
        if (r.width() <= 0 || r.height() <= 0) return null;
        // Letters are all one size, unless they are too wide.
        float part = Math.min(1, WHOLE / Math.max(r.width(), r.height()));
        Matrix m = new Matrix();
        m.setScale(part, part);
        m.postTranslate(GRID / 2 - r.centerX() * part, GRID / 2 - r.centerY() * part);
        return moved(p, m);
    }

    // ---- Names

    private static Path whole(Symbol s) { Path all = null; for (Layer l : s.flat) all = all == null ? l.shape : both(all, l.shape); return all; }
    /** `in` small in the middle of `frame`: cut out of one that is filled, else inside of its line. */
    private static Symbol enclosed(Path frame, Symbol in, boolean filled, float part) {
        if (frame == null || in == null) return null;
        // Its lines stay nearly as wide as the frame's.
        Path little = thicker(moved(whole(in), within(part, GRID / 2, GRID / 2)), LINE * (1 - part) * 0.8f);
        Layer[] flat = filled ? new Layer[] {new Layer(without(frame, little), 0)} : new Layer[] {new Layer(frame, 0), new Layer(little, 0)};
        return new Symbol(flat, new Layer[] {new Layer(frame, 1), new Layer(little, 0)}, in.exact);
    }
    private static Symbol made(String how, boolean parts, int deep) {
        if (how.isEmpty()) return null;
        if (how.charAt(0) == '\'') { Path p = written(how.substring(1)); return p == null ? null : plain(p); }
        if (how.charAt(0) != '=') { Path p = icon(how); return p == null ? null : plain(p); }
        how = how.substring(1);
        int n = how.length();
        if (n > 2 && how.charAt(n - 2) == '/') {
            Symbol s = put(how.substring(0, n - 2), parts, deep);
            if (s == null) return null;
            char turn = how.charAt(n - 1);
            Matrix m = new Matrix();
            if (turn == 'x') m.setScale(-1, 1, GRID / 2, GRID / 2); else m.setRotate(turn == 'l' ? 90 : -90, GRID / 2, GRID / 2);
            return new Symbol(turned(s.flat, m), turned(s.layered, m), s.exact);
        }
        int at = -1;
        for (int i = 0; i < n && at < 0; i++) if (how.charAt(i) == '+' || how.charAt(i) == '-') at = i;
        if (at >= 0) {
            Symbol a = put(how.substring(0, at), false, deep), b = put(how.substring(at + 1), false, deep);
            return a == null || b == null ? null : enclosed(whole(a), b, how.charAt(at) == '-', 0.5f);
        }
        return put(how, parts, deep);
    }
    private static Layer[] turned(Layer[] all, Matrix m) { Layer[] out = new Layer[all.length]; for (int i = 0; i < out.length; i++) out[i] = new Layer(moved(all[i].shape, m), all[i].rank); return out; }
    private static Path band(float wide) { Path line = new Path(); line.moveTo(140, 140); line.lineTo(1060, 1060); return stroked(line, wide); }
    private static Symbol crossedOut(Symbol s) {
        Path left = without(whole(s), band(LINE * 3.2f)), line = band(LINE);
        return new Symbol(new Layer[] {new Layer(left, 0), new Layer(line, 0)}, new Layer[] {new Layer(left, 1), new Layer(line, 0)}, s.exact);
    }
    private static Symbol badged(Symbol s, String badge, int deep) {
        if (badge.isEmpty()) {
            float x = 930, y = 270, r = 170;
            Path left = without(whole(s), disc(x, y, r + LINE)), dot = disc(x, y, r);
            return new Symbol(new Layer[] {new Layer(left, 0), new Layer(dot, 0)}, new Layer[] {new Layer(left, 1), new Layer(dot, 0)}, s.exact);
        }
        // Simple marks lie on a disc of their own.
        float x = 900, y = 900, r = 270;
        boolean mark = " plus minus xmark checkmark questionmark exclamationmark ellipsis ".contains(" " + badge + " ");
        Symbol other = put(mark ? badge + ".circle.fill" : badge, false, deep);
        if (other == null) return null;
        Path left = without(whole(s), disc(x, y, r + LINE * 0.8f)), on = moved(whole(other), within(r * 2 / WHOLE, x, y));
        return new Symbol(new Layer[] {new Layer(left, 0), new Layer(on, 0)}, new Layer[] {new Layer(left, 1), new Layer(on, 0)}, s.exact && other.exact);
    }
    private static boolean isShort(String s) {
        if (s.length() == 1) return Character.isLetterOrDigit(s.charAt(0));
        return s.length() == 2 && Character.isDigit(s.charAt(0)) && Character.isDigit(s.charAt(1));
    }
    private static String cut(String s, String end) { return s.length() > end.length() && s.endsWith(end) ? s.substring(0, s.length() - end.length()) : s; }
    private static final String[][] FRAMES = {{".circle", "circle"}, {".square", "square"}, {".app", "square"}, {".rectangle", "rectangle_landscape"}, {".capsule", "capsule"}};
    /** `parts`: rather put together than whole from the table, for those in several colors. */
    private static Symbol put(String name, boolean parts, int deep) {
        if (deep > 12) return null;
        String how = VeinImageSymbols.row(name);
        if (how != null && !(parts && how.charAt(0) != '=')) return made(how, parts, deep + 1);
        String base = cut(name, ".fill");
        boolean filled = !base.equals(name);
        for (String[] f : FRAMES) {
            String in = cut(base, f[0]);
            if (in.equals(base)) continue;
            in = cut(in, ".crop");
            Symbol inner;
            if (isShort(in)) { Path p = written(in.toUpperCase(Locale.ROOT)); inner = p == null ? null : plain(p); } else inner = put(in, false, deep + 1);
            if (inner == null && filled) inner = put(in + ".fill", false, deep + 1);
            if (inner == null) break;
            boolean flat = f[0].equals(".capsule") || f[0].equals(".rectangle");
            Symbol s = enclosed(icon(f[1] + (filled ? ":f" : ":r")), inner, filled, flat ? 0.5f : 0.6f);
            if (s != null) return s;
            break;
        }
        String of = cut(base, ".slash");
        if (!of.equals(base)) {
            Symbol s = filled ? put(of + ".fill", false, deep + 1) : null;
            if (s == null) s = put(of, false, deep + 1);
            if (s != null) return crossedOut(s);
        }
        int at = name.lastIndexOf(".badge");
        if (at > 0 && (at + 6 == name.length() || name.charAt(at + 6) == '.')) {
            String badge = name.substring(Math.min(at + 7, name.length()));
            // `NAME.badge.OTHER.fill` is a filled NAME.
            boolean solid = badge.equals("fill") || badge.endsWith(".fill");
            badge = badge.equals("fill") ? "" : cut(badge, ".fill");
            Symbol s = solid ? put(name.substring(0, at) + ".fill", false, deep + 1) : null;
            if (s == null) s = put(name.substring(0, at), false, deep + 1);
            if (s != null) { Symbol b = badged(s, badge, deep + 1); if (b != null) return b; }
        }
        if (how != null) return made(how, false, deep + 1);
        if (filled) return put(base, parts, deep + 1);
        if (isShort(name)) { Path p = written(name); return p == null ? null : plain(p); }
        return null;
    }
    private static Symbol closest(String name) {
        Symbol s = put(name, false, 0);
        if (s != null) {
            // Those of several parts have to be put together from them, where the table has them in one.
            Symbol p = put(name, true, 0);
            if (p != null && p.layered.length > 1) s = new Symbol(s.flat, p.layered, s.exact);
            return s;
        }
        for (String less = name; ; ) {
            int dot = less.lastIndexOf('.');
            if (dot < 0) return null;
            less = less.substring(0, dot);
            s = put(less, false, 0);
            if (s != null) return new Symbol(s.flat, s.layered, false);
        }
    }

    private static final HashMap<String, Symbol> kept = new HashMap<>();
    private static Layer[] heavier(Layer[] all, int steps) { Layer[] out = new Layer[all.length]; for (int i = 0; i < out.length; i++) out[i] = new Layer(thicker(all[i].shape, STEP * steps), all[i].rank); return out; }
    /** Null for a name that means nothing here. Any thread. */
    private static synchronized Symbol symbol(String name, int weight) {
        if (name == null || name.isEmpty()) return null;
        int steps = stepsOf(weight);
        String key = steps + name;
        if (kept.containsKey(key)) return kept.get(key);
        Symbol s;
        if (steps > 0) {
            s = symbol(name, 400);
            if (s != null) s = new Symbol(heavier(s.flat, steps), heavier(s.layered, steps), s.exact);
        } else {
            s = closest(name);
            if (s == null || !s.exact) android.util.Log.i("vein", "there is no symbol \"" + name + "\" on Android" + (s == null ? "" : "; one close to it stands in"));
        }
        kept.put(key, s);
        return s;
    }
    private static final HashMap<String, Boolean> here = new HashMap<>();
    /** Whether a symbol of that name is here, and not only one close to it. */
    static synchronized boolean has(String name) {
        Boolean is = here.get(name);
        if (is == null) { Symbol s = name.isEmpty() ? null : put(name, false, 0); here.put(name, is = s != null && s.exact); }
        return is;
    }

    /** From one that is off to one that is all on; those of `ALWAYS` have something on also at 0. */
    private static final String[][] VARY = {
        {"wifi", "wifi_4:r", "wifi_3:r", "wifi_2:r", "wifi_1:r"},
        {"cellularbars", "cellular_data_5:f", "cellular_data_4:f", "cellular_data_3:f", "cellular_data_2:f", "cellular_data_1:f"},
    }, ALWAYS = {
        {"speaker.wave.1", "speaker_0:r", "speaker_1:r"}, {"speaker.wave.2", "speaker_0:r", "speaker_1:r", "speaker_2:r"}, {"speaker.wave.3", "speaker_0:r", "speaker_1:r", "speaker_2:r"},
        {"speaker.wave.1.fill", "speaker_0:f", "speaker_1:f"}, {"speaker.wave.2.fill", "speaker_0:f", "speaker_1:f", "speaker_2:f"}, {"speaker.wave.3.fill", "speaker_0:f", "speaker_1:f", "speaker_2:f"},
    };
    private static synchronized Path step(String icon, int weight) {
        String key = stepsOf(weight) + "=" + icon;
        Symbol s = kept.get(key);
        if (s == null) { Path p = icon(icon); if (p == null) return null; kept.put(key, s = plain(thicker(p, STEP * stepsOf(weight)))); }
        return s.flat[0].shape;
    }
    /** The symbol with `value` of it on, 0 to 1: all of it, and what is on (null for nothing). Null for one that has no value. */
    private static Path[] levels(String name, float value, int weight) {
        for (int k = 0; k < 2; k++)
            for (String[] v : k == 0 ? VARY : ALWAYS) {
                if (!v[0].equals(name)) continue;
                int most = v.length - 1 - k, n = Math.max(0, Math.min(most, (int) Math.ceil(value * most - 0.001f))) + k;
                Path all = step(v[v.length - 1], weight);
                return all == null ? null : new Path[] {all, n > 0 ? step(v[n], weight) : null};
            }
        return null;
    }
    /** It points where one reads on or back: from the right to the left it is the other way around. */
    static boolean readsAlong(String name) {
        for (String one : new String[] {"list.bullet", "list.number", "list.dash", "list.star", "checklist", "increase.indent", "decrease.indent", "text.append", "text.insert"}) if (name.startsWith(one)) return true;
        // `chevron.forward`, but not the `forward` of a player.
        for (String one : new String[] {".forward", ".backward", ".leading", ".trailing", ".leadinghalf", ".trailinghalf"}) {
            int at = name.indexOf(one), end = at + one.length();
            if (at >= 0 && (end == name.length() || name.charAt(end) == '.')) return true;
        }
        return false;
    }

    // ---- Drawing

    private static void layers(Canvas c, Layer[] all, int[] inks, Paint p) { for (Layer l : all) if (inks[l.rank] >>> 24 != 0) { p.setColor(inks[l.rank]); c.drawPath(l.shape, p); } }
    private static void onto(Canvas c, RectF box, float side, boolean mirrored) {
        side = Math.max(1, side);
        c.translate(box.centerX() - side / 2, box.centerY() - side / 2);
        c.scale(side / GRID, side / GRID);
        if (mirrored) c.scale(-1, 1, GRID / 2, GRID / 2);
    }
    /**
     * Draws the symbol `name` in the middle of `box` for letters of `size`, both in the canvas's own units: its square is
     * SQUARE times as large. `ink` is 0xAARRGGBB. For a name nobody knows a dashed square stands in. Any thread.
     */
    static void draw(Canvas c, String name, RectF box, float size, int weight, int ink, boolean mirrored) {
        if (name.isEmpty() || size <= 0) return;
        Symbol s = symbol(name, weight);
        if (s == null) s = symbol("square.dashed", 400);
        if (s == null) return;
        c.save();
        onto(c, box, size * SQUARE, mirrored && readsAlong(name));
        layers(c, s.flat, new int[] {ink, ink, ink}, new Paint(Paint.ANTI_ALIAS_FLAG));
        c.restore();
    }

    /** The symbol `name` for a bar or a menu, 24 dp; null for one that is not here. */
    static Drawable drawable(String name, int color) { return sized(name, 24 * VeinDraw.density(), color); }
    /** The same, `px` pixels high. */
    static Drawable sized(String name, float px, int color) { return name == null || !has(name) ? null : new Drawn(name, Math.max(1, Math.round(px)), color); }
    private static final class Drawn extends Drawable {
        private final String name;
        private final int side;
        private int ink, shows = 255;
        private android.content.res.ColorStateList inks;
        private ColorFilter by;
        Drawn(String name, int side, int ink) { this.name = name; this.side = side; this.ink = ink; }
        @Override public void draw(Canvas c) {
            Rect r = getBounds();
            float wide = Math.min(r.width(), r.height());
            int layer = by == null ? 0 : c.saveLayer(r.left, r.top, r.right, r.bottom, layered());
            // The shapes leave a sixth of the grid free around them, as Material's icons do of their 24.
            VeinImageSymbol.draw(c, name, new RectF(r), wide / SQUARE, 400, VeinDraw.alpha(ink, shows / 255f), getLayoutDirection() == LAYOUT_DIRECTION_RTL);
            if (by != null) c.restoreToCount(layer);
        }
        private Paint layered() { Paint p = new Paint(); p.setColorFilter(by); return p; }
        @Override public int getIntrinsicWidth() { return side; }
        @Override public int getIntrinsicHeight() { return side; }
        @Override public boolean onLayoutDirectionChanged(int direction) { return readsAlong(name); }
        @Override public void setAlpha(int a) { shows = a; invalidateSelf(); }
        @Override public void setColorFilter(ColorFilter f) { by = f; invalidateSelf(); }
        @Override public void setTint(int color) { inks = null; ink = color; invalidateSelf(); }
        @Override public void setTintList(android.content.res.ColorStateList t) {
            if (t == null) return;
            inks = t; ink = t.getColorForState(getState(), t.getDefaultColor());
            invalidateSelf();
        }
        @Override public boolean isStateful() { return inks != null && inks.isStateful(); }
        @Override protected boolean onStateChange(int[] state) {
            int now = inks == null ? ink : inks.getColorForState(state, inks.getDefaultColor());
            if (now == ink) return false;
            ink = now;
            invalidateSelf();
            return true;
        }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    // ---- The symbol's own colors: what it is about by day and by night, and what that lies on

    private static final HashMap<String, int[]> DYES = new HashMap<>();
    private static void dye(int light, int dark, int under, String... names) { for (String n : names) DYES.put(n, new int[] {light, dark, under}); }
    static {
        int red = 0xFFFF3B30, orange = 0xFFFF9500, yellow = 0xFFFFCC00, green = 0xFF34C759, blue = 0xFF007AFF, sky = 0xFF32ADE6, white = 0xFFFFFFFF, gray = 0xFF8E8E93, indigo = 0xFF5856D6, pale = 0xFFE5E5EA;
        dye(white, white, green, "checkmark.circle.fill", "checkmark.square.fill", "plus.circle.fill", "phone.circle.fill");
        dye(white, white, blue, "checkmark.seal.fill", "questionmark.circle.fill", "info.circle.fill");
        dye(white, white, red, "minus.circle.fill", "xmark.circle.fill", "xmark.octagon.fill", "exclamationmark.octagon.fill", "exclamationmark.circle.fill");
        dye(yellow, yellow, 0, "exclamationmark.triangle.fill", "star.fill", "star.leadinghalf.filled", "bolt.fill", "sun.max.fill", "sun.min.fill");
        dye(orange, yellow, 0, "exclamationmark.triangle", "cloud.sun.fill");
        dye(red, red, 0, "heart.fill", "heart.slash.fill", "trash.fill", "trash", "record.circle", "record.circle.fill", "thermometer", "thermometer.sun", "gift.fill", "battery.25percent");
        dye(orange, orange, 0, "sunrise.fill", "sunset.fill", "flame.fill", "flag.fill");
        dye(indigo, pale, 0, "moon.fill", "moon.stars.fill");
        dye(sky, sky, 0, "drop.fill", "cloud.rain.fill", "cloud.heavyrain.fill", "cloud.snow.fill", "cloud.sun.rain.fill", "snowflake");
        dye(green, green, 0, "leaf.fill", "tree.fill", "phone.fill", "message.fill", "battery.100percent.bolt");
        dye(blue, blue, 0, "folder.fill", "envelope.fill");
        dye(gray, pale, 0, "cloud.fill");
        dye(gray, yellow, 0, "cloud.bolt.fill");
    }

    // ---- The node

    private static final int MONO = 0, HIERARCHICAL = 1, PALETTE = 2, MULTICOLOR = 3;
    private static final int REPLACING = 350, BOUNCING = 750;
    private String name = "", shown = "", before = "";
    private float size, styledSize, value = -1;
    private int weight = 400, styledWeight, scale = 1, render, bounce, bounces;
    private long fg, styledFg;
    private final long[] colors = new long[3];
    private boolean styled, known, pulse, replace, settling, first = true;
    private long bounced, replaced, pulsed;
    /** The color it has while its look is another one, pressed or chosen; 0 for its own. */
    private int looked;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    private VeinImageSymbol(Context c) {
        super(c);
        setWillNotDraw(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        VeinDraw.looks(this);
    }
    static View make(int slot) { return new VeinImageSymbol(Vein.context); }
    /** The name of the symbol `v` shows, for words when a button shows only it (A8); null for another view. */
    static String nameOf(View v) { return v instanceof VeinImageSymbol ? ((VeinImageSymbol) v).name : null; }
    /** OP_TEXT: its name, the size of the letters around it, the weight and the pair of its color. */
    static void set(View v, String name, float size, int weight, int light, int dark) {
        if (!(v instanceof VeinImageSymbol)) return;
        VeinImageSymbol s = (VeinImageSymbol) v;
        s.name = name;
        s.size = size;
        s.weight = weight;
        s.fg = ((long) light << 32) | (dark & 0xffffffffL);
        s.settle();
    }
    /** Another color for as long as a look holds, 0xAARRGGBB; 0 gives it its own back. */
    static void ink(View v, int color) { if (v instanceof VeinImageSymbol && ((VeinImageSymbol) v).looked != color) { ((VeinImageSymbol) v).looked = color; v.invalidate(); } }
    /** Facet 190, `View.symbol`; without bytes it is a plain one again. */
    static void style(View v, byte[] bytes) {
        if (!(v instanceof VeinImageSymbol)) return;
        VeinImageSymbol s = (VeinImageSymbol) v;
        s.styled = bytes != null && bytes.length > 0;
        if (s.styled) {
            java.nio.ByteBuffer b = VeinDraw.wrap(bytes);
            VeinDraw.s(b); // its name, which the text operation gives as well
            s.styledSize = VeinDraw.f(b); s.styledWeight = VeinDraw.u(b); s.styledFg = VeinDraw.pair(b); s.scale = VeinDraw.u(b); s.render = VeinDraw.u(b);
            for (int i = 0; i < 3; i++) s.colors[i] = VeinDraw.pair(b);
            s.value = VeinDraw.f(b); s.pulse = VeinDraw.flag(b); s.bounce = VeinDraw.u(b); s.replace = VeinDraw.flag(b);
        } else { s.styledSize = 0; s.styledWeight = 0; s.styledFg = 0; s.scale = 1; s.render = MONO; s.value = -1; s.pulse = false; s.replace = false; }
        s.settle();
    }
    /** Its name, look and effects take hold together, once all of a batch is in. */
    private void settle() {
        invalidate();
        if (settling) return;
        settling = true;
        Vein.main.post(this::settled);
    }
    private void settled() {
        settling = false;
        boolean still = VeinDraw.still();
        long now = SystemClock.uptimeMillis();
        if (!name.equals(shown)) {
            if (!first && replace && !still && !shown.isEmpty()) { before = shown; replaced = now; }
            shown = name;
        }
        if (styled && bounce != bounces) { bounces = bounce; if (!first && known && !still) bounced = now; }
        known = styled;
        if ((pulse && !still) != (pulsed > 0)) pulsed = pulse && !still ? now : 0;
        first = false;
        invalidate();
    }
    @Override protected void onDraw(Canvas c) {
        long now = SystemClock.uptimeMillis();
        if (now - bounced > BOUNCING) bounced = 0;
        if (now - replaced > REPLACING) replaced = 0;
        float k = 1, shows = 1;
        if (bounced > 0) { float t = (now - bounced) / 1000f; k = 1 + 0.28f * (float) (Math.exp(-5.5 * t) * Math.sin(2 * Math.PI * 1.7 * t)); }
        if (pulsed > 0) shows = 0.675f + 0.325f * (float) Math.cos((now - pulsed) / 2000.0 * 2 * Math.PI);
        // A view out of sight is not drawn, and so does not ask for another frame.
        if (bounced > 0 || replaced > 0 || pulsed > 0) postInvalidateOnAnimation();
        if (replaced > 0) {
            // The old one shrinks away before the new one grows.
            float t = (now - replaced) / (float) REPLACING;
            if (t < 0.4f) { float u = t / 0.4f; one(c, before, 1 - 0.5f * u * u, shows * (1 - u)); return; }
            float u = Math.min((t - 0.4f) / 0.6f, 1), v = 1 - (1 - u) * (1 - u) * (1 - u);
            k *= 0.5f + 0.5f * v;
            shows *= Math.min(u * 2, 1);
        }
        one(c, first ? name : shown, k, shows);
    }
    private void one(Canvas c, String of, float k, float shows) {
        if (of.isEmpty() || shows <= 0) return;
        int heavy = styledWeight > 0 ? styledWeight : weight > 0 ? weight : 400;
        long own = styledFg != 0 ? styledFg : fg;
        int ink = looked != 0 ? looked : own != 0 ? VeinDraw.resolve(own) : VeinDraw.argb(1, 1);
        int[] inks = {ink, ink, ink};
        if (render == HIERARCHICAL) {
            if (colors[0] != 0) inks[0] = VeinDraw.resolve(colors[0]);
            inks[1] = VeinDraw.alpha(inks[0], 0.35f);
            inks[2] = VeinDraw.alpha(inks[0], 0.2f);
        } else if (render == PALETTE) {
            for (int i = 0; i < 3; i++) if (colors[i] != 0) inks[i] = VeinDraw.resolve(colors[i]); else if (i > 0) inks[i] = inks[i - 1];
        } else if (render == MULTICOLOR) {
            int[] dye = DYES.get(of);
            if (dye != null) { inks[0] = VeinDraw.night ? dye[1] : dye[0]; inks[1] = inks[2] = dye[2] != 0 ? dye[2] : inks[0]; }
        }
        for (int i = 0; i < 3; i++) inks[i] = VeinDraw.alpha(inks[i], shows);
        float side = VeinDraw.textSize(styledSize > 0 ? styledSize : size) * SQUARE * (scale == 1 ? 1 : scale == 0 ? 0.8f : 1.28f) * VeinDraw.density();
        c.save();
        onto(c, new RectF(0, 0, getWidth(), getHeight()), Math.round(side), getLayoutDirection() == LAYOUT_DIRECTION_RTL && readsAlong(of));
        if (k != 1) c.scale(k, k, GRID / 2, GRID / 2);
        Path[] levels = value >= 0 ? levels(of, value, heavy) : null;
        if (levels != null) {
            // All of it faintly, except where it is on.
            if (levels[1] != levels[0]) { paint.setColor(VeinDraw.alpha(inks[0], 0.3f)); c.drawPath(levels[0], paint); }
            if (levels[1] != null) { paint.setColor(inks[0]); c.drawPath(levels[1], paint); }
        } else {
            Symbol s = symbol(of, heavy);
            if (s == null) s = symbol("square.dashed", 400);
            // In one color, what lies on something filled would not show on it.
            if (s != null) layers(c, inks[0] == inks[1] ? s.flat : s.layered, inks, paint);
        }
        c.restore();
    }
}
