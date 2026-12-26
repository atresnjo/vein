package io.github.atresnjo.vein;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.text.Layout;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextPaint;
import android.text.style.AlignmentSpan;
import android.text.style.LeadingMarginSpan;
import android.text.style.LineHeightSpan;
import android.text.style.MetricAffectingSpan;
import android.text.style.ReplacementSpan;
import android.text.style.TabStopSpan;
import java.util.ArrayList;

/**
 * How the rich text editor's text looks, as spans on its `Editable`: a `Line` over each paragraph (block) with its
 * room, insets, marker, bars, boxes and the color behind code; a `Run` over letters that look the same; a `Spot` where
 * an atom stands, as words or as room for a view of the app's. `block` reads one paragraph as base/rich_view.blood
 * writes it (`rich_put_block`). Sizes here are pixels.
 */
final class VeinRichEditStyle {
    private VeinRichEditStyle() {}

    static final int LINE_CODE = 1, LINE_RULE = 2, LINE_SOLID = 4, LINE_TASK = 8, LINE_CHECKED = 16, LINE_JUSTIFIED = 32, LINE_HEADING = 64;
    static final int R_ITALIC = 1, R_MONO = 2, R_UNDER = 4, R_STRIKE = 8, R_SUB = 16, R_SUPER = 32, R_LINK = 64, R_FAMILY = 128, R_WORDS = 256, R_VIEW = 512;
    /** Between a marker and its text, in points. */
    static final float BESIDE = 7f;
    /** The room around code, in points: above and below it, and at its sides. */
    static final float CODE_ROOM = 7f, CODE_SIDE = 10f;

    static float px(float points) { return points * VeinRich.density(); }

    /** A box of the app's around paragraphs, as one of its paragraphs has it. */
    static final class Box {
        int number;
        boolean first, last;
        float place, end, over, under;
        VeinRich.Pair back, bar;
    }

    /** The look of a run of letters. */
    static final class Run extends MetricAffectingSpan {
        int flags, weight;
        float size;
        VeinRich.Pair fg = new VeinRich.Pair(), bg = new VeinRich.Pair();
        String link, title, family;
        Typeface face;
        boolean slants;
        int fgArgb, bgArgb;

        void resolve() {
            fgArgb = fg.clear() ? VeinRich.color(1, 1) : fg.argb();
            bgArgb = bg.argb();
        }
        float shown() { return (flags & (R_SUB | R_SUPER)) != 0 ? size * 0.72f : size; }
        void apply(TextPaint p, boolean draw) {
            p.setTypeface(face);
            p.setTextSize(shown());
            if (slants) p.setTextSkewX(-0.2f);
            if ((flags & R_SUPER) != 0) p.baselineShift -= Math.round(size * 0.35f);
            else if ((flags & R_SUB) != 0) p.baselineShift += Math.round(size * 0.15f);
            if (!draw) return;
            p.setColor(fgArgb);
            p.setUnderlineText((flags & R_UNDER) != 0 || link != null);
            p.setStrikeThruText((flags & R_STRIKE) != 0);
        }
        @Override public void updateMeasureState(TextPaint p) { apply(p, false); }
        @Override public void updateDrawState(TextPaint p) { apply(p, true); }
        /** How high its letters reach above and below the baseline, positive. */
        float ascent() { TextPaint p = paint(); return -p.getFontMetrics().ascent; }
        float descent() { TextPaint p = paint(); return p.getFontMetrics().descent; }
        TextPaint paint() { TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG); apply(p, true); return p; }
    }

    /**
     * Stands for an atom: its words in a rounded box of their own (a mention), room for the view of the app's with its
     * number (a picture, a table, a block of its own), or nothing (the line of a rule).
     */
    static final class Spot extends ReplacementSpan {
        int number;
        String words;
        Run look;
        /** The room of a view, its width and height. */
        float w = 1, h = 1;

        @Override public int getSize(Paint paint, CharSequence text, int start, int end, Paint.FontMetricsInt fm) {
            if (words != null && look != null) {
                TextPaint p = look.paint();
                if (fm != null) { Paint.FontMetricsInt m = p.getFontMetricsInt(); fm.ascent = m.ascent; fm.descent = m.descent; fm.top = m.top; fm.bottom = m.bottom; }
                return Math.round(p.measureText(words) + px(6));
            }
            if (fm != null && number != 0) { fm.ascent = fm.top = -Math.round(h); fm.descent = fm.bottom = 0; }
            return number != 0 ? Math.round(w) : 0;
        }
        @Override public void draw(Canvas c, CharSequence text, int start, int end, float x, int top, int y, int bottom, Paint paint) {
            if (words == null || look == null) return;
            TextPaint p = look.paint();
            Paint.FontMetrics m = p.getFontMetrics();
            if (look.bgArgb != 0) {
                Paint f = new Paint(Paint.ANTI_ALIAS_FLAG);
                f.setColor(look.bgArgb);
                float r = px(4);
                c.drawRoundRect(new RectF(x + px(1), y + m.ascent - px(1), x + p.measureText(words) + px(5), y + m.descent + px(1)), r, r, f);
            }
            p.setUnderlineText(false);
            c.drawText(words, x + px(3), y, p);
        }
    }

    /**
     * A paragraph's look, over all of its text and the line break after it: its insets, the room above and below it and
     * between its lines, and what the editor draws around it. Its letters' look is the `base` run's.
     */
    static class Line extends MetricAffectingSpan implements LeadingMarginSpan, LineHeightSpan {
        int flags, level, depth, align;
        float inset, tail, above, below, spacing;
        String marker;
        VeinRich.Pair markerColor = new VeinRich.Pair(), barColor = new VeinRich.Pair(), back = new VeinRich.Pair();
        float[] bars = new float[0];
        Box[] boxes = new Box[0];
        Run base;
        boolean rtl;

        boolean code() { return (flags & LINE_CODE) != 0; }
        @Override public void updateMeasureState(TextPaint p) {}
        @Override public void updateDrawState(TextPaint p) {}
        @Override public int getLeadingMargin(boolean first) { return Math.round(inset + (code() ? px(CODE_SIDE) : 0)); }
        @Override public void drawLeadingMargin(Canvas c, Paint p, int x, int dir, int top, int baseline, int bottom, CharSequence text, int start, int end, boolean first, Layout layout) {}
        /** What the last line brought, and what this gave it: Android may hand a line what was given to the one before. */
        private final int[] took = new int[4], gave = {1, 1, 1, 1};
        @Override public void chooseHeight(CharSequence text, int start, int end, int spanstartv, int lineHeight, Paint.FontMetricsInt fm) {
            if (!(text instanceof Spanned)) return;
            Spanned s = (Spanned) text;
            int a = s.getSpanStart(this), z = s.getSpanEnd(this);
            boolean first = start <= a, last = end >= z;
            if (fm.ascent == gave[0] && fm.descent == gave[1] && fm.top == gave[2] && fm.bottom == gave[3]) {
                fm.ascent = took[0]; fm.descent = took[1]; fm.top = took[2]; fm.bottom = took[3];
            }
            took[0] = fm.ascent; took[1] = fm.descent; took[2] = fm.top; took[3] = fm.bottom;
            // The line is as tall as its own letters and atoms, the paragraph's look the least: what Android brings also
            // holds the editor's own text size, the look typed with, which may be a heading's.
            int[] own = reach(s, start, end, base);
            fm.ascent = fm.top = own[0]; fm.descent = fm.bottom = own[1];
            float room = code() ? px(CODE_ROOM) : 0;
            if (first) { int add = Math.round(above + room); fm.ascent -= add; fm.top -= add; }
            int under = Math.round(last ? below + room : spacing);
            fm.descent += under; fm.bottom += under;
            gave[0] = fm.ascent; gave[1] = fm.descent; gave[2] = fm.top; gave[3] = fm.bottom;
        }
        /** How far the runs and atoms between `start` and `end` reach above (negative) and below the baseline, with `least` the least. */
        private static int[] reach(Spanned s, int start, int end, Run least) {
            int up = 0, down = 0;
            for (Run x : s.getSpans(start, end, Run.class)) {
                if (s.getSpanStart(x) >= end && end > start) continue;
                TextPaint p = x.paint();
                Paint.FontMetricsInt m = p.getFontMetricsInt();
                up = Math.min(up, m.ascent + p.baselineShift); down = Math.max(down, m.descent + p.baselineShift);
            }
            if (least != null) { Paint.FontMetricsInt m = least.paint().getFontMetricsInt(); up = Math.min(up, m.ascent); down = Math.max(down, m.descent); }
            for (Spot x : s.getSpans(start, end, Spot.class)) {
                if (x.words != null && x.look != null) { Paint.FontMetricsInt m = x.look.paint().getFontMetricsInt(); up = Math.min(up, m.ascent); down = Math.max(down, m.descent); }
                else if (x.number != 0) up = Math.min(up, -Math.round(x.h));
            }
            return new int[] {up, down};
        }
        boolean sameBoxes(Line o) {
            if (o == null || o.boxes.length != boxes.length) return false;
            for (int i = 0; i < boxes.length; i++) if (boxes[i].number != o.boxes[i].number) return false;
            return true;
        }
        boolean hasBar(float x) { for (float b : bars) if (Math.abs(b - x) < 0.5f) return true; return false; }
    }
    /** The alignment of a paragraph that has one. */
    static final class Align extends AlignmentSpan.Standard { Align(Layout.Alignment a) { super(a); } }
    /** A tab of code is four of its digits wide. */
    static final class Tabs extends TabStopSpan.Standard { Tabs(int w) { super(w); } }

    /** What spans of the editor's own a piece of text has, to take them out. */
    static final Class<?>[] OWN = { Line.class, Run.class, Spot.class, Align.class, Tabs.class };

    /** Finds the room the app's view for an atom has: its number to its size in pixels, or null. */
    interface Rooms { float[] room(int number); }

    /** Reads a run: its length in UTF-16 units goes to `length[0]`. */
    static Run run(VeinRich.In r, int[] length, Rooms rooms, ArrayList<Spot> spots) {
        Run x = new Run();
        int n = r.u32();
        if (length != null) length[0] = n;
        x.flags = r.u32();
        x.size = px(r.f32());
        x.weight = r.u32();
        x.fg = r.color();
        x.bg = r.color();
        if ((x.flags & R_LINK) != 0) { x.link = r.str(); x.title = r.str(); }
        if ((x.flags & R_FAMILY) != 0) x.family = r.str();
        boolean italic = (x.flags & R_ITALIC) != 0;
        x.face = VeinTextFonts.face(x.family == null ? "" : x.family, x.weight, italic, (x.flags & R_MONO) != 0);
        x.slants = italic && !VeinTextFonts.slants(x.face);
        x.resolve();
        if ((x.flags & (R_WORDS | R_VIEW)) != 0) {
            Spot s = new Spot();
            s.number = r.u32();
            if ((x.flags & R_WORDS) != 0) {
                String w = r.str();
                if (!w.isEmpty()) { s.words = w; s.look = x; }
            } else if (rooms != null) {
                float[] room = rooms.room(s.number);
                if (room != null) { s.w = room[0]; s.h = room[1]; }
            }
            if (spots != null) spots.add(s);
        }
        return x;
    }

    /** One paragraph read and put at the end of `out`, with its spans; answers its `Line`, whose `base` is how it looks without text. */
    static Line block(VeinRich.In r, SpannableStringBuilder out, Rooms rooms) {
        Line l = new Line();
        l.flags = r.u32(); l.level = r.u32(); l.align = r.u32();
        l.inset = px(r.f32()); l.tail = px(r.f32()); l.above = px(r.f32()); l.below = px(r.f32());
        float share = r.f32();
        l.markerColor = r.color();
        String mark = r.str();
        l.marker = mark.isEmpty() ? null : mark;
        l.depth = r.u32();
        int n = r.u32();
        l.barColor = r.color();
        l.bars = new float[Math.max(0, Math.min(n, 64))];
        for (int i = 0; i < n; i++) { float x = px(r.f32()); if (i < l.bars.length) l.bars[i] = x; }
        n = r.u32();
        ArrayList<Box> boxes = new ArrayList<>();
        for (int i = 0; i < n && r.more(); i++) {
            Box b = new Box();
            b.number = r.u32();
            int side = r.u32();
            b.first = (side & 1) != 0; b.last = (side & 2) != 0;
            b.place = px(r.f32()); b.end = px(r.f32()); b.over = px(r.f32()); b.under = px(r.f32());
            b.back = r.color(); b.bar = r.color();
            boxes.add(b);
        }
        l.boxes = boxes.toArray(new Box[0]);
        l.back = r.color();
        l.base = run(r, null, null, null);
        l.spacing = Math.max(0, share - 1) * l.base.size * 1.2f;
        String text = r.str();
        // A line break in a paragraph came as U+2028, which Android's layout does not break at.
        if (!l.code()) text = text.replace(' ', '\n');
        int from = out.length();
        out.append(text);
        l.rtl = rtl(text);
        out.setSpan(l.base, from, out.length(), Spanned.SPAN_EXCLUSIVE_INCLUSIVE);
        int runs = r.u32();
        int at = from;
        int[] length = new int[1];
        ArrayList<Spot> spots = new ArrayList<>();
        for (int i = 0; i < runs && r.more(); i++) {
            spots.clear();
            Run x = run(r, length, rooms, spots);
            int start = Math.max(at, from), stop = Math.min(at + length[0], out.length());
            if (stop > start) {
                out.setSpan(x, start, stop, Spanned.SPAN_EXCLUSIVE_INCLUSIVE);
                for (Spot s : spots) out.setSpan(s, start, stop, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            }
            at += length[0];
        }
        if ((l.flags & LINE_RULE) != 0 && out.length() > from) out.setSpan(new Spot(), from, from + 1, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        return l;
    }
    /** Puts a paragraph's `Line` and what goes with it over its text, `from` to `to` with the line break after it. */
    static void dress(SpannableStringBuilder out, Line l, int from, int to, boolean last) {
        int flags = last ? Spanned.SPAN_INCLUSIVE_INCLUSIVE : Spanned.SPAN_INCLUSIVE_EXCLUSIVE;
        out.setSpan(l, from, to, flags);
        Layout.Alignment a = l.align == 2 ? Layout.Alignment.ALIGN_CENTER : l.align == 3 ? (l.rtl ? Layout.Alignment.ALIGN_NORMAL : Layout.Alignment.ALIGN_OPPOSITE)
            : l.align == 1 && l.rtl ? Layout.Alignment.ALIGN_OPPOSITE : null;
        if (a != null) out.setSpan(new Align(a), from, to, flags);
        if (l.code()) {
            TextPaint p = l.base.paint();
            out.setSpan(new Tabs(Math.max(1, Math.round(4 * p.measureText("0")))), from, to, flags);
        }
    }

    /** Whether a text reads from right to left, by its first strong letter. */
    static boolean rtl(String s) {
        for (int i = 0; i < s.length(); ) {
            int c = s.codePointAt(i);
            byte d = Character.getDirectionality(c);
            if (d == Character.DIRECTIONALITY_LEFT_TO_RIGHT) return false;
            if (d == Character.DIRECTIONALITY_RIGHT_TO_LEFT || d == Character.DIRECTIONALITY_RIGHT_TO_LEFT_ARABIC) return true;
            i += Character.charCount(c);
        }
        return false;
    }
}
