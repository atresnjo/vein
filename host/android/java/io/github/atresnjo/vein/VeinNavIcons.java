package io.github.atresnjo.vein;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;

/**
 * The few glyphs navigation draws itself, in the outlined look of Material's icons, 24 dp: the back arrow, close, the
 * overflow, and what bars and tabs show most, found by the names of SF Symbols and of Material's icons. A symbol it
 * does not know is no glyph: the item shows its title instead. Pictures and symbols at large are A3's.
 */
final class VeinNavIcons extends Drawable {
    private final int glyph;
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF oval = new RectF();
    private final int size;

    private VeinNavIcons(int glyph, int color) {
        this.glyph = glyph;
        size = VeinNav.dp(24);
        ink.setColor(color);
        ink.setStyle(Paint.Style.STROKE);
        ink.setStrokeWidth(2 * Vein.density);
        ink.setStrokeCap(Paint.Cap.ROUND);
        ink.setStrokeJoin(Paint.Join.ROUND);
    }

    static final int BACK = 1, CLOSE = 2, MORE = 3, MENU = 4, SEARCH = 5, PLUS = 6, CHECK = 7, SHARE = 8, TRASH = 9, HOME = 10,
        GEAR = 11, PERSON = 12, STAR = 13, HEART = 14, BELL = 15, LIST = 16, GRID = 17, FOLDER = 18, CALENDAR = 19, MAIL = 20,
        PENCIL = 21, CLOCK = 22, INFO = 23, PHOTO = 24, CHAT = 25, FORWARD = 26, DOWN = 27, UP = 28, FILTER = 29, REFRESH = 30;

    /** The glyph of a symbol's name, or 0. */
    static int of(String name) {
        if (name == null || name.isEmpty()) return 0;
        String n = name.endsWith(".fill") ? name.substring(0, name.length() - 5) : name;
        switch (n) {
            case "chevron.left": case "chevron.backward": case "arrow.left": case "arrow.backward": case "arrow_back": case "back": return BACK;
            case "xmark": case "xmark.circle": case "close": case "multiply": return CLOSE;
            case "ellipsis": case "ellipsis.circle": case "more_vert": case "more_horiz": case "more": return MORE;
            case "line.3.horizontal": case "line.horizontal.3": case "sidebar.left": case "sidebar.leading": case "menu": return MENU;
            case "magnifyingglass": case "search": return SEARCH;
            case "plus": case "plus.circle": case "add": case "square.and.pencil": return n.equals("square.and.pencil") ? PENCIL : PLUS;
            case "checkmark": case "checkmark.circle": case "check": case "done": return CHECK;
            case "square.and.arrow.up": case "share": return SHARE;
            case "trash": case "delete": return TRASH;
            case "house": case "home": return HOME;
            case "gear": case "gearshape": case "settings": return GEAR;
            case "person": case "person.crop.circle": case "person.circle": case "account_circle": return PERSON;
            case "star": return STAR;
            case "heart": case "favorite": return HEART;
            case "bell": case "notifications": return BELL;
            case "list.bullet": case "list.dash": case "list": return LIST;
            case "square.grid.2x2": case "rectangle.grid.2x2": case "apps": case "grid_view": return GRID;
            case "folder": return FOLDER;
            case "calendar": case "calendar_today": return CALENDAR;
            case "envelope": case "mail": return MAIL;
            case "pencil": case "square.and.pencil.circle": case "edit": return PENCIL;
            case "clock": case "schedule": return CLOCK;
            case "info.circle": case "info": return INFO;
            case "photo": case "photo.on.rectangle": case "image": return PHOTO;
            case "message": case "bubble.left": case "bubble.right": case "chat": return CHAT;
            case "chevron.right": case "chevron.forward": case "arrow.right": case "arrow_forward": return FORWARD;
            case "chevron.down": return DOWN;
            case "chevron.up": return UP;
            case "line.3.horizontal.decrease": case "line.3.horizontal.decrease.circle": case "filter_list": return FILTER;
            case "arrow.clockwise": case "arrow.triangle.2.circlepath": case "refresh": return REFRESH;
        }
        return 0;
    }
    static Drawable make(int glyph, int color) { return glyph == 0 ? null : new VeinNavIcons(glyph, color); }
    /** The symbol of that name as A3 has it, else a glyph of these. */
    static Drawable named(String name, int color) { Drawable d = VeinImageSymbol.drawable(name, color); return d != null ? d : make(of(name), color); }
    /** Whether `named` has something to show for it. */
    static boolean has(String name) { return of(name) != 0 || name != null && VeinImageSymbol.has(name); }

    @Override public int getIntrinsicWidth() { return size; }
    @Override public int getIntrinsicHeight() { return size; }
    @Override public void setAlpha(int a) { ink.setAlpha(a); invalidateSelf(); }
    @Override public void setColorFilter(ColorFilter f) { ink.setColorFilter(f); invalidateSelf(); }
    @Override public void setTint(int color) { ink.setColor(color); invalidateSelf(); }
    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }

    @Override public void draw(Canvas c) {
        float u = getBounds().width() / 24f;
        int save = c.save();
        c.translate(getBounds().left, getBounds().top + (getBounds().height() - getBounds().width()) / 2f);
        c.scale(u, u);
        ink.setStrokeWidth(2f);
        path.reset();
        boolean mirror = (glyph == BACK || glyph == FORWARD) && getLayoutDirection() == android.view.View.LAYOUT_DIRECTION_RTL;
        if (mirror) { c.scale(-1, 1, 12, 12); }
        switch (glyph) {
            case BACK: line(c, 20, 12, 4, 12); poly(c, 11, 5, 4, 12, 11, 19); break;
            case FORWARD: poly(c, 9, 5, 16, 12, 9, 19); break;
            case DOWN: poly(c, 6, 9, 12, 15, 18, 9); break;
            case UP: poly(c, 6, 15, 12, 9, 18, 15); break;
            case CLOSE: line(c, 6, 6, 18, 18); line(c, 18, 6, 6, 18); break;
            case MORE: dot(c, 12, 5); dot(c, 12, 12); dot(c, 12, 19); break;
            case MENU: line(c, 4, 7, 20, 7); line(c, 4, 12, 20, 12); line(c, 4, 17, 20, 17); break;
            case SEARCH: circle(c, 10, 10, 6); line(c, 14.5f, 14.5f, 20, 20); break;
            case PLUS: line(c, 12, 5, 12, 19); line(c, 5, 12, 19, 12); break;
            case CHECK: poly(c, 5, 12.5f, 9.5f, 17, 19, 7); break;
            case SHARE: circle(c, 17, 5.5f, 2.5f); circle(c, 6, 12, 2.5f); circle(c, 17, 18.5f, 2.5f); line(c, 8.2f, 10.8f, 14.8f, 6.8f); line(c, 8.2f, 13.2f, 14.8f, 17.2f); break;
            case TRASH: line(c, 4, 6, 20, 6); poly(c, 9, 6, 9, 4, 15, 4, 15, 6); poly(c, 6, 6, 7, 20, 17, 20, 18, 6); line(c, 10, 10, 10, 16); line(c, 14, 10, 14, 16); break;
            case HOME: poly(c, 3, 11, 12, 4, 21, 11); poly(c, 6, 9, 6, 20, 18, 20, 18, 9); poly(c, 10, 20, 10, 14, 14, 14, 14, 20); break;
            case GEAR:
                circle(c, 12, 12, 3);
                circle(c, 12, 12, 6.5f);
                for (int i = 0; i < 8; i++) {
                    double a = Math.PI * i / 4;
                    line(c, 12 + (float) Math.cos(a) * 6.5f, 12 + (float) Math.sin(a) * 6.5f, 12 + (float) Math.cos(a) * 9, 12 + (float) Math.sin(a) * 9);
                }
                break;
            case PERSON: circle(c, 12, 8, 4); oval.set(4, 14, 20, 28); c.drawArc(oval, 180, 180, false, ink); break;
            case STAR: {
                float[] p = new float[20];
                for (int i = 0; i < 10; i++) {
                    double a = -Math.PI / 2 + Math.PI * i / 5;
                    float r = i % 2 == 0 ? 9 : 4;
                    p[i * 2] = 12 + (float) Math.cos(a) * r; p[i * 2 + 1] = 12.5f + (float) Math.sin(a) * r;
                }
                closed(c, p);
                break;
            }
            case HEART:
                path.moveTo(12, 20);
                path.cubicTo(5, 15, 3, 11, 3, 8.5f);
                path.cubicTo(3, 5.5f, 5.5f, 4, 7.5f, 4);
                path.cubicTo(9.5f, 4, 11, 5.5f, 12, 7);
                path.cubicTo(13, 5.5f, 14.5f, 4, 16.5f, 4);
                path.cubicTo(18.5f, 4, 21, 5.5f, 21, 8.5f);
                path.cubicTo(21, 11, 19, 15, 12, 20);
                path.close();
                c.drawPath(path, ink);
                break;
            case BELL:
                path.moveTo(6, 17); path.lineTo(6, 11); path.cubicTo(6, 7.5f, 8.5f, 5, 12, 5); path.cubicTo(15.5f, 5, 18, 7.5f, 18, 11); path.lineTo(18, 17);
                c.drawPath(path, ink);
                line(c, 4, 17, 20, 17); line(c, 10, 20, 14, 20); line(c, 12, 3, 12, 5);
                break;
            case LIST: dot(c, 5, 7); dot(c, 5, 12); dot(c, 5, 17); line(c, 9, 7, 20, 7); line(c, 9, 12, 20, 12); line(c, 9, 17, 20, 17); break;
            case GRID: rect(c, 4, 4, 10, 10); rect(c, 14, 4, 20, 10); rect(c, 4, 14, 10, 20); rect(c, 14, 14, 20, 20); break;
            case FOLDER: poly(c, 3, 19, 3, 5, 9, 5, 11, 7, 21, 7, 21, 19); line(c, 3, 19, 21, 19); break;
            case CALENDAR: rect(c, 4, 5, 20, 20); line(c, 4, 10, 20, 10); line(c, 8, 3, 8, 7); line(c, 16, 3, 16, 7); break;
            case MAIL: rect(c, 3, 6, 21, 18); poly(c, 3, 6, 12, 13, 21, 6); break;
            case PENCIL: poly(c, 4, 20, 5, 15, 16, 4, 20, 8, 9, 19); line(c, 4, 20, 9, 19); line(c, 13, 7, 17, 11); break;
            case CLOCK: circle(c, 12, 12, 8.5f); poly(c, 12, 7, 12, 12, 15.5f, 14); break;
            case INFO: circle(c, 12, 12, 8.5f); line(c, 12, 11, 12, 16.5f); dot(c, 12, 7.8f); break;
            case PHOTO: rect(c, 3, 5, 21, 19); poly(c, 5, 17, 10, 11, 14, 15, 16, 13, 19, 17); circle(c, 16, 9, 1.5f); break;
            case CHAT: poly(c, 4, 5, 20, 5, 20, 16, 9, 16, 5, 20, 5, 16, 4, 16); line(c, 4, 5, 4, 16); break;
            case FILTER: line(c, 4, 7, 20, 7); line(c, 7, 12, 17, 12); line(c, 10, 17, 14, 17); break;
            case REFRESH: oval.set(5, 5, 19, 19); c.drawArc(oval, -60, 300, false, ink); poly(c, 15, 3, 19, 6, 15, 9); break;
        }
        c.restoreToCount(save);
    }
    private void line(Canvas c, float x1, float y1, float x2, float y2) { c.drawLine(x1, y1, x2, y2, ink); }
    private void circle(Canvas c, float x, float y, float r) { c.drawCircle(x, y, r, ink); }
    private void rect(Canvas c, float l, float t, float r, float b) { c.drawRoundRect(l, t, r, b, 1.5f, 1.5f, ink); }
    private void dot(Canvas c, float x, float y) {
        ink.setStyle(Paint.Style.FILL);
        c.drawCircle(x, y, 1.6f, ink);
        ink.setStyle(Paint.Style.STROKE);
    }
    private void poly(Canvas c, float... p) {
        path.reset();
        path.moveTo(p[0], p[1]);
        for (int i = 2; i < p.length; i += 2) path.lineTo(p[i], p[i + 1]);
        c.drawPath(path, ink);
    }
    private void closed(Canvas c, float[] p) {
        path.reset();
        path.moveTo(p[0], p[1]);
        for (int i = 2; i < p.length; i += 2) path.lineTo(p[i], p[i + 1]);
        path.close();
        c.drawPath(path, ink);
    }
}
