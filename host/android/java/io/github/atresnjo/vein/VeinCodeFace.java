package io.github.atresnjo.vein;

import android.graphics.Paint;
import android.graphics.Typeface;
import android.text.TextPaint;

/**
 * A font of the code editor in its four styles (plain, bold, italic, both), with what Blood measures by: the advances
 * of the printable ASCII letters, of é and of a wide letter. Sizes are points: the editor draws on a canvas scaled to
 * points, so what is measured here is what is drawn.
 */
final class VeinCodeFace {
    final TextPaint[] paints = new TextPaint[4];
    final float[] advances = new float[97];
    final float space, ascent, descent, xHeight;
    final String name;
    final float size;

    VeinCodeFace(String name, float size) {
        this.name = name == null ? "" : name;
        this.size = size > 0 ? size : 13;
        for (int i = 0; i < 4; i++) {
            boolean bold = (i & 1) != 0, italic = (i & 2) != 0;
            Typeface t = this.name.isEmpty() ? VeinTextFonts.face("", bold ? 700 : 400, italic, true) : VeinTextFonts.face(this.name, bold ? 700 : 400, italic, false);
            TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
            p.setTypeface(t);
            p.setTextSize(this.size);
            p.setFontFeatureSettings("'liga' 0, 'clig' 0, 'calt' 0");
            if (italic && (t == null || !t.isItalic())) p.setTextSkewX(-0.2f);
            if (bold && (t == null || t.getWeight() < 600)) p.setFakeBoldText(true);
            paints[i] = p;
        }
        TextPaint plain = paints[0];
        for (int i = 0; i < 95; i++) advances[i] = plain.measureText(String.valueOf((char) (32 + i)));
        advances[95] = plain.measureText("é");
        advances[96] = plain.measureText("中");
        Paint.FontMetrics m = plain.getFontMetrics();
        ascent = -m.ascent;
        descent = m.descent;
        space = advances[0];
        android.graphics.Rect r = new android.graphics.Rect();
        plain.getTextBounds("x", 0, 1, r);
        xHeight = r.height() > 0 ? r.height() : this.size * 0.5f;
    }

    TextPaint paint(int style) { return paints[style & 3]; }
}
