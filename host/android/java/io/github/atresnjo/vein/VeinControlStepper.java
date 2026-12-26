package io.github.atresnjo.vein;

import android.content.Context;
import android.view.Gravity;
import android.view.View;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;

/** A stepper, which Android has none of: two of its buttons, minus and plus, in one pill. Holding one repeats. */
public final class VeinControlStepper extends VeinControl {
    private float value, min, max = 100, step = 1;
    private boolean wraps, off;
    private ImageButton less, more;

    private VeinControlStepper(Context c, int slot) { super(c, slot); }
    public static View make(int mode, int slot) {
        VeinControlStepper v = new VeinControlStepper(Vein.context, slot);
        v.ready();
        return v;
    }
    /** stepper_args. */
    public void set(float value, float min, float max, float step, boolean wraps, boolean off, int tintLight, int tintDark) {
        this.value = value; this.min = Math.min(min, max); this.max = Math.max(min, max); this.step = step > 0 ? step : 1; this.wraps = wraps; this.off = off;
        tint(tintLight, tintDark);
        again();
    }

    @Override View build(Context c) {
        LinearLayout row = new LinearLayout(c);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setBackground(round(alpha(label(c), 0.08f), px(20)));
        row.setClipToOutline(true);
        less = button(c, -1);
        more = button(c, 1);
        row.addView(less, new LinearLayout.LayoutParams(px(48), LinearLayout.LayoutParams.MATCH_PARENT, 1));
        View line = new View(c);
        line.setBackgroundColor(alpha(label(c), 0.2f));
        row.addView(line, new LinearLayout.LayoutParams(Math.max(1, px(1)), px(20)));
        row.addView(more, new LinearLayout.LayoutParams(px(48), LinearLayout.LayoutParams.MATCH_PARENT, 1));
        return row;
    }
    private ImageButton button(Context c, int by) {
        ImageButton b = new ImageButton(c, null, 0, 0);
        b.setBackground(attrDrawable(c, android.R.attr.selectableItemBackground));
        b.setScaleType(ImageView.ScaleType.CENTER);
        b.setMinimumHeight(px(40));
        b.setContentDescription(VeinAccessWords.word(by < 0 ? VeinAccessWords.DECREMENT : VeinAccessWords.INCREMENT));
        b.setOnClickListener(v -> step(by));
        b.setOnLongClickListener(v -> { repeat(b, by); return true; });
        return b;
    }
    private void repeat(ImageButton b, int by) {
        if (!b.isPressed() || !b.isEnabled() || !b.isAttachedToWindow()) return;
        step(by);
        Vein.main.postDelayed(() -> repeat(b, by), 100);
    }
    private void step(int by) {
        float to = value + by * step;
        if (to > max) to = wraps ? min : max;
        if (to < min) to = wraps ? max : min;
        if (to == value) return;
        emit(ON_VALUE, to, null);
        hush(this::show);
    }

    @Override void show() {
        boolean on = !off && max > min;
        mark(less, "minus", on && (wraps || value > min));
        mark(more, "plus", on && (wraps || value < max));
    }
    private void mark(ImageButton b, String name, boolean on) {
        int k = tint() != 0 ? tint() : label(b.getContext());
        b.setEnabled(on);
        b.setImageDrawable(symbol(b.getContext(), name, dp(20), on ? k : alpha(k, 0.38f)));
    }
}
