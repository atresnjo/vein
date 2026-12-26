package io.github.atresnjo.vein;

import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;

/**
 * The few glyphs the controls draw themselves, on Material's grid of 24 units: chevrons, a checkmark, a dash, plus
 * and minus, a cross, stars, a folder, a magnifier, a question mark, dots. They stand for the SF Symbols of the
 * same meaning when nothing else draws symbols.
 */
final class VeinControlIcon extends Drawable {
    static final int DOWN = 1, UP = 2, LEFT = 3, RIGHT = 4, CHECK = 5, DASH = 6, PLUS = 7, MINUS = 8, CLOSE = 9, STAR = 10,
        STAR_FULL = 11, STAR_HALF = 12, FOLDER = 13, SEARCH = 14, HELP = 15, DOTS = 16, CIRCLE = 17, DOT = 18, BOX_DASH = 19;

    private final int kind;
    private final int size;
    private final Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG), ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private ColorStateList tints;
    private int color = 0xFF000000, alpha = 255;

    VeinControlIcon(int kind, float sizePx) {
        this.kind = kind;
        this.size = Math.max(1, Math.round(sizePx));
        pen.setStyle(Paint.Style.STROKE);
        pen.setStrokeCap(Paint.Cap.ROUND);
        pen.setStrokeJoin(Paint.Join.ROUND);
        ink.setStyle(Paint.Style.FILL);
        setBounds(0, 0, size, size);
    }

    /** The glyph for a name of SF Symbols, or null. */
    static VeinControlIcon named(String name, float sizePx) {
        int k = kindOf(name);
        return k == 0 ? null : new VeinControlIcon(k, sizePx);
    }
    static int kindOf(String name) {
        switch (name) {
            case "chevron.down": case "chevron.down.circle": case "arrowtriangle.down.fill": case "chevron.up.chevron.down": return DOWN;
            case "chevron.up": return UP;
            case "chevron.left": case "chevron.backward": return LEFT;
            case "chevron.right": case "chevron.forward": return RIGHT;
            case "checkmark": case "checkmark.circle": case "checkmark.circle.fill": return CHECK;
            case "minus": case "minus.circle": return MINUS;
            case "plus": case "plus.circle": case "plus.circle.fill": return PLUS;
            case "xmark": case "xmark.circle": case "xmark.circle.fill": return CLOSE;
            case "star": return STAR;
            case "star.fill": return STAR_FULL;
            case "star.leadinghalf.filled": return STAR_HALF;
            case "folder": case "folder.fill": return FOLDER;
            case "magnifyingglass": return SEARCH;
            case "questionmark.circle": case "questionmark": return HELP;
            case "ellipsis": case "ellipsis.circle": return DOTS;
            case "circle": return CIRCLE;
            case "circle.fill": case "largecircle.fill.circle": return DOT;
            case "minus.square.fill": return BOX_DASH;
            default: return 0;
        }
    }

    @Override public int getIntrinsicWidth() { return size; }
    @Override public int getIntrinsicHeight() { return size; }
    @Override public void setTintList(ColorStateList t) { tints = t; color = t == null ? 0xFF000000 : t.getColorForState(getState(), t.getDefaultColor()); invalidateSelf(); }
    @Override public boolean isStateful() { return tints != null && tints.isStateful(); }
    @Override protected boolean onStateChange(int[] state) {
        if (tints == null) return false;
        int c = tints.getColorForState(state, tints.getDefaultColor());
        if (c == color) return false;
        color = c;
        return true;
    }
    @Override public void setAlpha(int a) { alpha = a; invalidateSelf(); }
    @Override public int getAlpha() { return alpha; }
    @Override public void setColorFilter(ColorFilter f) { pen.setColorFilter(f); ink.setColorFilter(f); invalidateSelf(); }
    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }

    @Override public void draw(Canvas c) {
        android.graphics.Rect b = getBounds();
        float u = Math.min(b.width(), b.height()) / 24f;
        pen.setColor(color); pen.setAlpha(alpha * (color >>> 24) / 255);
        ink.setColor(color); ink.setAlpha(pen.getAlpha());
        pen.setStrokeWidth(2f * u);
        c.save();
        c.translate(b.left + (b.width() - 24 * u) / 2, b.top + (b.height() - 24 * u) / 2);
        Path p = new Path();
        switch (kind) {
            case DOWN: line(p, u, 6, 9, 12, 15, 18, 9); c.drawPath(p, pen); break;
            case UP: line(p, u, 6, 15, 12, 9, 18, 15); c.drawPath(p, pen); break;
            case LEFT: line(p, u, 15, 6, 9, 12, 15, 18); c.drawPath(p, pen); break;
            case RIGHT: line(p, u, 9, 6, 15, 12, 9, 18); c.drawPath(p, pen); break;
            case CHECK: line(p, u, 5, 12.5f, 10, 17.5f, 19, 7); c.drawPath(p, pen); break;
            case DASH: case MINUS: c.drawLine(6 * u, 12 * u, 18 * u, 12 * u, pen); break;
            case PLUS: c.drawLine(6 * u, 12 * u, 18 * u, 12 * u, pen); c.drawLine(12 * u, 6 * u, 12 * u, 18 * u, pen); break;
            case CLOSE: c.drawLine(7 * u, 7 * u, 17 * u, 17 * u, pen); c.drawLine(17 * u, 7 * u, 7 * u, 17 * u, pen); break;
            case STAR: star(p, u); c.drawPath(p, pen); break;
            case STAR_FULL: star(p, u); c.drawPath(p, ink); break;
            case STAR_HALF:
                star(p, u); c.drawPath(p, pen);
                c.save(); c.clipRect(0, 0, 12 * u, 24 * u); c.drawPath(p, ink); c.restore();
                break;
            case FOLDER:
                p.moveTo(3 * u, 7 * u); p.lineTo(3 * u, 18 * u); p.lineTo(21 * u, 18 * u); p.lineTo(21 * u, 8 * u); p.lineTo(12 * u, 8 * u);
                p.lineTo(10 * u, 6 * u); p.lineTo(3 * u, 6 * u); p.close(); c.drawPath(p, pen); break;
            case SEARCH: c.drawCircle(10 * u, 10 * u, 6 * u, pen); c.drawLine(14.5f * u, 14.5f * u, 20 * u, 20 * u, pen); break;
            case HELP:
                c.drawCircle(12 * u, 12 * u, 9 * u, pen);
                p.moveTo(9.5f * u, 9.5f * u); p.cubicTo(9.5f * u, 6.5f * u, 14.5f * u, 6.5f * u, 14.5f * u, 9.5f * u);
                p.cubicTo(14.5f * u, 11.5f * u, 12 * u, 11.5f * u, 12 * u, 13.5f * u); c.drawPath(p, pen);
                c.drawCircle(12 * u, 16.8f * u, 1.1f * u, ink); break;
            case DOTS: for (int i = 0; i < 3; i++) c.drawCircle((6 + 6 * i) * u, 12 * u, 1.6f * u, ink); break;
            case CIRCLE: c.drawCircle(12 * u, 12 * u, 8 * u, pen); break;
            case DOT: c.drawCircle(12 * u, 12 * u, 8 * u, pen); c.drawCircle(12 * u, 12 * u, 4.5f * u, ink); break;
            case BOX_DASH:
                // The dash is a hole, so that it shows what is behind it in either look.
                p.setFillType(Path.FillType.EVEN_ODD);
                p.addRoundRect(new RectF(3 * u, 3 * u, 21 * u, 21 * u), 2 * u, 2 * u, Path.Direction.CW);
                p.addRoundRect(new RectF(7 * u, 11 * u, 17 * u, 13 * u), u, u, Path.Direction.CW);
                c.drawPath(p, ink); break;
            default: break;
        }
        c.restore();
    }
    private static void line(Path p, float u, float... xy) {
        p.moveTo(xy[0] * u, xy[1] * u);
        for (int i = 2; i < xy.length; i += 2) p.lineTo(xy[i] * u, xy[i + 1] * u);
    }
    private static void star(Path p, float u) {
        for (int i = 0; i < 10; i++) {
            double t = Math.PI / 2 + i * Math.PI / 5;
            float r = (i % 2 == 0 ? 9.5f : 4f) * u;
            float x = 12 * u + (float) Math.cos(t) * r, y = 12.8f * u - (float) Math.sin(t) * r;
            if (i == 0) p.moveTo(x, y); else p.lineTo(x, y);
        }
        p.close();
    }
}
