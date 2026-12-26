package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.View;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;

/**
 * The marks of a chart (plot/pen.blood), the component `plot`. A chart sends all its marks each time one changes; this
 * view knows them again by their keys and moves them from where they are drawn: marks that glide from their old numbers
 * to the new ones, marks on a scale along with it, new ones in and old ones out. It draws frame after frame only while
 * something moves. It also measures the labels of the axes, for the chart to leave them their room.
 */
final class VeinDrawPlot extends View {
    private static final int MAP_X = 1, MAP_Y = 2, MAP_Z = 4, GLIDE = 8, UNCOVER = 16, CLIP = 32, TICKS = 64, STILL = 128;
    private static final int AT_LEFT = 256, AT_RIGHT = 512, AT_TOP = 1024, AT_BOTTOM = 2048;
    private static final int P_BEGIN = 16, P_MOVE = 17, P_LINE = 18, P_CUBIC = 20, P_ARC = 21, P_CLOSE = 22, P_ELLIPSE = 25;
    private static final int P_FILL = 201, P_FADE = 202, P_STROKE = 203, P_BOX = 204, P_SLICE = 205, P_TEXT = 206, P_STOPS = 207, P_HATCH = 208, P_STROKE_FADE = 209;
    private static final int STOPS = 6, ON_LABELS = 6000;

    /** kind: 0 at one speed, 1 a curve through a b c d, 2 a spring of the duration a and the bounce b. */
    static final class Move {
        final int kind; final float a, b, c, d, secs, delay;
        Move(ByteBuffer r) { kind = VeinDraw.u(r); a = VeinDraw.f(r); b = VeinDraw.f(r); c = VeinDraw.f(r); d = VeinDraw.f(r); secs = VeinDraw.f(r); delay = VeinDraw.f(r); }
        /** How far it is at `part` of the time it takes. */
        double far(double part) { return kind == 2 ? spring(part * lasts(), this) : kind == 1 ? bezier(part, this) : part; }
        double lasts() { return kind == 2 ? Math.max(a, 0.01) * 1.6 / Math.max(1 - b, 0.2) : secs; }
    }
    /** on: 1 for numbers, 2 for places in order. */
    private static final class Scale {
        int on; double lo, hi; float a, b;
        Scale() {}
        Scale(ByteBuffer r) { on = VeinDraw.u(r); lo = Double.longBitsToDouble(whole(r)); hi = Double.longBitsToDouble(whole(r)); a = VeinDraw.f(r); b = VeinDraw.f(r); }
        boolean same(Scale s) { return on == s.on && lo == s.lo && hi == s.hi && a == s.a && b == s.b; }
    }
    private static long whole(ByteBuffer r) { return r.remaining() >= 8 ? r.getLong() : 0; }
    /** drawn = k * x + t */
    private static final class Line {
        final double k, t;
        Line(double k, double t) { this.k = k; this.t = t; }
        boolean same() { return k == 1 && t == 0; }
        float on(float n) { return (float) (k * n + t); }
    }
    private static final Line SAME = new Line(1, 0);
    /** Something on its way: how, since when, and the part of the time it takes, for marks that start one after another. */
    static final class Way {
        final Move how; final double since; final float start, run;
        Way(Move how, double since, float start, float run) { this.how = how; this.since = since; this.start = start; this.run = run; }
    }
    private static final class Item {
        long key; int flags;
        byte[] in, ops;     // how it comes in, how it looks
        Way come, go;       // it is fading in or being uncovered; its look is changing
        byte[] from;        // the look it changes from, unless it `grows` out of `in`
        boolean grows, appears;
        Item copy() { Item i = new Item(); i.key = key; i.flags = flags; i.in = in; i.ops = ops; i.come = come; i.go = go; i.from = from; i.grows = grows; i.appears = appears; return i; }
    }

    // ---- Time

    static double now() { return System.nanoTime() / 1e9; }
    private static double bezier(double x, Move m) {
        double lo = 0, hi = 1, t = x;
        for (int i = 0; i < 24; i++) {
            double u = 1 - t, at = 3 * u * u * t * m.a + 3 * u * t * t * m.c + t * t * t;
            if (Math.abs(at - x) < 0.00001) break;
            if (at < x) lo = t; else hi = t;
            t = (lo + hi) / 2;
        }
        double u = 1 - t;
        return 3 * u * u * t * m.b + 3 * u * t * t * m.d + t * t * t;
    }
    /** How far a spring of a duration and a bounce has come after `s` seconds. */
    private static double spring(double s, Move m) {
        double w = 2 * Math.PI / Math.max(m.a, 0.01), z = Math.max(1 - m.b, 0.05);
        if (z >= 1) return 1 - Math.exp(-w * s) * (1 + w * s);
        double d = w * Math.sqrt(1 - z * z);
        return 1 - Math.exp(-z * w * s) * (Math.cos(d * s) + z * w / d * Math.sin(d * s));
    }
    /** How far along it is, 1 once it is there. */
    static float progress(Way w, double now) {
        if (w == null) return 1;
        double all = w.how.lasts(), s = now - w.since - w.how.delay;
        if (all <= 0) return 1;
        double part = (s / all - w.start) / Math.max(w.run, 0.01);
        return part <= 0 ? 0 : part >= 1 ? 1 : (float) w.how.far(part);
    }
    static boolean over(Way w, double now) { return w == null || now - w.since - w.how.delay >= w.how.lasts() * (w.start + w.run); }

    // ---- Operations

    /** The fields of an operation: x y w h are places and sizes on the scales, f other numbers, c a color, u a whole
     *  number, s words. Null for no operation of these. */
    private static String fields(int op) {
        switch (op) {
            case P_BEGIN: case P_CLOSE: return "";
            case P_MOVE: case P_LINE: return "xy";
            case P_CUBIC: return "xyxyxy";
            case P_ARC: return "xyfffu";
            case P_ELLIPSE: return "xyff";
            case P_FILL: return "cf";
            case P_FADE: return "cfcfxyxy";
            case P_STROKE: return "cffuff";
            case P_BOX: return "xywhffff";
            case P_SLICE: return "xyffffff";
            case P_TEXT: return "cfxyffffffffufuucffffs";
            case P_STOPS: return "ufxyxyfcffcffcffcffcffcf"; // the way, its angle, two points, and STOPS times where, color, alpha
            case P_HATCH: return "cffff";                    // alpha, from line to line, width, angle
            case P_STROKE_FADE: return "cfcffffffuff";       // two colors and alphas, the way across the plot, width, round, dash, gap
            default: return null;
        }
    }
    private static int lerp(int a, int b, float t) {
        int out = 0;
        for (int s = 0; s < 32; s += 8) { float x = a >>> s & 255, y = b >>> s & 255; out |= (int) (Math.max(0, Math.min(255, x + (y - x) * t)) + 0.5f) << s; }
        return out;
    }
    /** The system's, or mixed with one: what `lerp` can not work with. */
    private static boolean named(int light, int dark) { return light >>> 24 == 0 && dark >>> 24 == 0; }
    /** The look `t` of the way from `a` to `b`; `b` when they are not of the same shape. */
    private static byte[] blend(byte[] a, byte[] b, float t) {
        ByteBuffer p = VeinDraw.wrap(a), q = VeinDraw.wrap(b), to = ByteBuffer.allocate(b.length + 8).order(ByteOrder.LITTLE_ENDIAN);
        while (q.remaining() >= 4) {
            int op = q.getInt();
            String spec = fields(op);
            if (p.remaining() < 4 || p.getInt() != op || spec == null) return b;
            to.putInt(op);
            for (int i = 0; i < spec.length(); i++) {
                char f = spec.charAt(i);
                if (f == 's') {
                    VeinDraw.bytes(p);
                    int at = q.position();
                    VeinDraw.bytes(q);
                    to.put(b, at, q.position() - at);
                    continue;
                }
                if (p.remaining() < 4 || q.remaining() < 4 || to.remaining() < 12) return b;
                if (f == 'c') {
                    int l0 = VeinDraw.u(p), d0 = VeinDraw.u(p), l1 = VeinDraw.u(q), d1 = VeinDraw.u(q);
                    if (l0 != l1 || d0 != d1) {
                        if (named(l0, d0)) l0 = d0 = VeinDraw.argb(l0, d0);
                        if (named(l1, d1)) l1 = d1 = VeinDraw.argb(l1, d1);
                        l1 = lerp(l0, l1, t);
                        d1 = lerp(d0, d1, t);
                        if (named(l1, d1)) l1 = d1 = 0; // clear, and not the number of a color
                    }
                    to.putInt(l1).putInt(d1);
                } else if (f == 'u') { p.getInt(); to.putInt(q.getInt()); }
                else { float x = p.getFloat(), y = q.getFloat(); to.putFloat(x + (y - x) * t); }
            }
        }
        return p.remaining() >= 4 ? b : Arrays.copyOf(to.array(), to.position());
    }
    /** A look with its places moved: those that `x` and `y` would draw where these are. */
    private static byte[] moved(byte[] a, Line x, Line y) {
        if (a == null || x.same() && y.same()) return a;
        byte[] out = a.clone();
        ByteBuffer r = VeinDraw.wrap(out);
        while (r.remaining() >= 4) {
            String spec = fields(r.getInt());
            if (spec == null) break;
            for (int i = 0; i < spec.length() && r.remaining() >= 4; i++) {
                int at = r.position();
                switch (spec.charAt(i)) {
                    case 'x': r.putFloat((float) ((r.getFloat(at) - x.t) / x.k)); break;
                    case 'y': r.putFloat((float) ((r.getFloat(at) - y.t) / y.k)); break;
                    case 'w': r.putFloat((float) (r.getFloat(at) / x.k)); break;
                    case 'h': r.putFloat((float) (r.getFloat(at) / y.k)); break;
                    case 'c': r.position(Math.min(r.limit(), at + 8)); break;
                    case 's': VeinDraw.bytes(r); break;
                    default: r.position(at + 4);
                }
            }
        }
        return out;
    }

    // ---- Shapes

    private static void box(Path p, float x, float y, float w, float h, float a, float b, float c, float d) {
        RectF r = new RectF(Math.min(x, x + w), Math.min(y, y + h), Math.max(x, x + w), Math.max(y, y + h));
        float most = Math.min(r.width(), r.height()) / 2;
        a = Math.max(0, Math.min(a, most)); b = Math.max(0, Math.min(b, most)); c = Math.max(0, Math.min(c, most)); d = Math.max(0, Math.min(d, most));
        if (a + b + c + d <= 0) p.addRect(r, Path.Direction.CW); else p.addRoundRect(r, new float[] {a, a, b, b, c, c, d, d}, Path.Direction.CW);
    }
    private static void arc(Path p, double x, double y, double r, double from, double to, boolean back) { VeinDraw.arc(p, (float) x, (float) y, (float) r, (float) from, (float) to, back, !p.isEmpty()); }
    /** An arc around a point `far` out at `at` from the middle; angles are from 12 o'clock, clockwise. */
    private static void corner(Path p, double cx, double cy, double far, double at, double r, double from, double sweep) {
        double x = cx + Math.sin(at) * far, y = cy - Math.cos(at) * far;
        if (r > 0) arc(p, x, y, r, from - Math.PI / 2, from + sweep - Math.PI / 2, sweep < 0);
        else if (p.isEmpty()) p.moveTo((float) x, (float) y); else p.lineTo((float) x, (float) y);
    }
    /** A slice as d3's `arc` has it: gaps as wide at the hole as at the rim, and corners that fit. */
    private static void slice(Path p, float[] f) {
        double cx = f[0], cy = f[1], quarter = Math.PI / 2, r0 = Math.max(0, Math.min(f[2], f[3])), r1 = Math.max(f[2], f[3]), lo = Math.min(f[4], f[5]), hi = Math.max(f[4], f[5]);
        double span = hi - lo;
        if (r1 <= 0.001 || span < 0.0001) return;
        if (span >= 2 * Math.PI - 0.0001) {
            p.addCircle(f[0], f[1], (float) r1, Path.Direction.CW);
            if (r0 > 0) p.addCircle(f[0], f[1], (float) r0, Path.Direction.CCW);
            return;
        }
        double half = Math.sin(span / 2), h = r1 * Math.sin(Math.max(0, Math.min(Math.PI, f[6])) / 2);
        boolean narrow = span < Math.PI;
        if (narrow && r1 * half <= h) return;
        double rc = Math.max(0, Math.min(f[7], Math.min((r1 - r0) / 2, (r1 - h) / 2)));
        double rc1 = narrow ? Math.max(0, Math.min(rc, (r1 * half - h) / (1 + half))) : rc, d1 = r1 - rc1;
        double oa = d1 > 0 ? Math.min(Math.asin(Math.min(1, (h + rc1) / d1)), span / 2) : 0, r = r0, ia = 0, rc0 = 0;
        if (h > 0) {
            double meet = narrow ? h / half : 0;
            if (meet >= r1) { r = r1; ia = span / 2; } else if (narrow && meet > r0) { r = meet; ia = span / 2; } else { r = Math.max(r0, h); ia = Math.asin(Math.min(1, h / r)); }
        }
        double d0 = r;
        if (rc > 0 && r0 > h && r == r0) {
            rc0 = narrow && half < 1 ? Math.max(0, Math.min(rc, (r0 * half - h) / (1 - half))) : rc;
            d0 = r0 + rc0;
            ia = Math.min(Math.asin(Math.min(1, (h + rc0) / d0)), span / 2);
        }
        Path one = new Path();
        corner(one, cx, cy, d1, lo + oa, rc1, lo - quarter, quarter + oa);
        if (span > 2 * oa) arc(one, cx, cy, r1, lo + oa - quarter, hi - oa - quarter, false);
        corner(one, cx, cy, d1, hi - oa, rc1, hi - oa, quarter + oa);
        corner(one, cx, cy, d0, hi - ia, rc0, hi + quarter, quarter - ia);
        if (d0 - rc0 > 0 && span > 2 * ia) arc(one, cx, cy, d0 - rc0, hi - ia - quarter, lo + ia - quarter, true);
        corner(one, cx, cy, d0, lo + ia, rc0, lo + ia + Math.PI, quarter - ia);
        one.close();
        p.addPath(one);
    }

    // ---- Drawing

    /** How marks are drawn now, in points. */
    private static final class Pose { Line x = SAME, y = SAME; int flags; RectF plot = new RectF(); float alpha = 1; boolean measures; }

    /** Draws words, or for a pose that measures answers where they would be. Null when they do not show. */
    private static RectF words(Canvas c, ByteBuffer r, Pose pose, boolean hidden) {
        int color = VeinDraw.c(r);
        float alpha = VeinDraw.f(r) * pose.alpha, x = pose.x.on(VeinDraw.f(r)), y = pose.y.on(VeinDraw.f(r));
        float ax = VeinDraw.f(r), ay = VeinDraw.f(r), xLow = VeinDraw.f(r), xHigh = VeinDraw.f(r), yLow = VeinDraw.f(r), yHigh = VeinDraw.f(r), maxW = VeinDraw.f(r), maxH = VeinDraw.f(r);
        boolean fits = VeinDraw.flag(r);
        float size = VeinDraw.f(r);
        int weight = VeinDraw.u(r);
        boolean mono = VeinDraw.flag(r);
        int back = VeinDraw.c(r);
        float backAlpha = VeinDraw.f(r) * pose.alpha, radius = VeinDraw.f(r), padX = VeinDraw.f(r), padY = VeinDraw.f(r);
        String s = VeinDraw.s(r);
        if (hidden || s.isEmpty() || alpha <= 0.003f && !pose.measures) return null;
        TextPaint p = VeinDraw.font(size, weight, mono);
        Paint.FontMetrics m = p.getFontMetrics();
        float w = p.measureText(s), tall = m.descent - m.ascent;
        if (maxH > 0 && tall > maxH + 0.5f || fits && maxW > 0 && w > maxW + 0.5f) return null;
        CharSequence line = s;
        if (maxW > 0 && w > maxW) {
            line = TextUtils.ellipsize(s, p, maxW, TextUtils.TruncateAt.END);
            if (line.length() == 0) return null;
            w = p.measureText(line, 0, line.length());
        }
        float wide = w + 2 * padX, high = tall + 2 * padY, left = x - ax * wide, top = y - ay * high;
        if (xHigh > xLow) left = Math.max(xLow, Math.min(left, xHigh - wide));
        if (yHigh > yLow) top = Math.max(yLow, Math.min(top, yHigh - high));
        RectF place = new RectF(left, top, left + wide, top + high);
        if (pose.measures) return place;
        if (backAlpha > 0) {
            Paint b = new Paint(Paint.ANTI_ALIAS_FLAG);
            b.setColor(VeinDraw.alpha(back, backAlpha));
            float most = Math.max(0, Math.min(radius, Math.min(wide, high) / 2));
            c.drawRoundRect(place, most, most, b);
        }
        p.setColor(VeinDraw.alpha(color, alpha));
        c.drawText(line, 0, line.length(), left + padX, top + padY - m.ascent, p);
        return place;
    }
    private static Paint pen(float width, boolean round, float dash, float gap) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(width);
        p.setStrokeCap(round ? Paint.Cap.ROUND : Paint.Cap.BUTT);
        p.setStrokeJoin(round ? Paint.Join.ROUND : Paint.Join.MITER);
        p.setStrokeMiter(10);
        if (dash > 0) p.setPathEffect(new DashPathEffect(new float[] {dash, gap > 0 ? gap : dash}, 0));
        return p;
    }
    /** Colors along a way: 0 from the point f[1], f[2] to f[3], f[4], 1 at the angle f[0] across the shape as CSS has it,
     *  2 out from the point halfway between the two to them, 3 out from the shape's middle to its corners. */
    private static Shader shade(Path path, int way, float[] f, int[] colors, float[] at) {
        for (int i = 1; i < at.length; i++) at[i] = Math.max(at[i], at[i - 1]);
        RectF in = new RectF();
        if (way == 1 || way == 3) path.computeBounds(in, true);
        float ax = f[1], ay = f[2], bx = f[3], by = f[4];
        if (way >= 2) {
            double far = way == 2 ? Math.hypot(bx - ax, by - ay) : Math.hypot(in.width(), in.height());
            return new RadialGradient(way == 2 ? (ax + bx) / 2 : in.centerX(), way == 2 ? (ay + by) / 2 : in.centerY(), (float) Math.max(0.01, far / 2), colors, at, Shader.TileMode.CLAMP);
        }
        if (way == 1) {
            double turn = Math.toRadians(f[0]), dx = Math.sin(turn), dy = -Math.cos(turn), far = (Math.abs(in.width() * dx) + Math.abs(in.height() * dy)) / 2;
            ax = (float) (in.centerX() - dx * far); ay = (float) (in.centerY() - dy * far); bx = (float) (in.centerX() + dx * far); by = (float) (in.centerY() + dy * far);
        }
        return new LinearGradient(ax, ay, bx, by, colors, at, Shader.TileMode.CLAMP);
    }
    /** Whether a tick is outside the plot. */
    private static boolean outside(Pose pose, float x, float y) {
        RectF p = pose.plot;
        return (pose.flags & TICKS) != 0 && ((pose.flags & MAP_X) != 0 && (x < p.left - 3 || x > p.right + 3) || (pose.flags & (MAP_Y | MAP_Z)) != 0 && (y < p.top - 3 || y > p.bottom + 3));
    }
    /** Lines across, on a page that is turned; they lie the same way under every mark. */
    private static void hatch(Canvas c, Path path, int ink, float step, float width, float angle) {
        if (step < 0.5f || width <= 0) return;
        c.save();
        c.clipPath(path);
        Rect seen = new Rect();
        RectF in = new RectF();
        path.computeBounds(in, true);
        if (c.getClipBounds(seen) && in.intersect(seen.left, seen.top, seen.right, seen.bottom)) {
            Matrix back = new Matrix();
            back.setRotate(-angle);
            back.mapRect(in);
            c.rotate(angle);
            Paint p = pen(width, false, 0, 0);
            p.setColor(ink);
            for (double y = Math.floor(in.top / step) * step; y <= in.bottom + step; y += step) c.drawLine(in.left - 1, (float) y, in.right + 1, (float) y, p);
        }
        c.restore();
    }

    private static void draw(Canvas c, byte[] ops, Pose pose) {
        ByteBuffer r = VeinDraw.wrap(ops);
        Path path = new Path();
        boolean hidden = false;
        Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
        float[] f = new float[20];
        int[] ink = new int[STOPS];
        while (r.remaining() >= 4) {
            int op = r.getInt();
            if (op == P_TEXT) {
                float x = 0, y = 0;
                int at = r.position() + 12;
                if (at + 8 <= r.limit()) { x = pose.x.on(r.getFloat(at)); y = pose.y.on(r.getFloat(at + 4)); }
                words(c, r, pose, outside(pose, x, y));
                continue;
            }
            String spec = fields(op);
            if (spec == null) break;
            int n = 0, m = 0, u = 0;
            for (int i = 0; i < spec.length(); i++) {
                switch (spec.charAt(i)) {
                    case 'c': ink[m++] = VeinDraw.c(r); break;
                    case 'u': u = VeinDraw.u(r); break;
                    case 'x': f[n++] = pose.x.on(VeinDraw.f(r)); break;
                    case 'y': f[n++] = pose.y.on(VeinDraw.f(r)); break;
                    case 'w': f[n++] = (float) (pose.x.k * VeinDraw.f(r)); break;
                    case 'h': f[n++] = (float) (pose.y.k * VeinDraw.f(r)); break;
                    default: f[n++] = VeinDraw.f(r);
                }
            }
            switch (op) {
                case P_BEGIN: path = new Path(); continue;
                case P_MOVE: hidden = outside(pose, f[0], f[1]); if (!hidden) path.moveTo(f[0], f[1]); continue;
                case P_LINE: if (!hidden) { if (path.isEmpty()) path.moveTo(f[0], f[1]); else path.lineTo(f[0], f[1]); } continue;
                case P_CUBIC: if (path.isEmpty()) path.moveTo(f[0], f[1]); path.cubicTo(f[0], f[1], f[2], f[3], f[4], f[5]); continue;
                case P_ARC: if (f[2] > 0) arc(path, f[0], f[1], f[2], f[3], f[4], u != 0); continue;
                case P_ELLIPSE: if (f[2] > 0 && f[3] > 0) path.addOval(f[0] - f[2], f[1] - f[3], f[0] + f[2], f[1] + f[3], Path.Direction.CW); continue;
                case P_BOX: if (Math.abs(f[2]) > 0.01f && Math.abs(f[3]) > 0.01f) box(path, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]); continue;
                case P_SLICE: slice(path, f); continue;
                default:
            }
            if (path.isEmpty()) continue;
            switch (op) {
                case P_CLOSE: path.close(); break;
                case P_FILL: if (f[0] * pose.alpha > 0) { fill.setShader(null); fill.setColor(VeinDraw.alpha(ink[0], f[0] * pose.alpha)); c.drawPath(path, fill); } break;
                case P_STROKE: {
                    if (f[1] <= 0) break;
                    Paint p = pen(f[1], u != 0, f[2], f[3]);
                    p.setColor(VeinDraw.alpha(ink[0], f[0] * pose.alpha));
                    c.drawPath(path, p);
                    break;
                }
                case P_HATCH: hatch(c, path, VeinDraw.alpha(ink[0], f[0] * pose.alpha), f[1], f[2], f[3]); break;
                case P_STOPS: {
                    int[] colors = new int[STOPS];
                    float[] at = new float[STOPS];
                    for (int i = 0; i < STOPS; i++) { at[i] = Math.max(0, Math.min(1, f[5 + 2 * i])); colors[i] = VeinDraw.alpha(ink[i], f[6 + 2 * i] * pose.alpha); }
                    fill.setColor(0xFF000000);
                    fill.setShader(shade(path, u, f, colors, at));
                    c.drawPath(path, fill);
                    break;
                }
                default: { // P_FADE and P_STROKE_FADE
                    boolean line = op == P_STROKE_FADE;
                    if (line && f[6] <= 0) break;
                    Paint p = line ? pen(f[6], u != 0, f[7], f[8]) : fill;
                    p.setColor(0xFF000000);
                    p.setShader(shade(path, 0, new float[] {0, f[2], f[3], f[4], f[5]}, new int[] {VeinDraw.alpha(ink[0], f[0] * pose.alpha), VeinDraw.alpha(ink[1], f[1] * pose.alpha)}, new float[] {0, 1}));
                    c.drawPath(path, p);
                }
            }
        }
    }
    private static RectF union(RectF a, RectF b) { return a == null ? new RectF(b) : new RectF(Math.min(a.left, b.left), Math.min(a.top, b.top), Math.max(a.right, b.right), Math.max(a.bottom, b.bottom)); }

    // ---- The view

    private ArrayList<Item> items = new ArrayList<>(), leaving = new ArrayList<>();
    private float wide, high;
    private RectF plot = new RectF();
    private long chart;
    private int turn, hovered, asked;
    private boolean shown;
    private Scale[] scale = {new Scale(), new Scale(), new Scale()};
    /** The ends the scales glide from. */
    private double[] lo = new double[3], hi = new double[3];
    private Way glide;
    /** Which charts came in before, and at which turn, for those that do it once. */
    private static final HashMap<Long, Integer> came = new HashMap<>();

    private VeinDrawPlot(Context c) { super(c); setWillNotDraw(false); VeinDraw.looks(this); }
    static View make(int slot) { return new VeinDrawPlot(Vein.context); }
    static void set(View v, byte[] args) { if (v instanceof VeinDrawPlot) ((VeinDrawPlot) v).take(VeinDraw.wrap(args)); }

    /** The ends a scale shows now: a glide moves them, as d3 does, so ticks and marks go to their places along it. */
    private double[] ends(int i, double now) {
        Scale s = scale[i];
        double left = glide != null && s.on == 1 ? 1 - progress(glide, now) : 0;
        return new double[] {s.lo + (lo[i] - s.lo) * left, s.hi + (hi[i] - s.hi) * left};
    }
    /** From where the marks were sent for to where they show. */
    private Line map(int i, double now) {
        Scale s = scale[i];
        double[] e = ends(i, now);
        if (s.on != 1 || e[0] == s.lo && e[1] == s.hi || !(e[1] > e[0])) return SAME;
        double k = (s.hi - s.lo) / (e[1] - e[0]);
        return new Line(k, s.a + (s.lo - e[0]) / (e[1] - e[0]) * (s.b - s.a) - s.a * k);
    }
    private static byte[] look(Item i, double now) {
        byte[] was = i.go == null ? null : i.grows ? i.in : i.from;
        return was == null ? i.ops : blend(was, i.ops, progress(i.go, now));
    }
    private static Line backX(Line[] b, int flags) { return (flags & MAP_X) != 0 ? b[0] : SAME; }
    private static Line backY(Line[] b, int flags) { return (flags & MAP_Y) != 0 ? b[1] : (flags & MAP_Z) != 0 ? b[2] : SAME; }

    private void take(ByteBuffer in) {
        double now = now();
        boolean still = VeinDraw.still();
        long chart = whole(in);
        int turn = VeinDraw.u(in), how = VeinDraw.u(in);
        float w = VeinDraw.f(in), h = VeinDraw.f(in), x0 = VeinDraw.f(in), y0 = VeinDraw.f(in), pw = VeinDraw.f(in), ph = VeinDraw.f(in);
        int hovered = VeinDraw.u(in);
        Move appear = new Move(in), update = new Move(in), hover = new Move(in);
        Scale[] scale = {new Scale(in), new Scale(in), new Scale(in)};
        int ask = VeinDraw.u(in);
        if (!(w > 0) || !(h > 0)) return;

        // A list hands the view of a row that left to one that comes: that is another chart, not new numbers.
        boolean first = !shown || chart != this.chart || turn != this.turn, resized = shown && (w != wide || h != high), comes = first && (how & 2) != 0 && !still;
        if (comes && (how & 1) != 0) { Integer at = came.put(chart, turn); comes = at == null || at != turn; }
        boolean moves = !first && !resized && !still, glides = false;

        // The scales: what they show now is what they glide from, and `back` has where a point of the new ones was on
        // the old ones, which looks to move from are put in the place of.
        double[] lo = new double[3], hi = new double[3];
        Line[] back = {SAME, SAME, SAME};
        for (int i = 0; i < 3; i++) {
            Scale s = scale[i], o = this.scale[i];
            double[] e = ends(i, now);
            lo[i] = e[0];
            hi[i] = e[1];
            if (moves && s.same(o)) continue; // on its way still, or at rest
            if (!moves || s.on == 0 || s.on != o.on || s.hi == s.lo || o.hi == o.lo || s.a == s.b || o.a == o.b) { lo[i] = s.lo; hi[i] = s.hi; continue; }
            double k = (s.hi - s.lo) / ((double) s.b - s.a) * ((double) o.b - o.a) / (o.hi - o.lo);
            back[i] = new Line(k, o.a + (s.lo - o.lo) / (o.hi - o.lo) * ((double) o.b - o.a) - s.a * k);
            if (s.on != 1 || !(s.hi > s.lo) || !(e[1] > e[0])) { lo[i] = s.lo; hi[i] = s.hi; } else if (s.lo != o.lo || s.hi != o.hi) glides = true;
        }

        ArrayList<Item> old = this.items, next = new ArrayList<>(), left = new ArrayList<>();
        boolean[] kept = new boolean[old.size()];
        HashMap<Long, Integer> places = null;
        for (int at = 0; in.remaining() >= 28; at++) {
            Item m = new Item();
            m.key = whole(in);
            m.flags = VeinDraw.u(in);
            float start = VeinDraw.f(in), run = VeinDraw.f(in);
            int inLength = VeinDraw.u(in), length = VeinDraw.u(in);
            if (inLength < 0 || length < 0 || (long) inLength + length > in.remaining()) break;
            m.in = new byte[inLength];
            m.ops = new byte[length];
            in.get(m.in);
            in.get(m.ops);
            // Mostly the marks are in the order they were in.
            int k = -1;
            if (!first && at < old.size() && old.get(at).key == m.key) k = at;
            else if (!first && !old.isEmpty()) {
                if (places == null) { places = new HashMap<>(); for (int j = 0; j < old.size(); j++) places.put(old.get(j).key, j); }
                Integer j = places.get(m.key);
                if (j != null) k = j;
            }
            if (k >= 0) {
                Item was = old.get(k);
                kept[k] = true;
                m.come = was.come;
                m.appears = was.appears;
                // The same points on another scale are other numbers.
                Line x = backX(back, was.flags), y = backY(back, was.flags);
                boolean same = x.same() && y.same() && Arrays.equals(was.ops, m.ops), going = !over(was.go, now) && !still;
                if (going && was.grows && was.appears && inLength > 0) { m.go = was.go; m.grows = true; } // still coming in, to another look
                else if (same && going && !resized) {
                    m.grows = was.grows && inLength > 0;
                    if (!m.grows) m.from = was.from;
                    m.go = m.grows || m.from != null ? was.go : null;
                } else if (!same && moves && (m.flags & GLIDE) != 0) {
                    m.from = moved(look(was, now), x, y);
                    m.go = new Way(hovered != this.hovered ? hover : update, now, 0, 1);
                }
            } else if ((comes || moves) && (m.flags & STILL) == 0) {
                Way way = comes ? new Way(appear, now, start, run) : new Way(update, now, 0, 1);
                m.appears = comes;
                if (inLength > 0) { m.go = way; m.grows = true; } else m.come = way;
            }
            if (still) { m.come = null; m.go = null; }
            next.add(m);
        }
        if (moves) {
            // Marks that are gone go out the way they came in, those that already did go on.
            for (int j = 0; j < old.size(); j++) {
                Item m = old.get(j);
                if (kept[j] || (m.flags & STILL) != 0) continue;
                Line x = backX(back, m.flags), y = backY(back, m.flags);
                Item out = m.copy();
                boolean grown = m.in.length > 0;
                out.from = moved(look(m, now), x, y);
                out.ops = grown ? moved(m.in, x, y) : out.from;
                out.grows = false;
                out.go = grown ? new Way(update, now, 0, 1) : null;
                out.come = grown ? null : new Way(update, now, 0, 1);
                left.add(out);
            }
            for (Item m : leaving) {
                if (over(m.go, now) && over(m.come, now)) continue;
                Line x = backX(back, m.flags), y = backY(back, m.flags);
                Item out = m.copy();
                out.from = moved(m.from, x, y);
                out.ops = moved(m.ops, x, y);
                left.add(out);
            }
        }
        boolean measures = ask != 0 && (ask != asked || chart != this.chart);
        items = next;
        leaving = left;
        if (glides || !moves) { this.lo = lo; this.hi = hi; glide = glides ? new Way(update, now, 0, 1) : null; }
        this.scale = scale;
        wide = w; high = h;
        plot = new RectF(x0, y0, x0 + pw, y0 + ph);
        this.chart = chart; this.turn = turn; this.hovered = hovered; asked = ask;
        shown = true;
        if (measures) measure(ask);
        invalidate();
    }
    /** Tells the chart how far the labels of its axes reach past the plot, and how tall they are. */
    private void measure(int ask) {
        float[] most = new float[4];
        float tall = 0;
        Pose pose = new Pose();
        pose.measures = true;
        for (Item i : items) {
            if ((i.flags & (AT_LEFT | AT_TOP | AT_RIGHT | AT_BOTTOM)) == 0) continue;
            RectF all = null;
            ByteBuffer r = VeinDraw.wrap(i.ops);
            while (r.remaining() >= 4) {
                int op = r.getInt();
                String spec = fields(op);
                if (spec == null) break;
                if (op == P_TEXT) {
                    RectF one = words(null, r, pose, false);
                    if (one != null) { tall = Math.max(tall, one.height()); all = union(all, one); }
                } else if (op == P_MOVE || op == P_LINE) { float x = VeinDraw.f(r), y = VeinDraw.f(r); all = union(all, new RectF(x, y, x, y)); } // its tick
                else for (int k = 0; k < spec.length(); k++) r.position(Math.min(r.limit(), r.position() + (spec.charAt(k) == 'c' ? 8 : 4)));
            }
            if (all == null) continue;
            if ((i.flags & AT_LEFT) != 0) most[0] = Math.max(most[0], plot.left - all.left);
            if ((i.flags & AT_TOP) != 0) most[1] = Math.max(most[1], plot.top - all.top);
            if ((i.flags & AT_RIGHT) != 0) most[2] = Math.max(most[2], all.right - plot.right);
            if ((i.flags & AT_BOTTOM) != 0) most[3] = Math.max(most[3], all.bottom - plot.bottom);
        }
        ByteBuffer b = ByteBuffer.allocate(24).order(ByteOrder.LITTLE_ENDIAN).putInt(ask);
        for (float m : most) b.putFloat(m);
        b.putFloat(tall);
        long of = chart;
        Vein.main.post(() -> { if (chart == of) VeinSystem.say(this, ON_LABELS, 0, b.array()); }); // not while the views are being made
    }

    @Override protected void onDraw(Canvas c) {
        double now = now();
        float d = VeinDraw.density();
        c.save();
        c.scale(d, d);
        Line x = map(0, now), y = map(1, now), z = map(2, now);
        boolean moving = !over(glide, now);
        for (int pass = 0; pass < 2; pass++) {
            boolean stays = pass == 1;
            for (Item i : stays ? items : leaving) {
                if (!over(i.go, now) || !over(i.come, now)) moving = true;
                float come = progress(i.come, now);
                boolean uncovers = stays && (i.flags & UNCOVER) != 0 && i.appears;
                float alpha = !stays && i.come != null ? 1 - come : uncovers ? 1 : come;
                if (alpha <= 0.003f || uncovers && come <= 0) continue;
                c.save();
                // Room for what a line's ends and dots reach past the plot.
                if (uncovers && come < 1) {
                    float w = (plot.width() + 16) * come, from = scale[0].a > scale[0].b ? plot.right + 8 - w : plot.left - 8;
                    c.clipRect(from, -1000, from + w, high + 1000);
                }
                if ((i.flags & CLIP) != 0) c.clipRect(plot.left - 6, plot.top - 6, plot.right + 6, plot.bottom + 6);
                Pose pose = new Pose();
                pose.x = (i.flags & MAP_X) != 0 ? x : SAME;
                pose.y = (i.flags & MAP_Y) != 0 ? y : (i.flags & MAP_Z) != 0 ? z : SAME;
                pose.flags = i.flags;
                pose.plot = plot;
                pose.alpha = Math.min(1, alpha);
                draw(c, look(i, now), pose);
                c.restore();
            }
        }
        c.restore();
        if (moving) { postInvalidateOnAnimation(); return; }
        // Forgets the ways that came to their end, so that nothing is mixed any more.
        for (Item i : items) { i.go = null; i.come = null; i.from = null; }
        leaving.clear();
        glide = null;
    }
}
