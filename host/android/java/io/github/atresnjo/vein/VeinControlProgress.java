package io.github.atresnjo.vein;

import android.content.Context;
import android.content.res.ColorStateList;
import android.view.View;
import android.widget.ProgressBar;
import android.widget.RatingBar;

/**
 * How far something is: the system's bar, which runs without end while the amount is unknown, its spinner, and its
 * stars. A gauge is the bar in the color of its level, which the host picks.
 */
public final class VeinControlProgress extends VeinControl {
    static final int BAR = 0, SPINNER = 1, KIND = 2, STARS = 3;
    private static final int FINE = 10000;

    private int mode;
    /** The part that is done, 0 to 1, or below 0 when nobody knows. */
    private float part;
    private int size = 2, count = 5;
    private float value, min, max;
    private boolean editable;

    private VeinControlProgress(Context c, int mode, int slot) { super(c, slot); this.mode = mode; }
    public static View make(int mode, int slot) {
        VeinControlProgress v = new VeinControlProgress(Vein.context, mode, slot);
        v.ready();
        return v;
    }
    /** A bar or a spinner: the part done, below 0 for unknown or turning. */
    public void set(float part, int size, int tintLight, int tintDark) {
        this.part = part; this.size = size;
        become(mode == STARS ? BAR : mode, tintLight, tintDark);
    }
    /** Stars: `max` of them, `value` full. */
    public void stars(float value, float min, float max, boolean editable, int tintLight, int tintDark) {
        this.value = value; this.min = min; this.max = max; this.editable = editable;
        count = (int) Math.max(1, Math.min(20, max));
        become(STARS, tintLight, tintDark);
    }
    private void become(int as, int tintLight, int tintDark) {
        tint(tintLight, tintDark);
        if (as != mode) { mode = as; ready(); }
        again();
    }

    @Override View build(Context c) {
        if (mode == BAR) {
            ProgressBar b = new ProgressBar(c, null, android.R.attr.progressBarStyleHorizontal);
            b.setMax(FINE);
            return b;
        }
        if (mode != STARS) return new ProgressBar(c, null, android.R.attr.progressBarStyle);
        RatingBar r = new RatingBar(c, null, android.R.attr.ratingBarStyleIndicator);
        r.setOnRatingBarChangeListener((b, to, user) -> {
            if (!user || quiet) return;
            emit(ON_VALUE, Math.max(min, Math.min(max, to)), null);
            hush(this::show);
        });
        return r;
    }

    @Override void show() {
        int tint = tint();
        ColorStateList l = tint == 0 ? null : ColorStateList.valueOf(tint);
        ProgressBar b = (ProgressBar) inner;
        if (mode == STARS) {
            RatingBar r = (RatingBar) b;
            r.setNumStars(count);
            r.setStepSize(editable ? 1 : 0.5f);
            r.setIsIndicator(!editable);
            r.setRating(value);
            if (l != null) { r.setProgressTintList(l); r.setSecondaryProgressTintList(l); }
            return;
        }
        if (l != null) { b.setProgressTintList(l); b.setIndeterminateTintList(l); }
        if (mode == BAR) {
            b.setIndeterminate(part < 0);
            if (part >= 0) b.setProgress(Math.round(Math.min(1, part) * FINE));
        } else b.setVisibility(mode == KIND || part < 0 ? VISIBLE : INVISIBLE);
    }

    private static final float[] TURNS = { 16, 20, 24, 40, 48 };
    /** How wide a spinner is, in the room it has. */
    private int turn(int w, int h) { return mode == KIND ? Math.min(w, h) : Math.min(px(TURNS[Math.max(0, Math.min(4, size))]), Math.min(w, h)); }

    @Override void measureKid(View k, int w, int h) {
        int free = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
        if (mode == BAR) k.measure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY), free);
        else if (mode == STARS) k.measure(free, free);
        else { int d = MeasureSpec.makeMeasureSpec(turn(w, h), MeasureSpec.EXACTLY); k.measure(d, d); }
    }
    @Override void lay(int w, int h) {
        int iw = inner.getMeasuredWidth(), ih = inner.getMeasuredHeight(), y = (h - ih) / 2;
        int x = mode == STARS ? (getLayoutDirection() == LAYOUT_DIRECTION_RTL ? w - iw : 0) : (w - iw) / 2;
        inner.layout(x, y, x + iw, y + ih);
    }
    @Override long fit(int maxW) {
        if (mode == SPINNER || mode == KIND) { int d = turn(maxW, maxW); return pack(d, d); }
        measureKid(inner, Math.min(px(200), maxW), 0);
        return pack(inner.getMeasuredWidth(), inner.getMeasuredHeight());
    }
}
