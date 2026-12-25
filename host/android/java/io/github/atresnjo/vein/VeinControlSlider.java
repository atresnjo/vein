package io.github.atresnjo.vein;

import android.content.Context;
import android.content.res.ColorStateList;
import android.view.View;
import android.widget.SeekBar;

/** The system's slider, a `SeekBar`, whose whole steps stand for the app's numbers. */
public final class VeinControlSlider extends VeinControl {
    private static final int FINE = 10000;
    private float value, min, max = 1, step;
    private boolean off, held;

    private VeinControlSlider(Context c, int slot) { super(c, slot); }
    public static View make(int mode, int slot) {
        VeinControlSlider v = new VeinControlSlider(Vein.context, slot);
        v.ready();
        return v;
    }
    /** slider_args. */
    public void set(float value, float min, float max, float step, boolean off, int tintLight, int tintDark) {
        this.value = value; this.min = min; this.max = max; this.step = step; this.off = off;
        tint(tintLight, tintDark);
        again();
    }

    private int steps() { return step > 0 && max > min ? (int) Math.max(1, Math.min(1000000, Math.floor((max - min) / step + 1e-3))) : FINE; }
    private float valueAt(int at) { return step > 0 ? Math.min(max, min + at * step) : min + (max - min) * at / FINE; }

    @Override View build(Context c) {
        SeekBar s = new SeekBar(c);
        held = false;
        s.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar b, int at, boolean user) {
                if (!user || quiet) return;
                say(at, !held); // keys and TalkBack move it without a press
                if (!held) hush(VeinControlSlider.this::show);
            }
            @Override public void onStartTrackingTouch(SeekBar b) { held = true; }
            @Override public void onStopTrackingTouch(SeekBar b) { held = false; say(b.getProgress(), true); hush(VeinControlSlider.this::show); }
        });
        return s;
    }
    private void say(int at, boolean done) { emit(ON_SLIDE, valueAt(at), words(done ? 1 : 0)); }

    @Override int drags(float x, float y) { return off ? 0 : 1; }
    @Override void show() {
        SeekBar s = (SeekBar) inner;
        int n = steps();
        if (s.getMax() != n) s.setMax(n);
        s.setEnabled(!off);
        int tint = tint();
        if (tint != 0) { ColorStateList l = ColorStateList.valueOf(off ? alpha(tint, 0.38f) : tint); s.setProgressTintList(l); s.setThumbTintList(l); }
        if (held) return; // the finger has it until it lifts
        float at = max > min ? (value - min) / (step > 0 ? step : (max - min) / FINE) : 0;
        s.setProgress(Math.max(0, Math.min(n, Math.round(at))));
    }

    @Override long fit(int maxW) {
        long natural = super.fit(maxW);
        return pack(Math.min(px(240), maxW), Math.max(px(32), Float.intBitsToFloat((int) natural)));
    }
}
