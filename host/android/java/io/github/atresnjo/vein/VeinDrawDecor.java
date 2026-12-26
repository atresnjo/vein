package io.github.atresnjo.vein;

import android.graphics.Bitmap;
import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.view.View;
import android.view.ViewOutlineProvider;
import java.nio.ByteBuffer;

/**
 * Decoration of a node beyond OP_PAINT (vein/decor.blood): corners, widths and colors of each side and dashes (facet 8),
 * a gradient fill (200) and border (201), shadows as CSS has them (202), a material behind (204), masks (205), a shader
 * fill (207, VeinDrawEffect) and a clip to an inset (612). It draws the node's fill and border itself, below the children
 * as a background and above them as a foreground; the core's boxes hand it their paint (VeinBox.decorate) and their
 * children (VeinBox.dispatchDraw). Colors are kept as the app's pairs and resolved when drawn.
 */
final class VeinDrawDecor {
    /** A view holds its own decoration. */
    private static final int DECOR = 0x7E564E01;

    final View view;
    // OP_PAINT, resolved for the look now: the core sends it again when the look changes.
    private int bg, border, flags;
    private float borderPx, radiusPx;
    private boolean clips;
    // Facet 8, in points.
    private boolean shaped, smooth = true;
    private final float[] corners = new float[4], widths = new float[4]; // tl tr br bl; l t r b
    private final long[] sides = new long[4];                            // t r b l
    private int line;
    private float dash, gap;
    // Facets 200, 201, 205, 202, 204, 612.
    private Ramp fill, edge, maskRamp;
    private int maskKind; // 0 none, 1 gradient, 2 image, 3 drawing
    private String maskImage;
    private byte[] maskOps;
    private Shade[] shades = new Shade[0];
    private int material = -1, tone;
    private float materialBlur;
    private long tint;
    private float[] inset;
    VeinDrawEffect.Shading shading;

    private final Back back = new Back();
    private final Front front = new Front();

    private VeinDrawDecor(View v) {
        view = v;
        VeinDraw.looks(v);
    }
    static VeinDrawDecor of(View v) { return v == null ? null : (VeinDrawDecor) v.getTag(DECOR); }
    static VeinDrawDecor ensure(View v) {
        VeinDrawDecor d = of(v);
        if (d != null) return d;
        d = new VeinDrawDecor(v);
        v.setTag(DECOR, d);
        v.setBackground(d.back);
        v.setForeground(d.front);
        d.outline();
        return d;
    }

    // ---- What the core hands over

    /** VeinBox.decorate and Vein.paint: the node's paint. False when the view has no decoration: the core paints. */
    static boolean paint(View v, int bg, int border, float borderPx, float radiusPx, int flags) {
        VeinDrawDecor d = of(v);
        if (d == null) return false;
        d.bg = bg; d.border = border; d.borderPx = borderPx; d.radiusPx = radiusPx; d.flags = flags;
        if (v.getBackground() != d.back) v.setBackground(d.back);
        if (v.getForeground() != d.front) v.setForeground(d.front);
        v.setElevation(0); // the shadow is drawn (`cast`): elevation would draw the view over the siblings after it
        d.outline();
        d.changed();
        return true;
    }
    /** Vein.paint: the same for a view that is none of the core's, such as a picture; bare ones stay as they are. */
    static void plain(View v, int bg, int border, float borderPx, float radiusPx, int flags) {
        if (of(v) == null && bg == 0 && (border == 0 || borderPx <= 0) && radiusPx <= 0 && (flags & Vein.F_SHADOW) == 0) return;
        ensure(v);
        paint(v, bg, border, borderPx, radiusPx, flags);
    }
    /** VeinMotion.dress: fill and border as they travel or as a look of a state has them, until `paint` comes again. */
    static boolean dress(View v, int bg, int border, float borderPx) {
        VeinDrawDecor d = of(v);
        if (d == null) return false;
        if (d.bg == bg && d.border == border && d.borderPx == borderPx) return true;
        d.bg = bg; d.border = border; d.borderPx = borderPx;
        d.changed();
        return true;
    }
    /** VeinBox.press: the fill while it is pressed, and its own again; false when the core shows it. */
    static boolean press(View v, int fill) {
        VeinDrawDecor d = of(v);
        if (d == null) return false;
        d.bg = fill;
        d.redraw();
        return true;
    }
    /** VeinBox.outline: whether it clips at its edges (facet 206); false when the core decides. */
    static boolean outline(View v, boolean clips) {
        VeinDrawDecor d = of(v);
        if (d == null) return false;
        d.clips = clips;
        d.outline();
        return true;
    }
    /** VeinBox.dispatchDraw: draws the children inside the shape where an outline cannot; false when nothing is to do. */
    static boolean children(VeinBox v, Canvas c) {
        VeinDrawDecor d = of(v);
        if (d == null) return false;
        Path cut = d.childClip();
        if (cut == null) return false;
        c.save();
        c.clipPath(cut);
        v.drawChildren(c);
        c.restore();
        return true;
    }
    /** Outer shadows lie outside the view: drawn into a layer of its size at alpha below 1, they would be cut. */
    static boolean shadowed(View v) { VeinDrawDecor d = of(v); return d != null && d.hasOuter(); }

    // ---- Facets: an empty one takes the decoration away

    static void facet(View v, int id, byte[] bytes) {
        if (v == null) return;
        boolean gone = bytes == null || bytes.length == 0;
        VeinDrawDecor d = gone ? of(v) : ensure(v);
        if (d == null) return;
        ByteBuffer b = VeinDraw.wrap(bytes);
        switch (id) {
            case 8: d.box(gone ? null : b); break;
            case 200: d.fill = gone ? null : Ramp.read(b); break;
            case 201: d.edge = gone ? null : Ramp.read(b); break;
            case 202: d.shadows(gone ? null : b); break;
            case 204: d.backdrop(gone ? null : b); break;
            case 205: d.mask(gone ? null : b); break;
            case 612: d.inset(gone ? null : b); break;
            default: return;
        }
        d.outline();
        d.changed();
    }
    private void box(ByteBuffer b) {
        java.util.Arrays.fill(corners, 0); java.util.Arrays.fill(widths, 0); java.util.Arrays.fill(sides, 0);
        smooth = true; line = 0; dash = 0; gap = 0;
        if (b != null) {
            for (int i = 0; i < 4; i++) corners[i] = VeinDraw.f(b);
            smooth = VeinDraw.flag(b);
            for (int i = 0; i < 4; i++) widths[i] = Math.max(0, VeinDraw.f(b));
            for (int i = 0; i < 4; i++) sides[i] = VeinDraw.pair(b);
            line = Math.min(2, VeinDraw.u(b));
            dash = VeinDraw.f(b); gap = VeinDraw.f(b);
        }
        shaped = corners[0] > 0 || corners[1] > 0 || corners[2] > 0 || corners[3] > 0;
    }
    private void shadows(ByteBuffer b) {
        int n = b == null ? 0 : Math.min(16, VeinDraw.u(b));
        Shade[] s = new Shade[n];
        for (int i = 0; i < n; i++) {
            Shade one = new Shade();
            one.x = VeinDraw.f(b); one.y = VeinDraw.f(b); one.blur = Math.max(0, VeinDraw.f(b)); one.spread = VeinDraw.f(b);
            one.color = VeinDraw.pair(b); one.inset = VeinDraw.flag(b);
            s[i] = one;
        }
        shades = s;
        if (n > 0) view.setElevation(0); // its own take the place of the plain one
        // Shadows that lie outside need a view that does not cut what it draws at its bounds.
        if (hasOuter()) view.setClipToOutline(false);
    }
    private void backdrop(ByteBuffer b) {
        if (b == null) { material = -1; return; }
        material = VeinDraw.u(b); materialBlur = VeinDraw.f(b); tone = VeinDraw.u(b);
        int flags = VeinDraw.u(b), glass = VeinDraw.u(b);
        tint = VeinDraw.pair(b);
        VeinDraw.notYet("blurring what is behind a node (backdrop): a translucent material stands in");
        if ((flags & 1) != 0) VeinDraw.notYet("a backdrop behind the window");
    }
    private void mask(ByteBuffer b) {
        maskKind = 0; maskRamp = null; maskImage = null; maskOps = null;
        if (b != null) {
            int kind = VeinDraw.u(b);
            if (kind == 0) { maskRamp = Ramp.read(b); maskKind = 1; }
            else if (kind == 1) { maskImage = VeinDraw.s(b); maskKind = 2; }
            else { maskOps = new byte[b.remaining()]; b.get(maskOps); maskKind = 3; }
        }
        // What a mask leaves out it leaves out of the node alone: it draws in a layer of its own.
        VeinDrawEffect.layer(view);
    }
    boolean masks() { return maskKind != 0; }
    private void inset(ByteBuffer b) {
        if (b == null) { inset = null; return; }
        inset = new float[9];
        for (int i = 0; i < 9; i++) inset[i] = VeinDraw.f(b);
        VeinDraw.notYet("presses outside a clip to an inset (clip_to), and its changes travelling");
    }

    void relook() { changed(); }
    /** The fill alone is drawn again. */
    void redraw() { back.invalidateSelf(); }
    void changed() { back.invalidateSelf(); front.invalidateSelf(); view.invalidate(); }

    // ---- Shapes, in pixels

    private float d() { return VeinDraw.density(); }
    private RectF bounds() { return new RectF(0, 0, view.getWidth(), view.getHeight()); }
    private float[] radii(float w, float h) {
        float[] c;
        if (shaped) { float k = d(); c = new float[] {corners[0] * k, corners[1] * k, corners[2] * k, corners[3] * k}; }
        else c = new float[] {radiusPx, radiusPx, radiusPx, radiusPx};
        return VeinDraw.fit(c, w, h);
    }
    private float[] widthsPx() {
        boolean wide = widths[0] > 0 || widths[1] > 0 || widths[2] > 0 || widths[3] > 0;
        if (!wide) return new float[] {borderPx, borderPx, borderPx, borderPx};
        float k = d();
        return new float[] {widths[0] * k, widths[1] * k, widths[2] * k, widths[3] * k};
    }
    private boolean even(float[] c) { return c[0] == c[1] && c[1] == c[2] && c[2] == c[3]; }
    private Path shape() { RectF r = bounds(); return VeinDraw.rounded(r, radii(r.width(), r.height())); }
    private boolean hasOuter() { for (Shade s : cast()) if (!s.inset) return true; return false; }
    /** The shadows it draws: its own, or for `shadow` of the style the plain one, as iOS draws it. */
    private Shade[] cast() { return shades.length == 0 && (flags & Vein.F_SHADOW) != 0 ? PLAIN : shades; }
    private Path insetShape() {
        if (inset == null) return null;
        RectF b = bounds();
        float k = d();
        float x0 = inset[0] * k + inset[4] * b.width(), y0 = inset[1] * k + inset[5] * b.height();
        float x1 = Math.max(x0, b.width() - inset[2] * k - inset[6] * b.width()), y1 = Math.max(y0, b.height() - inset[3] * k - inset[7] * b.height());
        float r = Math.max(0, Math.min(inset[8] * k, Math.min(x1 - x0, y1 - y0) / 2));
        Path p = new Path();
        p.addRoundRect(new RectF(x0, y0, x1, y1), r, r, Path.Direction.CW);
        return p;
    }
    /** What the children are cut to by a path: corners of their own or an inset; null when the outline does it, or nothing. */
    private Path childClip() {
        Path in = insetShape();
        RectF r = bounds();
        float[] c = radii(r.width(), r.height());
        boolean round = c[0] > 0 || c[1] > 0 || c[2] > 0 || c[3] > 0;
        boolean cuts = clips || (round && (flags & Vein.F_SHADOW) == 0 && shades.length == 0) || (round && clips);
        Path out = null;
        if (cuts && (!even(c) || hasOuter())) out = VeinDraw.rounded(r, c);
        if (in != null) { if (out == null) out = in; else out.op(in, Path.Op.INTERSECT); }
        return out;
    }
    /** The outline: a rounded rectangle the system cuts at when the corners are even and nothing lies outside. */
    private void outline() {
        RectF r = bounds();
        float[] c = radii(Math.max(1, r.width()), Math.max(1, r.height()));
        final boolean evenCorners = even(c);
        final float radius = c[0];
        boolean round = radius > 0 || !evenCorners;
        boolean cuts = (clips || (round && (flags & Vein.F_SHADOW) == 0 && shades.length == 0)) && evenCorners && !hasOuter() && inset == null;
        view.setOutlineProvider(new ViewOutlineProvider() {
            @Override public void getOutline(View v, Outline o) {
                float[] k = radii(v.getWidth(), v.getHeight());
                o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), k[0]);
            }
        });
        view.setClipToOutline(cuts);
    }

    // ---- Below the children

    private final class Back extends Drawable {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        @Override public void draw(Canvas c) {
            RectF r = bounds();
            if (r.width() <= 0 || r.height() <= 0) return;
            float[] k = radii(r.width(), r.height());
            Path shape = VeinDraw.rounded(r, k);
            Shade[] cast = cast();
            for (int i = cast.length - 1; i >= 0; i--) if (!cast[i].inset) outer(c, r, k, shape, cast[i]);
            c.save();
            Path in = insetShape();
            if (in != null) c.clipPath(in);
            if (material >= 0) {
                p.reset(); p.setAntiAlias(true);
                p.setColor(materialColor());
                c.drawPath(shape, p);
                int t = VeinDraw.resolve(tint);
                if (t != 0) { p.setColor(VeinDraw.alpha(t, 0.25f)); c.drawPath(shape, p); }
            }
            if (bg != 0) {
                p.reset(); p.setAntiAlias(true); p.setColor(bg);
                if (even(k) && k[0] <= 0) c.drawRect(r, p); else c.drawPath(shape, p);
            }
            if (fill != null) { p.reset(); p.setAntiAlias(true); p.setShader(fill.shader(r)); c.drawPath(shape, p); }
            if (shading != null) { c.save(); c.clipPath(shape); shading.draw(c, view); c.restore(); }
            for (int i = shades.length - 1; i >= 0; i--) if (shades[i].inset) inner(c, r, k, shape, shades[i]);
            c.restore();
        }
        @Override public void setAlpha(int a) {}
        @Override public void setColorFilter(ColorFilter f) {}
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }
    private int materialColor() {
        boolean dark = tone == 2 || (tone == 0 && VeinDraw.night);
        float[] light = {0.35f, 0.5f, 0.65f, 0.8f, 0.75f};
        float a = material < light.length ? light[material] : 0.72f;
        a = a * Math.min(1f, Math.max(0.3f, materialBlur / 30f));
        return VeinDraw.alpha(dark ? 0xFF1C1C1E : 0xFFF9F9F9, a);
    }
    /** A shadow's blur, CSS's length, as Android's radius of a blur mask: CSS blurs by a deviation of half of it. */
    private static float blurRadius(float cssPx) { float sigma = cssPx / 2; return Math.max(0.01f, (sigma - 0.5f) / 0.57735f); }
    private void outer(Canvas c, RectF r, float[] k, Path shape, Shade s) {
        float px = d();
        RectF at = new RectF(r.left - s.spread * px, r.top - s.spread * px, r.right + s.spread * px, r.bottom + s.spread * px);
        at.offset(s.x * px, s.y * px);
        float[] grown = new float[4];
        for (int i = 0; i < 4; i++) grown[i] = k[i] > 0 ? Math.max(0, k[i] + s.spread * px) : 0;
        Path p = VeinDraw.rounded(at, grown);
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setColor(VeinDraw.resolve(s.color));
        if (s.blur > 0) paint.setMaskFilter(new BlurMaskFilter(blurRadius(s.blur * px), BlurMaskFilter.Blur.NORMAL));
        c.save();
        c.clipOutPath(shape); // as in CSS, only outside the node
        c.drawPath(p, paint);
        c.restore();
    }
    private void inner(Canvas c, RectF r, float[] k, Path shape, Shade s) {
        float px = d();
        float far = (s.blur + Math.abs(s.x) + Math.abs(s.y) + 50) * px;
        RectF hole = new RectF(r.left + s.spread * px, r.top + s.spread * px, r.right - s.spread * px, r.bottom - s.spread * px);
        hole.offset(s.x * px, s.y * px);
        float[] shrunk = new float[4];
        for (int i = 0; i < 4; i++) shrunk[i] = k[i] > 0 ? Math.max(0, k[i] - s.spread * px) : 0;
        Path p = new Path();
        p.addRect(r.left - far, r.top - far, r.right + far, r.bottom + far, Path.Direction.CW);
        p.addPath(VeinDraw.rounded(hole, shrunk));
        p.setFillType(Path.FillType.EVEN_ODD);
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setColor(VeinDraw.resolve(s.color));
        if (s.blur > 0) paint.setMaskFilter(new BlurMaskFilter(blurRadius(s.blur * px), BlurMaskFilter.Blur.NORMAL));
        c.save();
        c.clipPath(shape);
        c.drawPath(p, paint);
        c.restore();
    }

    // ---- Above the children: the border, and the mask over all of it

    private final class Front extends Drawable {
        @Override public void draw(Canvas c) {
            RectF r = bounds();
            if (r.width() <= 0 || r.height() <= 0) return;
            float[] k = radii(r.width(), r.height());
            c.save();
            Path in = insetShape();
            if (in != null) c.clipPath(in);
            borderOn(c, r, k);
            c.restore();
            if (maskKind != 0) masked(c, r);
        }
        @Override public void setAlpha(int a) {}
        @Override public void setColorFilter(ColorFilter f) {}
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }
    private int sideColor(int i) { int own = VeinDraw.resolve(sides[i]); return sides[i] != 0 ? own : border; }
    private void borderOn(Canvas c, RectF r, float[] k) {
        float[] w = widthsPx(); // l t r b
        if (w[0] <= 0 && w[1] <= 0 && w[2] <= 0 && w[3] <= 0) return;
        Path outer = VeinDraw.rounded(r, k);
        RectF inside = new RectF(r.left + w[0], r.top + w[1], r.right - w[2], r.bottom - w[3]);
        Path ring = new Path(outer);
        if (inside.width() > 0 && inside.height() > 0) {
            float[] ik = {Math.max(0, k[0] - Math.max(w[0], w[1])), Math.max(0, k[1] - Math.max(w[2], w[1])), Math.max(0, k[2] - Math.max(w[2], w[3])), Math.max(0, k[3] - Math.max(w[0], w[3]))};
            ring.addPath(VeinDraw.rounded(inside, ik));
        }
        ring.setFillType(Path.FillType.EVEN_ODD);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        if (edge != null) { p.setShader(edge.shader(r)); c.drawPath(ring, p); return; }
        if (line != 0) {
            float width = Math.max(w[0], Math.max(w[1], Math.max(w[2], w[3])));
            float half = width / 2;
            RectF mid = new RectF(r.left + half, r.top + half, r.right - half, r.bottom - half);
            float[] mk = new float[4];
            for (int i = 0; i < 4; i++) mk[i] = Math.max(0, k[i] - half);
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(width);
            p.setColor(sideColor(0));
            float dd = d();
            if (line == 2) { p.setStrokeCap(Paint.Cap.ROUND); p.setPathEffect(new DashPathEffect(new float[] {0.01f, (gap > 0 ? gap * dd : width) + width}, 0)); }
            else { float on = dash > 0 ? dash * dd : width * 3, off = gap > 0 ? gap * dd : on; p.setPathEffect(new DashPathEffect(new float[] {on, off}, 0)); }
            c.drawPath(VeinDraw.rounded(mid, mk), p);
            return;
        }
        int first = sideColor(0);
        boolean one = sideColor(1) == first && sideColor(2) == first && sideColor(3) == first;
        if (one) { if (first != 0) { p.setColor(first); c.drawPath(ring, p); } return; }
        // A color for each side: the ring cut along the lines from the corners to the middle.
        float cx = r.centerX(), cy = r.centerY();
        float[][] wedges = {
            {r.left, r.top, r.right, r.top, cx, cy},        // top
            {r.right, r.top, r.right, r.bottom, cx, cy},    // right
            {r.right, r.bottom, r.left, r.bottom, cx, cy},  // bottom
            {r.left, r.bottom, r.left, r.top, cx, cy},      // left
        };
        int[] widthOf = {1, 2, 3, 0};
        for (int i = 0; i < 4; i++) {
            if (w[widthOf[i]] <= 0) continue;
            int color = sideColor(i);
            if (color == 0) continue;
            float[] q = wedges[i];
            Path wedge = new Path();
            float far = Math.max(r.width(), r.height());
            float ax = q[0] + (q[0] - cx) / Math.max(1, Math.abs(q[0] - cx)) * far, ay = q[1] + (q[1] - cy) / Math.max(1, Math.abs(q[1] - cy)) * far;
            float bx = q[2] + (q[2] - cx) / Math.max(1, Math.abs(q[2] - cx)) * far, by = q[3] + (q[3] - cy) / Math.max(1, Math.abs(q[3] - cy)) * far;
            wedge.moveTo(cx, cy); wedge.lineTo(ax, ay); wedge.lineTo(bx, by); wedge.close();
            c.save();
            c.clipPath(wedge);
            p.setColor(color);
            c.drawPath(ring, p);
            c.restore();
        }
    }
    private void masked(Canvas c, RectF r) {
        Paint in = new Paint();
        in.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.DST_IN));
        int at = c.saveLayer(r, in);
        if (maskKind == 1 && maskRamp != null) {
            Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            p.setShader(maskRamp.shader(r));
            c.drawRect(r, p);
        } else if (maskKind == 2 && maskImage != null) {
            Bitmap bm = VeinImage.named(maskImage);
            if (bm != null) c.drawBitmap(bm, null, r, new Paint(Paint.FILTER_BITMAP_FLAG));
        } else if (maskKind == 3 && maskOps != null) {
            float k = d();
            c.scale(k, k);
            VeinDraw.paint(c, VeinDraw.wrap(maskOps), VeinDraw.night, k);
        }
        c.restoreToCount(at);
    }

    // ---- Gradients as vein/decor.blood has them: across at an angle, out from a point, around a point

    static final class Ramp {
        int kind;
        float a, b, c;
        long[] colors;
        float[] at;
        static Ramp read(ByteBuffer in) {
            Ramp g = new Ramp();
            g.kind = VeinDraw.u(in); g.a = VeinDraw.f(in); g.b = VeinDraw.f(in); g.c = VeinDraw.f(in);
            int n = Math.min(16, VeinDraw.u(in));
            if (n <= 0) return null;
            g.colors = new long[Math.max(2, n)];
            g.at = new float[Math.max(2, n)];
            for (int i = 0; i < n; i++) { g.colors[i] = VeinDraw.pair(in); g.at[i] = Math.max(0, Math.min(1, VeinDraw.f(in))); }
            if (n == 1) { g.colors[1] = g.colors[0]; g.at[1] = 1; }
            for (int i = 1; i < g.at.length; i++) if (g.at[i] < g.at[i - 1]) g.at[i] = g.at[i - 1];
            return g;
        }
        int[] inks() { int[] out = new int[colors.length]; for (int i = 0; i < out.length; i++) out[i] = VeinDraw.resolve(colors[i]); return out; }
        /** Its shader over a box of pixels. */
        Shader shader(RectF r) {
            float w = r.width(), h = r.height();
            if (kind == 0) {
                double turn = Math.toRadians(a);
                float dx = (float) Math.sin(turn), dy = (float) -Math.cos(turn);
                float half = (Math.abs(w * dx) + Math.abs(h * dy)) / 2;
                float cx = r.centerX(), cy = r.centerY();
                return new LinearGradient(cx - dx * half, cy - dy * half, cx + dx * half, cy + dy * half, inks(), at, Shader.TileMode.CLAMP);
            }
            float cx = r.left + a * w, cy = r.top + b * h;
            if (kind == 1) {
                float radius = c * VeinDraw.density();
                if (radius <= 0) radius = Math.max(Math.max(dist(cx, cy, r.left, r.top), dist(cx, cy, r.right, r.top)), Math.max(dist(cx, cy, r.left, r.bottom), dist(cx, cy, r.right, r.bottom)));
                return new RadialGradient(cx, cy, Math.max(0.01f, radius), inks(), at, Shader.TileMode.CLAMP);
            }
            SweepGradient s = new SweepGradient(cx, cy, inks(), at);
            Matrix m = new Matrix();
            m.setRotate(c - 90, cx, cy); // from up, clockwise
            s.setLocalMatrix(m);
            return s;
        }
        private static float dist(float x0, float y0, float x1, float y1) { return (float) Math.hypot(x1 - x0, y1 - y0); }
    }
    private static final class Shade { float x, y, blur, spread; long color; boolean inset; }
    private static final Shade[] PLAIN = plain();
    private static Shade[] plain() {
        Shade s = new Shade();
        s.y = 4; s.blur = 12; s.color = (0x1F000000L << 32) | 0x1F000000L; // black at 12 %, light and dark
        return new Shade[] {s};
    }
}
