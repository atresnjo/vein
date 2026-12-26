package io.github.atresnjo.vein;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.text.Layout;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.StaticLayout;
import android.text.TextDirectionHeuristic;
import android.text.TextDirectionHeuristics;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.style.ForegroundColorSpan;
import android.text.style.LineHeightSpan;
import android.text.style.MetricAffectingSpan;
import android.text.style.ReplacementSpan;
import java.util.ArrayList;
import java.util.Locale;

/**
 * How a text is set: the bytes of vein/text.blood (a `Type`, the runs of `View.words`, the bolder spans of plain
 * text) made into spans on one string, laid out by one `StaticLayout`. Measuring, drawing, finding links and selecting
 * all go through `build` and `lay`, so what Blood measured is what `VeinText` draws.
 */
final class VeinTextSet {
    private VeinTextSet() {}

    static final int T_ITALIC = 1, T_TABULAR = 2, T_OLD_DIGITS = 4, T_SMALL_CAPS = 8, T_JUSTIFY = 16, T_SELECTABLE = 32;
    static final int T_RUNS = 64, T_MONO = 128, T_RISE = 256, T_PICTURE = 512, T_UNDER = 1024, T_VIEW = 2048;
    /** Body text without a size of its own, in points, before the user's font scale: as host/android/text.blood. */
    static final float BODY = 16f;

    // ---- Reading the bytes: little-endian fields, texts as a length and bytes padded to four

    static final class In {
        final byte[] b;
        int at;
        final int end;
        In(byte[] b) { this.b = b == null ? new byte[0] : b; this.end = this.b.length; }
        boolean more() { return at < end; }
        int u32() {
            int v = 0;
            if (at + 4 <= end) v = (b[at] & 0xFF) | (b[at + 1] & 0xFF) << 8 | (b[at + 2] & 0xFF) << 16 | (b[at + 3] & 0xFF) << 24;
            at += 4;
            return v;
        }
        float f32() { return Float.intBitsToFloat(u32()); }
        byte[] blob() {
            int n = u32();
            if (n < 0 || at + n > end) { at = end; return new byte[0]; }
            byte[] out = java.util.Arrays.copyOfRange(b, at, at + n);
            at += (n + 3) & ~3;
            return out;
        }
        String str() { return new String(blob(), java.nio.charset.StandardCharsets.UTF_8); }
    }

    /** The bytes of a `Type`: 76 of the style, then the family, then the line under with 1024. Colors come resolved, light and dark. */
    static final class Type {
        int flags; float scale = 1, lineHeight, spacing, shrink = 1;
        int under, through, ruleL, ruleD, letters, cut, reading, selL, selD, shadowL, shadowD;
        float sx, sy = 1, blur, underW, underGap;
        String family = "";
        static Type read(byte[] b) {
            if (b == null || b.length < 76) return null;
            In r = new In(b);
            Type t = new Type();
            t.flags = r.u32(); t.scale = r.f32(); t.lineHeight = r.f32(); t.spacing = r.f32(); t.shrink = r.f32();
            t.under = r.u32(); t.through = r.u32(); t.ruleL = r.u32(); t.ruleD = r.u32();
            t.letters = r.u32(); t.cut = r.u32(); t.reading = r.u32(); t.selL = r.u32(); t.selD = r.u32();
            t.shadowL = r.u32(); t.shadowD = r.u32(); t.sx = r.f32(); t.sy = r.f32(); t.blur = r.f32();
            t.family = r.str();
            if ((t.flags & T_UNDER) != 0) { t.underW = r.f32(); t.underGap = r.f32(); }
            if (!(t.scale > 0)) t.scale = 1;
            return t;
        }
        boolean selectable() { return (flags & T_SELECTABLE) != 0; }
    }

    /** The look of a whole text from `OP_TEXT`: its size in points (0 the body's), weight, colors for light and dark. */
    static final class Look {
        float size; int weight; boolean mono; int fgL = 0xFF000000, fgD = 0xFFFFFFFF; int align, lines;
        float density = 1, textScale = 1; boolean dark;
        int fg() { return dark ? fgD : fgL; }
    }

    static int pick(int light, int dark, boolean isDark) { return isDark ? dark : light; }

    /** The size in pixels of text of `size` points, 0 being the body's, which follows the user's font scale. */
    static float px(float size, Type y, Look l) { return (size > 0 ? size : BODY) * grown(size, y, l) * l.density; }
    /** How much larger a text is drawn: by the app's scale, or for text in the body's size that the app did not scale,
     *  by the user's font scale. Runs of a set size among its words grow as much, so that they keep their sizes to it. */
    static float grown(float size, Type y, Look l) {
        float scale = y == null ? 1 : y.scale;
        return size > 0 || scale != 1 ? scale : l.textScale;
    }
    /** The `line_height` of the text in pixels, 0 for the font's own. */
    static int linePx(Type y, Look l) { return y == null || y.lineHeight <= 0 ? 0 : Math.round(y.lineHeight * grown(l.size, y, l) * l.density); }

    // ---- UTF-8 to the string Java has, with where each byte went

    static final class Decoded { String s; int[] at; }
    /** `at[i]` is where byte `i` begins in the string, `at[n]` its length; bytes that are no UTF-8 become U+FFFD, as jvm.utf16 makes them. */
    static Decoded decode(byte[] b) {
        int n = b == null ? 0 : b.length;
        StringBuilder sb = new StringBuilder(n);
        int[] at = new int[n + 1];
        int i = 0;
        while (i < n) {
            int c = b[i] & 0xFF, cp, k;
            if (c < 0x80) { cp = c; k = 1; }
            else if (c >= 0xC2 && c < 0xE0 && i + 1 < n && cont(b[i + 1])) { cp = (c & 0x1F) << 6 | (b[i + 1] & 0x3F); k = 2; }
            else if (c >= 0xE0 && c < 0xF0 && i + 2 < n && cont(b[i + 1]) && cont(b[i + 2])) { cp = (c & 0x0F) << 12 | (b[i + 1] & 0x3F) << 6 | (b[i + 2] & 0x3F); k = 3; }
            else if (c >= 0xF0 && c < 0xF5 && i + 3 < n && cont(b[i + 1]) && cont(b[i + 2]) && cont(b[i + 3])) {
                cp = (c & 0x07) << 18 | (b[i + 1] & 0x3F) << 12 | (b[i + 2] & 0x3F) << 6 | (b[i + 3] & 0x3F); k = 4;
            } else { cp = 0xFFFD; k = 1; }
            for (int j = 0; j < k; j++) at[i + j] = sb.length();
            sb.appendCodePoint(cp);
            i += k;
        }
        at[n] = sb.length();
        Decoded d = new Decoded();
        d.s = sb.toString();
        d.at = at;
        return d;
    }
    private static boolean cont(byte b) { return (b & 0xC0) == 0x80; }

    /** UTF-8 bytes of the first `chars` UTF-16 units of `s`. */
    static int bytesBefore(CharSequence s, int chars) {
        int n = 0, end = Math.min(chars, s.length());
        for (int i = 0; i < end; i++) {
            char c = s.charAt(i);
            if (c < 0x80) n += 1;
            else if (c < 0x800) n += 2;
            else if (Character.isHighSurrogate(c) && i + 1 < end && Character.isLowSurrogate(s.charAt(i + 1))) { n += 4; i++; }
            else n += 3;
        }
        return n;
    }
    /** The UTF-16 place of byte `bytes` of `s`, never inside a character. */
    static int charsAt(CharSequence s, int bytes) {
        int n = 0, i = 0;
        while (i < s.length()) {
            char c = s.charAt(i);
            int k = c < 0x80 ? 1 : c < 0x800 ? 2 : Character.isHighSurrogate(c) && i + 1 < s.length() && Character.isLowSurrogate(s.charAt(i + 1)) ? 4 : 3;
            if (n + k > bytes) break;
            n += k;
            i += k == 4 ? 2 : 1;
        }
        return i;
    }
    static byte[] utf8(CharSequence s) { return s.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8); }

    // ---- Spans

    /** The font of a run: its face, size, spacing and the font's features. */
    static final class Face extends MetricAffectingSpan {
        final android.graphics.Typeface face; final float size, spacingPx; final String features;
        Face(android.graphics.Typeface face, float size, float spacingPx, String features) { this.face = face; this.size = size; this.spacingPx = spacingPx; this.features = features; }
        @Override public void updateMeasureState(TextPaint p) { apply(p); }
        @Override public void updateDrawState(TextPaint p) { apply(p); }
        private void apply(TextPaint p) {
            if (face != null) p.setTypeface(face);
            if (size > 0) p.setTextSize(size);
            if (!Float.isNaN(spacingPx)) p.setLetterSpacing(p.getTextSize() > 0 ? spacingPx / p.getTextSize() : 0);
            if (features != null) p.setFontFeatureSettings(features);
        }
    }
    /** Letters above the line or below it; the line grows to hold them where they went. */
    static final class Rise extends MetricAffectingSpan implements LineHeightSpan {
        final int px, ascent, descent;
        Rise(int px, int ascent, int descent) { this.px = px; this.ascent = ascent; this.descent = descent; }
        @Override public void updateMeasureState(TextPaint p) { p.baselineShift -= px; }
        @Override public void updateDrawState(TextPaint p) { p.baselineShift -= px; }
        @Override public void chooseHeight(CharSequence text, int start, int end, int spanstartv, int v, Paint.FontMetricsInt fm) {
            if (text instanceof Spanned && (((Spanned) text).getSpanEnd(this) <= start || ((Spanned) text).getSpanStart(this) >= end)) return;
            fm.ascent = Math.min(fm.ascent, ascent - px); fm.top = Math.min(fm.top, fm.ascent);
            fm.descent = Math.max(fm.descent, descent - px); fm.bottom = Math.max(fm.bottom, fm.descent);
        }
    }
    /** Every line `px` tall with the text's own letters in the middle, as on Apple; taller where views among the words need it. */
    static final class LineHeight implements LineHeightSpan {
        final int px, above;
        LineHeight(int px, Paint.FontMetricsInt own) { this.px = px; above = Math.round((px - own.ascent - own.descent) / 2f); }
        @Override public void chooseHeight(CharSequence text, int start, int end, int spanstartv, int v, Paint.FontMetricsInt fm) {
            int up = above, down = px - above;
            if (text instanceof Spanned) for (Room r : ((Spanned) text).getSpans(start, end, Room.class)) { up = Math.max(up, r.low + r.h); down = Math.max(down, -r.low); }
            fm.ascent = -up; fm.descent = down;
            fm.top = fm.ascent; fm.bottom = fm.descent;
        }
    }
    /** A box behind letters, as tall as their font: `VeinText` draws it. */
    static final class Box { final int light, dark; final float radius; Box(int l, int d, float r) { light = l; dark = d; radius = r; } }
    /** A line under or through letters: `VeinText` draws it, of any style, color and thickness. 0 colors are the letters'. */
    static final class Rule { final boolean through; final int style, light, dark; final float width, gap; Rule(boolean through, int style, int l, int d, float w, float g) { this.through = through; this.style = style; light = l; dark = d; width = w; gap = g; } }
    static final class Link { final String name; Link(String n) { name = n; } }
    /** A color for both looks, which `recolor` swaps. */
    static final class Ink extends ForegroundColorSpan { final int light, dark; Ink(int l, int d, boolean dark) { super(dark ? d : l); light = l; this.dark = d; } }

    /** The room of a view among the words: Blood lays the view out there, by `place`. */
    static final class Room extends ReplacementSpan {
        final int n, w, h, low; final String copy;
        Room(int n, int w, int h, int low, String copy) { this.n = n; this.w = w; this.h = h; this.low = low; this.copy = copy; }
        @Override public int getSize(Paint p, CharSequence text, int start, int end, Paint.FontMetricsInt fm) {
            if (fm != null) {
                int top = -(low + h), bottom = -low;
                fm.ascent = Math.min(fm.ascent, top); fm.top = Math.min(fm.top, fm.ascent);
                fm.descent = Math.max(fm.descent, bottom); fm.bottom = Math.max(fm.bottom, fm.descent);
            }
            return w;
        }
        @Override public void draw(Canvas c, CharSequence text, int start, int end, float x, int top, int y, int bottom, Paint p) {}
    }
    /** A picture in the line, centered on the letters; it is drawn once `VeinTextPictures` has it. */
    static final class Picture extends ReplacementSpan {
        final VeinTextPictures.Src src; final int w, h, rise;
        Picture(VeinTextPictures.Src src, int w, int h, int rise) { this.src = src; this.w = w; this.h = h; this.rise = rise; }
        @Override public int getSize(Paint p, CharSequence text, int start, int end, Paint.FontMetricsInt fm) {
            if (fm != null) {
                fm.ascent = Math.min(fm.ascent, -(rise + h)); fm.top = Math.min(fm.top, fm.ascent);
                fm.descent = Math.max(fm.descent, -rise); fm.bottom = Math.max(fm.bottom, fm.descent);
            }
            return w;
        }
        @Override public void draw(Canvas c, CharSequence text, int start, int end, float x, int top, int y, int bottom, Paint p) {
            Drawable d = VeinTextPictures.drawable(src, w, h);
            if (d == null) return;
            int t = y - rise - h;
            d.setBounds(Math.round(x), t, Math.round(x) + w, t + h);
            d.draw(c);
        }
    }

    // ---- A text set

    /** A text made into spans, with what draws and lays it out. */
    static final class Words {
        SpannableString text;
        TextPaint paint;
        Type type;
        Look look;
        Layout.Alignment align = Layout.Alignment.ALIGN_NORMAL;
        TextDirectionHeuristic dir = TextDirectionHeuristics.FIRSTSTRONG_LTR;
        TextUtils.TruncateAt cut = TextUtils.TruncateAt.END;
        boolean justify, linked, ruled, boxed, viewed;
        int lines;

        /** The words from `a` to `b` as copying takes them: a view among them as the words it stands for. */
        String copied(int a, int b) {
            int from = Math.max(0, Math.min(a, b)), to = Math.min(text.length(), Math.max(a, b));
            StringBuilder out = new StringBuilder();
            int i = from;
            while (i < to) {
                Room[] rooms = text.getSpans(i, i + 1, Room.class);
                Picture[] pics = text.getSpans(i, i + 1, Picture.class);
                if (rooms.length > 0 && text.getSpanStart(rooms[0]) == i) { out.append(rooms[0].copy); i = Math.max(i + 1, text.getSpanEnd(rooms[0])); continue; }
                if (pics.length > 0 && text.getSpanStart(pics[0]) == i) { i = Math.max(i + 1, text.getSpanEnd(pics[0])); continue; }
                out.append(text.charAt(i));
                i++;
            }
            return out.toString();
        }
        /** Each color again, for the other look. */
        void recolor(boolean dark) {
            look.dark = dark;
            paint.setColor(look.fg());
            if (type != null && (type.shadowL != 0 || type.shadowD != 0)) shadow(paint, type, look);
            for (Ink k : text.getSpans(0, text.length(), Ink.class)) {
                int s = text.getSpanStart(k), e = text.getSpanEnd(k), f = text.getSpanFlags(k);
                text.removeSpan(k);
                text.setSpan(new Ink(k.light, k.dark, dark), s, e, f);
            }
        }
    }

    static String features(int flags) {
        StringBuilder f = new StringBuilder();
        if ((flags & T_TABULAR) != 0) f.append("'tnum',");
        if ((flags & T_OLD_DIGITS) != 0) f.append("'onum',");
        if ((flags & T_SMALL_CAPS) != 0) f.append("'smcp',");
        return f.length() == 0 ? null : f.substring(0, f.length() - 1);
    }
    private static void shadow(TextPaint p, Type y, Look l) {
        int c = pick(y.shadowL, y.shadowD, l.dark);
        if (c == 0) { p.clearShadowLayer(); return; }
        p.setShadowLayer(Math.max(0.01f, y.blur * l.density), y.sx * l.density, y.sy * l.density, c);
    }

    /** The paint of a whole text: its face, size, color, spacing, features and shadow. */
    static TextPaint paint(Type y, Look l) {
        TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        p.density = l.density;
        float size = px(l.size, y, l);
        p.setTextSize(size);
        boolean italic = y != null && (y.flags & T_ITALIC) != 0;
        p.setTypeface(VeinTextFonts.face(y == null ? "" : y.family, l.weight, italic, l.mono));
        p.setColor(l.fg());
        if (y != null) {
            if (y.spacing != 0 && size > 0) p.setLetterSpacing(y.spacing * y.scale * l.density / size);
            String f = features(y.flags);
            if (f != null) p.setFontFeatureSettings(f);
            shadow(p, y, l);
        }
        return p;
    }

    /** 0 start, 1 center, 2 end; 3 left, 4 center, 5 right, the sides themselves; in a paragraph that runs `rtl`. */
    static Layout.Alignment alignment(int align, boolean rtl) {
        switch (align) {
            case 1: case 4: return Layout.Alignment.ALIGN_CENTER;
            case 2: return Layout.Alignment.ALIGN_OPPOSITE;
            case 3: return rtl ? Layout.Alignment.ALIGN_OPPOSITE : Layout.Alignment.ALIGN_NORMAL;
            case 5: return rtl ? Layout.Alignment.ALIGN_NORMAL : Layout.Alignment.ALIGN_OPPOSITE;
            default: return Layout.Alignment.ALIGN_NORMAL;
        }
    }
    static TextDirectionHeuristic direction(Type y) {
        if (y != null && y.reading == 1) return TextDirectionHeuristics.LTR;
        if (y != null && y.reading == 2) return TextDirectionHeuristics.RTL;
        return TextDirectionHeuristics.FIRSTSTRONG_LTR;
    }

    static String lettered(String s, int how) {
        if (how == 1) return s.toUpperCase(Locale.getDefault());
        if (how == 2) return s.toLowerCase(Locale.getDefault());
        if (how != 3) return s;
        StringBuilder out = new StringBuilder(s.length());
        boolean start = true;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            out.append(start ? Character.toTitleCase(c) : Character.toLowerCase(c));
            start = !Character.isLetterOrDigit(c) && c != '\'';
        }
        return out.toString();
    }

    /**
     * The words of `text`, with `data`: the runs when the `Type` says so, else the bolder spans of plain text (28 bytes
     * each: where, how long, colors of the letters and behind them, the weight with 0x8000 for italic). `slot` hears
     * of pictures that load.
     */
    static Words build(byte[] text, byte[] data, Type y, Look l, int slot) {
        Decoded d = decode(text);
        String s = d.s;
        if (y != null && y.letters != 0) {
            String t = lettered(s, y.letters);
            if (t.length() == s.length()) s = t;
        }
        Words w = new Words();
        w.type = y;
        w.look = l;
        w.lines = l.lines;
        w.text = new SpannableString(s);
        w.paint = paint(y, l);
        w.dir = direction(y);
        boolean rtl = w.dir.isRtl(s, 0, s.length());
        w.justify = y != null && (y.flags & T_JUSTIFY) != 0;
        w.align = alignment(l.align, rtl);
        int cut = y == null ? 0 : y.cut;
        w.cut = cut == 3 ? null : l.lines == 1 && cut == 1 ? TextUtils.TruncateAt.START : l.lines == 1 && cut == 2 ? TextUtils.TruncateAt.MIDDLE : TextUtils.TruncateAt.END;
        int n = s.length();
        int all = Spanned.SPAN_INCLUSIVE_INCLUSIVE;
        float scale = y == null ? 1 : y.scale;
        if (y != null) {
            int line = linePx(y, l);
            if (line > 0) w.text.setSpan(new LineHeight(line, w.paint.getFontMetricsInt()), 0, n, all);
            if (y.under > 0 && y.under < 6) { w.text.setSpan(new Rule(false, y.under, y.ruleL, y.ruleD, y.underW * scale * l.density, y.underGap * scale * l.density), 0, n, all); w.ruled = true; }
            if (y.through > 0 && y.through < 6) { w.text.setSpan(new Rule(true, y.through, y.ruleL, y.ruleD, 0, 0), 0, n, all); w.ruled = true; }
        }
        In r = new In(data);
        if (y != null && (y.flags & T_RUNS) != 0) runs(w, r, d, y, l, slot);
        else spans(w, r, d, l);
        return w;
    }
    private static int range(Decoded d, int at, int len, int[] out) {
        int n = d.at.length - 1;
        if (at < 0 || len <= 0 || at + len > n || at + len < 0) return 0;
        out[0] = d.at[at];
        out[1] = d.at[at + len];
        return out[1] - out[0];
    }
    private static void spans(Words w, In r, Decoded d, Look l) {
        int[] g = new int[2];
        int x = Spanned.SPAN_EXCLUSIVE_EXCLUSIVE;
        while (r.at + 28 <= r.end) {
            int at = r.u32(), len = r.u32(), fgL = r.u32(), fgD = r.u32(), bgL = r.u32(), bgD = r.u32(), look = r.u32();
            if (range(d, at, len, g) == 0) continue;
            if (fgL != 0 || fgD != 0) w.text.setSpan(new Ink(fgL, fgD, l.dark), g[0], g[1], x);
            if (bgL != 0 || bgD != 0) { w.text.setSpan(new Box(bgL, bgD, 0), g[0], g[1], x); w.boxed = true; }
            if (look != 0) {
                boolean italic = (look & 0x8000) != 0;
                int weight = (look & 0x7FFF) != 0 ? look & 0x7FFF : l.weight;
                w.text.setSpan(new Face(VeinTextFonts.face("", weight, italic, l.mono), 0, Float.NaN, null), g[0], g[1], x);
            }
        }
    }
    private static void runs(Words w, In r, Decoded d, Type y, Look l, int slot) {
        int[] g = new int[2];
        int x = Spanned.SPAN_EXCLUSIVE_EXCLUSIVE;
        float scale = y.scale, dp = l.density, grows = grown(l.size, y, l);
        Paint.FontMetricsInt base = w.paint.getFontMetricsInt();
        Rect xb = new Rect();
        w.paint.getTextBounds("x", 0, 1, xb);
        int xHeight = xb.height();
        float size = w.paint.getTextSize();
        while (r.more()) {
            int at = r.u32(), len = r.u32(), fgL = r.u32(), fgD = r.u32(), bgL = r.u32(), bgD = r.u32();
            float radius = r.f32(), rsize = r.f32();
            int weight = r.u32(), flags = r.u32();
            float spacing = r.f32();
            int under = r.u32(), through = r.u32(), ruleL = r.u32(), ruleD = r.u32();
            String family = r.str(), link = r.str();
            float rise = (flags & T_RISE) != 0 ? r.f32() : 0;
            VeinTextPictures.Src pic = null;
            float pw = 0, ph = 0;
            if ((flags & T_PICTURE) != 0) {
                pic = VeinTextPictures.Src.read(r, slot);
                pw = r.f32(); ph = r.f32(); r.u32();
            }
            int sits = 0; String copy = ""; float vw = 0, vh = 0, vbase = -1;
            if ((flags & T_VIEW) != 0) { sits = r.u32(); copy = r.str(); vw = r.f32(); vh = r.f32(); vbase = r.f32(); }
            float uw = 0, ug = 0;
            if ((flags & T_UNDER) != 0) { uw = r.f32(); ug = r.f32(); }
            if (range(d, at, len, g) == 0) continue;
            int own = flags & ~(T_RISE | T_PICTURE | T_UNDER | T_VIEW);
            if ((flags & T_VIEW) != 0) {
                int vwp = Math.round(vw * dp), vhp = Math.round(vh * dp);
                int low;
                if (sits == 1) low = -base.ascent - vhp;
                else if (sits == 2) low = -base.descent;
                else if (sits == 3) low = (xHeight - vhp) / 2;
                else low = vbase >= 0 ? Math.round(vbase * dp) - vhp : 0;
                w.text.setSpan(new Room(count(w.text, Room.class), vwp, vhp, low, copy), g[0], g[1], x);
                w.viewed = true;
                continue;
            }
            boolean named = !family.isEmpty();
            if (rsize > 0 || weight != 0 || own != 0 || named) {
                int allFlags = own | y.flags;
                String fams = named ? family : (allFlags & T_MONO) != 0 ? "" : y.family;
                android.graphics.Typeface face = VeinTextFonts.face(fams, weight != 0 ? weight : l.weight, (allFlags & T_ITALIC) != 0, (allFlags & T_MONO) != 0 || l.mono && !named);
                w.text.setSpan(new Face(face, rsize > 0 ? rsize * grows * dp : 0, spacing != 0 ? spacing * grows * dp : Float.NaN, features(allFlags)), g[0], g[1], x);
            } else if (spacing != 0) {
                w.text.setSpan(new Face(null, 0, spacing * grows * dp, null), g[0], g[1], x);
            }
            if (fgL != 0 || fgD != 0) w.text.setSpan(new Ink(fgL, fgD, l.dark), g[0], g[1], x);
            if (bgL != 0 || bgD != 0) { w.text.setSpan(new Box(bgL, bgD, radius * dp), g[0], g[1], x); w.boxed = true; }
            if (under > 0 && under < 6) { clear(w.text, g, false); w.text.setSpan(new Rule(false, under, ruleL, ruleD, uw * scale * dp, ug * scale * dp), g[0], g[1], x); w.ruled = true; }
            if (through > 0 && through < 6) { clear(w.text, g, true); w.text.setSpan(new Rule(true, through, ruleL, ruleD, 0, 0), g[0], g[1], x); w.ruled = true; }
            if (rise != 0) {
                TextPaint tp = new TextPaint(w.paint);
                for (Face f : w.text.getSpans(g[0], g[1], Face.class)) f.updateMeasureState(tp);
                Paint.FontMetricsInt fm = tp.getFontMetricsInt();
                w.text.setSpan(new Rise(Math.round(rise * grows * dp), fm.ascent, fm.descent), g[0], g[1], x);
            }
            if (pic != null) {
                float rs = rsize > 0 ? rsize * grows * dp : size;
                int high = ph > 0 ? Math.round(ph * grows * dp) : Math.round(rs);
                int wide = pw > 0 ? Math.round(pw * grows * dp) : VeinTextPictures.wideFor(pic, high);
                w.text.setSpan(new Picture(pic, wide, high, Math.round((rs * 0.7f - high) / 2f)), g[0], g[1], x);
            }
            if (!link.isEmpty()) { w.text.setSpan(new Link(link), g[0], g[1], x); w.linked = true; }
        }
    }
    /** A run's own line under or through takes the place of the whole text's there. */
    private static void clear(SpannableString s, int[] g, boolean through) {
        for (Rule old : s.getSpans(g[0], g[1], Rule.class)) {
            if (old.through != through) continue;
            int a = s.getSpanStart(old), b = s.getSpanEnd(old), f = s.getSpanFlags(old);
            s.removeSpan(old);
            if (a < g[0]) s.setSpan(old, a, g[0], f);
            if (b > g[1]) s.setSpan(new Rule(old.through, old.style, old.light, old.dark, old.width, old.gap), g[1], b, f);
        }
    }
    private static int count(Spanned s, Class<?> k) { return s.getSpans(0, s.length(), k).length; }

    /** Lays the words out at `width` pixels, with at most `lines` lines (0: any). */
    static StaticLayout lay(Words w, int width, int lines) {
        CharSequence s = w.text;
        int wide = Math.max(1, width);
        // A StaticLayout keeps to its lines only when it puts in an ellipsis: one line that is clipped is laid out
        // wide enough not to break, and VeinText cuts it at its edge.
        int room = lines == 1 && w.cut == null ? Math.max(wide, (int) Math.ceil(Layout.getDesiredWidth(s, w.paint)) + 1) : wide;
        StaticLayout.Builder b = StaticLayout.Builder.obtain(s, 0, s.length(), w.paint, room)
            .setAlignment(w.align)
            .setTextDirection(w.dir)
            .setIncludePad(false)
            .setLineSpacing(0, 1)
            .setBreakStrategy(Layout.BREAK_STRATEGY_SIMPLE)
            .setHyphenationFrequency(Layout.HYPHENATION_FREQUENCY_NONE);
        if (w.justify && Build.VERSION.SDK_INT >= 26) b.setJustificationMode(Layout.JUSTIFICATION_MODE_INTER_WORD);
        if (lines > 0) {
            b.setMaxLines(lines);
            if (w.cut != null) b.setEllipsize(w.cut).setEllipsizedWidth(wide);
        }
        return b.build();
    }
    /** Whether the layout left words out. */
    static boolean cut(Layout l) {
        int n = l.getLineCount();
        if (n == 0) return false;
        return l.getEllipsisCount(n - 1) > 0 || l.getLineEnd(n - 1) < l.getText().length();
    }
    /** How tall its first `lines` lines are (0: all); more are there when they are clipped, not cut with an ellipsis. */
    static float high(Layout l, int lines) {
        int n = l.getLineCount();
        return lines > 0 && n > lines ? l.getLineBottom(lines - 1) : l.getHeight();
    }
    /** The widest line. */
    static float widest(Layout l) {
        float w = 0;
        for (int i = 0; i < l.getLineCount(); i++) w = Math.max(w, l.getLineWidth(i));
        return w;
    }

    private static Look look(float size, int weight, int mono, int lines, float density, float scale) {
        Look l = new Look();
        l.size = size; l.weight = weight; l.mono = mono != 0; l.lines = lines; l.density = density; l.textScale = scale;
        return l;
    }
    private static final byte[] SPACE = {' '};

    /** The width it takes at most `maxPx` wide; one line takes no more than its words. */
    static int width(Words w, float maxPx, int lines) {
        int max = (int) Math.min(Math.ceil(maxPx), 10000000);
        if (lines != 1) return max;
        return (int) Math.min(Math.ceil(Layout.getDesiredWidth(w.text, w.paint)) + 1, max);
    }

    /** `vein_host_measure` and `vein_host_measure_words`: width and height in pixels, as the bits of two floats, the width above. */
    static long measure(byte[] text, byte[] data, byte[] how, float size, int weight, int mono, float maxPx, int lines, float density, float scale) {
        boolean empty = text == null || text.length == 0;
        Words w = build(empty ? SPACE : text, data, Type.read(how), look(size, weight, mono, lines, density, scale), 0);
        StaticLayout l = lay(w, width(w, maxPx, lines), lines);
        float wide = empty ? 0 : widest(l);
        float high = high(l, lines);
        return ((long) Float.floatToIntBits(wide) << 32) | (Float.floatToIntBits(high) & 0xFFFFFFFFL);
    }
    /** `vein_host_measure_base`: how far under its top the first line stands, in pixels. */
    static float base(byte[] text, byte[] data, byte[] how, float size, int weight, int mono, float maxPx, int lines, float density, float scale) {
        boolean empty = text == null || text.length == 0;
        Words w = build(empty ? SPACE : text, data, Type.read(how), look(size, weight, mono, lines, density, scale), 0);
        StaticLayout l = lay(w, width(w, maxPx, lines), lines);
        return l.getLineCount() == 0 ? -w.paint.ascent() : l.getLineBaseline(0);
    }

    private static Words stood;
    private static StaticLayout stoodLayout;
    /** `vein_host_stand`: sets the text whose views `place` tells of, at its final size in pixels. */
    static void stand(byte[] text, byte[] data, byte[] how, float size, int weight, int mono, int align, int lines, float wPx, float hPx, float density, float scale) {
        Look l = look(size, weight, mono, lines, density, scale);
        l.align = align;
        stood = build(text, data, Type.read(how), l, 0);
        stoodLayout = lay(stood, (int) Math.ceil(wPx), lines);
    }
    /** `vein_host_place`: the upper left corner of view `n` of the text `stand` set, in pixels. */
    static long place(int n) {
        float[] p = corner(stood, stoodLayout, n);
        return ((long) Float.floatToIntBits(p[0]) << 32) | (Float.floatToIntBits(p[1]) & 0xFFFFFFFFL);
    }
    /** Where view `n` among the words of `w`, laid out as `l`, has its upper left corner. */
    static float[] corner(Words w, Layout l, int n) {
        if (w == null || l == null) return new float[] {0, 0};
        for (Room r : w.text.getSpans(0, w.text.length(), Room.class)) {
            if (r.n != n) continue;
            int c = w.text.getSpanStart(r);
            int line = l.getLineForOffset(c);
            float x = l.getPrimaryHorizontal(c);
            if (l.isRtlCharAt(c)) x -= r.w;
            float y = l.getLineBaseline(line) - r.low - r.h;
            return new float[] {x, y};
        }
        return new float[] {0, 0};
    }
}
