package io.github.atresnjo.vein;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.InsetDrawable;
import android.view.View;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.RadioButton;
import android.widget.Switch;

/**
 * What is on or off: the system's checkbox, radio button and switch, and the plain switch of `View.switch`. A
 * checkbox that is mixed shows a dash, which Android's has no state for. A switch keeps the system's size, in the
 * middle of its frame; the small sizes are it scaled down.
 */
public final class VeinControlCheck extends VeinControl {
    static final int CHECKBOX = 0, RADIO = 1, SWITCH = 2, KIND = 3;
    static final int OFF = 0, ON = 1, MIXED = 2;

    final int mode;
    private int value, size = 2;
    private boolean off;
    private String label = "";
    private Drawable box;
    private ColorStateList ownMark, ownTrack;

    private VeinControlCheck(Context c, int mode, int slot) { super(c, slot); this.mode = mode; }
    public static View make(int mode, int slot) {
        VeinControlCheck v = new VeinControlCheck(Vein.context, mode, slot);
        v.ready();
        return v;
    }

    /** check_args. */
    public void set(int value, int size, boolean off, int tintLight, int tintDark, String label) {
        this.value = value; this.size = size; this.off = off; this.label = some(label);
        tint(tintLight, tintDark);
        again();
    }
    /** `View.switch`'s OP_VALUE. */
    public void flip(int value, boolean off) { this.value = value; this.off = off; again(); }

    private boolean isSwitch() { return mode == SWITCH || mode == KIND; }

    @Override View build(Context c) {
        CompoundButton b = mode == CHECKBOX ? new CheckBox(c) : mode == RADIO ? new RadioButton(c) : new Switch(c);
        if (b instanceof Switch) { ownMark = ((Switch) b).getThumbTintList(); ownTrack = ((Switch) b).getTrackTintList(); }
        else { box = b.getButtonDrawable(); ownMark = b.getButtonTintList(); }
        b.setOnCheckedChangeListener((x, on) -> asked());
        return b;
    }
    private void asked() {
        if (quiet) return;
        if (mode == KIND) tell(EV_TOGGLE, value == ON ? 0 : 1); else emit(ON_PRESS, value == ON ? 0 : 1, null);
        hush(this::show);
    }

    private static final float[] TEXT = { 12, 13, 14, 16, 18 }, SCALE = { 0.7f, 0.85f, 1, 1, 1 };
    private int at() { return Math.max(0, Math.min(4, size)); }

    @Override int drags(float x, float y) { return inner instanceof Switch && !off ? 1 : 0; }
    @Override void show() {
        CompoundButton b = (CompoundButton) inner;
        Context c = b.getContext();
        int tint = tint();
        b.setEnabled(!off);
        if (b instanceof Switch) {
            Switch s = (Switch) b;
            if (tint != 0) {
                s.setThumbTintList(states(night() ? tint : 0xFFFFFFFF, secondary(c)));
                s.setTrackTintList(states(night() ? alpha(tint, 0.5f) : tint, alpha(secondary(c), 0.5f)));
            } else if (s.getThumbTintList() != ownMark || s.getTrackTintList() != ownTrack) { s.setThumbTintList(ownMark); s.setTrackTintList(ownTrack); }
            s.setScaleX(SCALE[at()]); s.setScaleY(SCALE[at()]);
            s.setContentDescription(label.isEmpty() ? null : label);
        } else {
            b.setTextSize(TEXT[at()]);
            b.setText(label);
            boolean mixed = mode == CHECKBOX && value == MIXED;
            if (mixed) {
                // Material's box is 18 points in a drawable of 32.
                VeinControlIcon dash = new VeinControlIcon(VeinControlIcon.BOX_DASH, dp(24));
                dash.setTintList(states(tint != 0 ? tint : accent(c), secondary(c)));
                b.setButtonTintList(null);
                b.setButtonDrawable(new InsetDrawable(dash, px(4)));
            } else {
                if (b.getButtonDrawable() != box) b.setButtonDrawable(box);
                ColorStateList marks = tint != 0 ? states(tint, secondary(c)) : ownMark;
                if (b.getButtonTintList() != marks) b.setButtonTintList(marks);
            }
            if (android.os.Build.VERSION.SDK_INT >= 30) b.setStateDescription(mixed ? "\u2212" : null);
        }
        if (b.isChecked() != (value != OFF)) b.setChecked(value != OFF);
    }

    @Override long fit(int maxW) {
        if (!isSwitch()) return super.fit(maxW);
        measureKid(inner, 0, 0);
        return pack(inner.getMeasuredWidth() * SCALE[at()], inner.getMeasuredHeight() * SCALE[at()]);
    }
    @Override void measureKid(View k, int w, int h) {
        if (!isSwitch()) { super.measureKid(k, w, h); return; }
        k.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
    }
    @Override void lay(int w, int h) {
        if (!isSwitch()) { super.lay(w, h); return; }
        int iw = inner.getMeasuredWidth(), ih = inner.getMeasuredHeight(), x = (w - iw) / 2, y = (h - ih) / 2;
        inner.layout(x, y, x + iw, y + ih);
    }
}
