package io.github.atresnjo.vein;

import android.content.Context;
import android.os.Build;
import android.view.View;
import android.view.ViewGroup;
import android.widget.NumberPicker;

/** A wheel to pick one of a list from: the system's `NumberPicker` with the titles in place of numbers. */
public final class VeinControlWheel extends VeinControl {
    private int at;
    private boolean off;

    private VeinControlWheel(Context c, int slot) { super(c, slot); }
    public static View make(int mode, int slot) {
        VeinControlWheel v = new VeinControlWheel(Vein.context, slot);
        v.ready();
        return v;
    }
    /** What wheel's arguments say, after its titles. */
    public void set(int at, boolean off, int tintLight, int tintDark) {
        this.at = at; this.off = off;
        tint(tintLight, tintDark);
        again();
    }

    /** Hears where a wheel stopped. */
    interface Stopped { void at(int i); }
    /** A wheel that says where it stands once it stands still: turned by a finger, by a press on a neighbour or by TalkBack. */
    static NumberPicker wheel(Context c, Stopped then) {
        NumberPicker p = new NumberPicker(c);
        p.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        final int[] state = { NumberPicker.OnScrollListener.SCROLL_STATE_IDLE };
        final boolean[] moved = { false };
        final Runnable still = () -> { if (moved[0] && state[0] == NumberPicker.OnScrollListener.SCROLL_STATE_IDLE) { moved[0] = false; then.at(p.getValue()); } };
        p.setOnValueChangedListener((x, was, now) -> { moved[0] = true; p.removeCallbacks(still); p.postDelayed(still, 300); });
        p.setOnScrollListener((x, s) -> { state[0] = s; if (s == NumberPicker.OnScrollListener.SCROLL_STATE_IDLE) { p.removeCallbacks(still); p.post(still); } });
        return p;
    }
    /** Shows `titles` with the one at `at` in the middle. */
    static void fill(NumberPicker p, String[] titles, int at) {
        int last = Math.max(0, titles.length - 1);
        if (!java.util.Arrays.equals(p.getDisplayedValues(), titles)) {
            // The picker reads past a shorter list while its range is the old one.
            p.setDisplayedValues(null);
            p.setMinValue(0);
            p.setMaxValue(last);
            p.setDisplayedValues(titles.length == 0 ? new String[] { "" } : titles);
            p.setWrapSelectorWheel(false);
        }
        if (at >= 0 && at <= last && p.getValue() != at) p.setValue(at);
    }

    @Override View build(Context c) { return wheel(c, i -> { emit(ON_CHOOSE, i, null); hush(this::show); }); }

    @Override int drags(float x, float y) { return off ? 0 : 2; }
    @Override void show() {
        NumberPicker p = (NumberPicker) inner;
        String[] titles = new String[items.size()];
        for (int i = 0; i < titles.length; i++) titles[i] = items.get(i).text;
        fill(p, titles, at);
        p.setEnabled(!off);
        p.setAlpha(off ? 0.38f : 1);
        if (tint() != 0 && Build.VERSION.SDK_INT >= 29) p.setTextColor(tint());
    }
    @Override long fit(int maxW) { return pack(Math.min(px(320), maxW), px(180)); }
}
