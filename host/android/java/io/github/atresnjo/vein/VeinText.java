package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.drawable.GradientDrawable;
import android.text.Layout;
import android.text.SpannableString;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import java.util.WeakHashMap;

/**
 * The text of a node: its words set by `VeinTextSet`, drawn with the same `StaticLayout` they were measured with. It
 * holds the views among its words as children, where the host's layout put them. It takes touches only on its links;
 * selecting is `VeinTextSelect`'s, which hears every touch first.
 */
public class VeinText extends ViewGroup {
    final int slot;
    private byte[] text = new byte[0], data;
    private VeinTextSet.Type type;
    private final VeinTextSet.Look look = new VeinTextSet.Look();
    private VeinTextSet.Words words;
    private StaticLayout laid;
    private int laidWidth = -1, laidHeight = -1, padL, padT, padR, padB;
    /** The share of its size it is drawn at, below 1 when `Type.shrink` made it smaller to fit. */
    private float shrunk = 1;
    private boolean hearsCut, wasCut, cutKnown;
    private String pressed;
    private final GradientDrawable fill = new GradientDrawable(), edge = new GradientDrawable();
    /** Which view among the words a child is: facet 630. */
    private static final WeakHashMap<View, Integer> among = new WeakHashMap<>();

    VeinText(Context c, int slot) {
        super(c);
        this.slot = slot;
        setWillNotDraw(false);
        setClipChildren(false);
        setClipToPadding(false);
        look.lines = 1;
        look.density = Vein.density;
    }

    // ---- What the host sets

    /** `OP_TEXT`: the words, their runs or spans, and the look of the whole; sizes in points, colors for both looks. */
    static void set(View v, byte[] text, byte[] data, float size, int weight, int mono, int fgL, int fgD, int align, int lines, boolean dark, float density, float scale) {
        if (v instanceof VeinText) ((VeinText) v).set(text, data, size, weight, mono, fgL, fgD, align, lines, dark, density, scale);
        else if (v instanceof VeinField) ((VeinField) v).entry.set(text, data, size, weight, mono, fgL, fgD, align, lines, dark, density, scale);
        else if (v instanceof VeinArea) ((VeinArea) v).entry.set(text, data, size, weight, mono, fgL, fgD, align, lines, dark, density, scale);
    }
    /** Facet 10: how the text is set, null without; for texts, fields and areas. */
    static void type(View v, byte[] how) {
        if (v instanceof VeinText) ((VeinText) v).type(how);
        else if (v instanceof VeinField) ((VeinField) v).entry.type(how);
        else if (v instanceof VeinArea) ((VeinArea) v).entry.type(how);
    }
    /** The look turned light or dark. */
    static void recolor(View v, boolean dark) {
        if (v instanceof VeinText) ((VeinText) v).recolor(dark);
        else if (v instanceof VeinField) ((VeinField) v).entry.recolor(dark);
        else if (v instanceof VeinArea) ((VeinArea) v).entry.recolor(dark);
    }
    /** Facet 170: whether it tells when its words are cut off. */
    static void hearCut(View v, boolean on) {
        if (!(v instanceof VeinText)) return;
        VeinText t = (VeinText) v;
        t.hearsCut = on;
        t.cutKnown = false;
        t.invalidate();
    }
    /** Facet 630: `v` is view `n` among the words of the text it is in; below 0 it no longer is. */
    static void among(View v, int n) {
        if (v == null) return;
        if (n < 0) among.remove(v); else among.put(v, n);
        if (v.getParent() instanceof VeinText) ((VeinText) v.getParent()).invalidate();
    }

    void set(byte[] text, byte[] data, float size, int weight, int mono, int fgL, int fgD, int align, int lines, boolean dark, float density, float scale) {
        this.text = text == null ? new byte[0] : text;
        this.data = data;
        look.size = size; look.weight = weight; look.mono = mono != 0; look.fgL = fgL; look.fgD = fgD;
        look.align = align; look.lines = lines; look.dark = dark; look.density = density; look.textScale = scale;
        rebuild();
    }
    void type(byte[] how) {
        type = VeinTextSet.Type.read(how);
        rebuild();
    }
    void recolor(boolean dark) {
        look.dark = dark;
        if (words != null) words.recolor(dark);
        invalidate();
    }
    private void rebuild() {
        words = VeinTextSet.build(text, data, type, look, slot);
        laid = null;
        cutKnown = false;
        VeinTextSelect.changed(this);
        setClickable(words.linked);
        invalidate();
        VeinAccessText.reset(this);
        VeinAccess.changed(this);
    }

    /** The plain text of the core's `Vein.text`: one color for both looks. */
    void set(String s, float sizePx, int weight, int flags, int color, int align, int lines) {
        float d = Vein.density <= 0 ? 1 : Vein.density;
        set(VeinTextSet.utf8(s == null ? "" : s), null, sizePx / d, weight, flags & 1, color, color, align, lines, false, d, 1);
    }
    void ink(int color) { look.fgL = color; look.fgD = color; if (words != null) words.recolor(look.dark); invalidate(); }
    void pad(int l, int t, int r, int b) { padL = l; padT = t; padR = r; padB = b; laid = null; invalidate(); }
    void paint(int bg, int border, float borderPx, float radiusPx, int flags) { VeinBox.decorate(this, fill, edge, bg, border, borderPx, radiusPx, flags); }

    // ---- What selecting and copying need

    VeinTextSet.Words words() { return words; }
    Layout layout() { ensure(); return laid; }
    int length() { return words == null ? 0 : words.text.length(); }
    int left() { return padL; }
    int top() { return padT; }
    float shrunk() { return shrunk; }
    boolean selectable() { return type != null && type.selectable(); }
    int selectionColor() {
        if (type != null) { int c = VeinTextSet.pick(type.selL, type.selD, look.dark); if (c != 0) return (c >>> 24) == 0xFF ? (c & 0x00FFFFFF) | 0x66000000 : c; }
        return look.dark ? 0x66D0BCFF : 0x666750A4;
    }
    /** The place in the words nearest to the point, in the view's pixels. */
    int offsetAt(float x, float y) {
        Layout l = layout();
        if (l == null) return 0;
        float k = shrunk;
        int line = l.getLineForVertical(Math.round((y - padT) / k));
        return l.getOffsetForHorizontal(line, (x - padL) / k);
    }

    // ---- Layout and drawing

    @Override protected void onMeasure(int w, int h) {
        setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h));
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (!(k.getLayoutParams() instanceof VeinBox.Frame)) continue;
            VeinBox.Frame f = (VeinBox.Frame) k.getLayoutParams();
            k.measure(MeasureSpec.makeMeasureSpec(f.width, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(f.height, MeasureSpec.EXACTLY));
        }
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        for (int i = 0; i < getChildCount(); i++) {
            View k = getChildAt(i);
            if (k.getLayoutParams() instanceof VeinBox.Frame) { VeinBox.Frame f = (VeinBox.Frame) k.getLayoutParams(); k.layout(f.l, f.t, f.r, f.b); }
        }
    }
    @Override protected LayoutParams generateDefaultLayoutParams() { return new VeinBox.Frame(); }
    @Override protected boolean checkLayoutParams(LayoutParams p) { return p instanceof VeinBox.Frame; }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { laid = null; cutKnown = false; }

    /** Lays the words out for the room it has, smaller down to `Type.shrink` before anything is cut. */
    private void ensure() {
        if (words == null) return;
        int width = Math.max(1, getWidth() - padL - padR), height = Math.max(1, getHeight() - padT - padB);
        if (laid != null && laidWidth == width && laidHeight == height) return;
        laidWidth = width;
        laidHeight = height;
        shrunk = 1;
        laid = VeinTextSet.lay(words, width, look.lines);
        float least = type == null ? 1 : type.shrink;
        if (least > 0 && least < 1 && !fits(laid, 1, height)) {
            float lo = least, hi = 1;
            StaticLayout best = VeinTextSet.lay(words, Math.round(width / lo), look.lines);
            for (int i = 0; i < 7; i++) {
                float mid = (lo + hi) / 2;
                StaticLayout l = VeinTextSet.lay(words, Math.round(width / mid), look.lines);
                if (fits(l, mid, height)) { lo = mid; best = l; } else hi = mid;
            }
            laid = best;
            shrunk = lo;
        }
        cutKnown = false;
    }
    private static boolean fits(StaticLayout l, float k, int height) { return !VeinTextSet.cut(l) && l.getHeight() * k <= height + 1; }

    private final Paint rules = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF box = new RectF();

    @Override protected void onDraw(Canvas c) {
        ensure();
        if (laid == null) return;
        c.save();
        if (words.cut == null && look.lines > 0) c.clipRect(padL, padT, getWidth() - padR, getHeight() - padB); // `Cut.Clip`
        c.translate(padL, padT);
        if (shrunk != 1) c.scale(shrunk, shrunk);
        if (words.boxed) boxes(c);
        int[] sel = VeinTextSelect.range(this);
        if (sel != null && sel[0] != sel[1]) {
            path.reset();
            laid.getSelectionPath(sel[0], sel[1], path);
            rules.setStyle(Paint.Style.FILL);
            rules.setPathEffect(null);
            rules.setColor(selectionColor());
            c.drawPath(path, rules);
        }
        laid.draw(c);
        if (words.ruled) lines(c);
        c.restore();
        settle();
    }

    /** The boxes behind runs, as tall as their font. */
    private void boxes(Canvas c) {
        SpannableString s = words.text;
        rules.setStyle(Paint.Style.FILL);
        rules.setPathEffect(null);
        TextPaint tp = new TextPaint();
        for (VeinTextSet.Box b : s.getSpans(0, s.length(), VeinTextSet.Box.class)) {
            int from = s.getSpanStart(b), to = Math.min(s.getSpanEnd(b), visibleEnd());
            if (from >= to) continue;
            tp.set(words.paint);
            for (VeinTextSet.Face f : s.getSpans(from, to, VeinTextSet.Face.class)) f.updateMeasureState(tp);
            Paint.FontMetrics fm = tp.getFontMetrics();
            rules.setColor(VeinTextSet.pick(b.light, b.dark, look.dark));
            eachLine(from, to, (line, x0, x1) -> {
                float base = laid.getLineBaseline(line);
                box.set(Math.min(x0, x1), base + fm.ascent, Math.max(x0, x1), base + fm.descent);
                c.drawRoundRect(box, b.radius, b.radius, rules);
            });
        }
    }
    /** Lines under and through letters, of their style, color and thickness. */
    private void lines(Canvas c) {
        SpannableString s = words.text;
        TextPaint tp = new TextPaint();
        for (VeinTextSet.Rule r : s.getSpans(0, s.length(), VeinTextSet.Rule.class)) {
            int from = s.getSpanStart(r), to = Math.min(s.getSpanEnd(r), visibleEnd());
            if (from >= to) continue;
            tp.set(words.paint);
            for (VeinTextSet.Face f : s.getSpans(from, to, VeinTextSet.Face.class)) f.updateMeasureState(tp);
            int color = VeinTextSet.pick(r.light, r.dark, look.dark);
            if (color == 0) {
                VeinTextSet.Ink[] inks = s.getSpans(from, from + 1, VeinTextSet.Ink.class);
                color = inks.length > 0 ? VeinTextSet.pick(inks[inks.length - 1].light, inks[inks.length - 1].dark, look.dark) : look.fg();
            }
            float size = tp.getTextSize();
            float thick = r.width > 0 ? r.width : Math.max(1, size / 14f);
            if (r.style == 5) thick *= 2;
            float gap = r.gap > 0 ? r.gap : size / 9f;
            Paint.FontMetrics fm = tp.getFontMetrics();
            rules.setColor(color);
            rules.setStyle(Paint.Style.STROKE);
            rules.setStrokeWidth(thick);
            rules.setStrokeCap(r.style == 3 ? Paint.Cap.ROUND : Paint.Cap.BUTT);
            rules.setPathEffect(r.style == 3 ? new DashPathEffect(new float[] {0.01f, thick * 2}, 0) : r.style == 4 ? new DashPathEffect(new float[] {thick * 3, thick * 2}, 0) : null);
            final float drop = r.through ? (fm.ascent * 0.3f) : gap;
            final float t2 = thick;
            eachLine(from, to, (line, x0, x1) -> {
                float y = laid.getLineBaseline(line) + drop;
                float a = Math.min(x0, x1), b = Math.max(x0, x1);
                c.drawLine(a, y, b, y, rules);
                if (r.style == 2) c.drawLine(a, y + t2 * 2, b, y + t2 * 2, rules);
            });
        }
    }
    private interface Piece { void at(int line, float x0, float x1); }
    /** The part of `from` to `to` on each line, from side to side. */
    private void eachLine(int from, int to, Piece p) {
        int first = laid.getLineForOffset(from), last = laid.getLineForOffset(Math.max(from, to - 1));
        for (int line = first; line <= last; line++) {
            int a = Math.max(from, laid.getLineStart(line)), b = Math.min(to, laid.getLineEnd(line));
            while (b > a && b - 1 >= 0 && b - 1 < words.text.length() && words.text.charAt(b - 1) == '\n') b--;
            if (a >= b) continue;
            float x0 = laid.getPrimaryHorizontal(a);
            float x1 = b >= laid.getLineEnd(line) ? (laid.getParagraphDirection(line) < 0 ? laid.getLineLeft(line) : laid.getLineRight(line)) : laid.getPrimaryHorizontal(b);
            p.at(line, x0, x1);
        }
    }
    /** Where the words that show end: what is cut off is not drawn with boxes or lines. */
    int visibleEnd() {
        if (laid == null) return 0;
        int n = laid.getLineCount();
        if (n == 0) return 0;
        int last = n - 1;
        if (laid.getEllipsisCount(last) > 0) return laid.getLineStart(last) + laid.getEllipsisStart(last);
        return laid.getLineEnd(last);
    }

    /** After drawing: views among words that are cut off are hidden, and whether its words are cut is told. */
    private void settle() {
        if (words.viewed) {
            int end = visibleEnd();
            for (int i = 0; i < getChildCount(); i++) {
                View k = getChildAt(i);
                Integer n = among.get(k);
                if (n == null) continue;
                boolean shows = false;
                for (VeinTextSet.Room r : words.text.getSpans(0, words.text.length(), VeinTextSet.Room.class)) {
                    if (r.n == n) { shows = words.text.getSpanStart(r) < end; break; }
                }
                int want = shows ? VISIBLE : INVISIBLE;
                if (k.getVisibility() != want) k.setVisibility(want);
            }
        }
        if (!hearsCut || cutKnown || laid == null) return;
        cutKnown = true;
        boolean cut = VeinTextSet.cut(laid) || laid.getHeight() * shrunk > laidHeight + 1;
        if (cut == wasCut) return;
        wasCut = cut;
        Vein.main.post(() -> Vein.event(this, 16, 2700, cut ? 1 : 0, null));
    }

    // ---- Links

    /** The name of the link at the point, with some slop around it; null for none. */
    private String linkAt(float x, float y) {
        if (words == null || !words.linked) return null;
        Layout l = layout();
        if (l == null) return null;
        float k = shrunk, slop = 6 * look.density;
        float lx = (x - padL) / k, ly = (y - padT) / k;
        if (ly < -slop || ly > l.getHeight() + slop) return null;
        int line = l.getLineForVertical(Math.round(Math.max(0, Math.min(l.getHeight() - 1, ly))));
        if (lx < l.getLineLeft(line) - slop || lx > l.getLineRight(line) + slop) return null;
        for (float dx : new float[] {0, -slop, slop}) {
            int off = l.getOffsetForHorizontal(line, lx + dx);
            for (int o : new int[] {off, off - 1}) {
                if (o < 0 || o >= words.text.length()) continue;
                VeinTextSet.Link[] got = words.text.getSpans(o, o + 1, VeinTextSet.Link.class);
                if (got.length > 0) return got[0].name;
            }
        }
        return null;
    }
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (words == null || !words.linked) return false;
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = linkAt(e.getX(), e.getY());
                return pressed != null;
            case MotionEvent.ACTION_UP:
                String name = pressed;
                pressed = null;
                if (name != null && name.equals(linkAt(e.getX(), e.getY()))) Vein.event(this, 16, 11, 0, VeinTextSet.utf8(name));
                return true;
            case MotionEvent.ACTION_CANCEL:
                pressed = null;
                return true;
            default:
                return pressed != null;
        }
    }

    // ---- What assistive technology reads: its words, links and selection are A8's (`VeinAccessText`)

    @Override public CharSequence getAccessibilityClassName() { return android.widget.TextView.class.getName(); }
}
