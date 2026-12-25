package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * A row of a form as Android's settings have it: a symbol, a title, a value at its end and a mark after it. And a
 * disclosure: such a row whose mark turns down when what is under it is open.
 */
public final class VeinControlRow extends VeinControl {
    static final int ROW = 0, DISCLOSURE = 1;
    static final int CHEVRON = 1, CHECKED = 2, DISABLED = 4;

    private final int mode;
    private int flags;
    private boolean open;
    private Title title = new Title("", "", "");
    private String value = "";
    private ImageView icon, mark;
    private TextView label, end;

    private VeinControlRow(Context c, int mode, int slot) { super(c, slot); this.mode = mode; }
    public static View make(int mode, int slot) {
        VeinControlRow v = new VeinControlRow(Vein.context, mode, slot);
        v.ready();
        return v;
    }
    /** row_args. */
    public void set(int flags, String symbol, String said, String text, String value) {
        this.flags = flags; this.title = new Title(symbol, said, text); this.value = some(value);
        again();
    }
    /** check_args of a disclosure. */
    public void open(boolean open, boolean off, int tintLight, int tintDark, String text) {
        this.open = open; flags = off ? DISABLED : 0; title = new Title("", "", text);
        tint(tintLight, tintDark);
        again();
    }

    @Override View build(Context c) {
        LinearLayout all = new LinearLayout(c) {
            @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo i) {
                super.onInitializeAccessibilityNodeInfo(i);
                i.setClassName(Button.class.getName());
                i.setSelected((flags & CHECKED) != 0);
                if (mode == DISCLOSURE && isEnabled()) i.addAction(open ? AccessibilityNodeInfo.AccessibilityAction.ACTION_COLLAPSE : AccessibilityNodeInfo.AccessibilityAction.ACTION_EXPAND);
            }
            @Override public boolean performAccessibilityAction(int what, android.os.Bundle b) {
                if (mode == DISCLOSURE && what == (open ? AccessibilityNodeInfo.ACTION_COLLAPSE : AccessibilityNodeInfo.ACTION_EXPAND)) return performClick();
                return super.performAccessibilityAction(what, b);
            }
        };
        all.setGravity(Gravity.CENTER_VERTICAL);
        all.setMinimumHeight(px(48));
        all.setPaddingRelative(px(16), px(8), px(16), px(8));
        all.setBackground(attrDrawable(c, android.R.attr.selectableItemBackground));
        icon = new ImageView(c);
        icon.setScaleType(ImageView.ScaleType.CENTER);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(px(24), px(24));
        p.setMarginEnd(px(16));
        all.addView(icon, p);
        label = new TextView(c);
        label.setTextSize(16);
        all.addView(label, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        end = new TextView(c);
        end.setTextSize(14);
        end.setMaxLines(1);
        end.setEllipsize(TextUtils.TruncateAt.END);
        p = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        p.setMarginStart(px(12));
        all.addView(end, p);
        mark = new ImageView(c);
        mark.setScaleType(ImageView.ScaleType.CENTER);
        p = new LinearLayout.LayoutParams(px(24), px(24));
        p.setMarginStart(px(8));
        all.addView(mark, p);
        all.setOnClickListener(v -> emit(ON_PRESS, mode == ROW ? 1 : open ? 0 : 1, null));
        return all;
    }

    @Override void show() {
        Context c = inner.getContext();
        boolean on = (flags & DISABLED) == 0;
        float strength = on ? 1 : 0.38f;
        Drawable d = symbol(c, title.symbol, dp(24), alpha(tint() != 0 ? tint() : secondary(c), strength));
        icon.setImageDrawable(d);
        icon.setVisibility(d == null ? GONE : VISIBLE);
        label.setText(title.text.isEmpty() && d == null ? title.label : title.text);
        label.setTextColor(alpha(label(c), strength));
        // A long value takes at most the half of the row.
        end.setMaxWidth(Math.max(px(120), getWidth() / 2 - px(32)));
        end.setText(value);
        end.setTextColor(alpha(secondary(c), strength));
        end.setVisibility(value.isEmpty() ? GONE : VISIBLE);
        boolean rtl = getLayoutDirection() == LAYOUT_DIRECTION_RTL, checked = (flags & CHECKED) != 0;
        String name = mode == DISCLOSURE ? open ? "chevron.down" : rtl ? "chevron.left" : "chevron.right"
            : (flags & CHEVRON) != 0 ? rtl ? "chevron.left" : "chevron.right" : checked ? "checkmark" : "";
        boolean colored = mode == DISCLOSURE || (checked && (flags & CHEVRON) == 0);
        mark.setImageDrawable(symbol(c, name, dp(20), alpha(colored ? tint() != 0 ? tint() : accent(c) : secondary(c), strength)));
        mark.setVisibility(name.isEmpty() ? GONE : VISIBLE);
        inner.setEnabled(on);
        inner.setContentDescription(value.isEmpty() ? title.said() : title.said() + ", " + value);
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); if (w != ow) post(() -> hush(this::show)); }
    @Override public void onRtlPropertiesChanged(int direction) { super.onRtlPropertiesChanged(direction); if (inner != null) hush(this::show); }

    /** As wide as it may be, and at least as high as a finger wants. */
    @Override long fit(int maxW) {
        int was = end.getMaxWidth();
        end.setMaxWidth(Math.max(px(120), maxW / 2 - px(32)));
        inner.measure(MeasureSpec.makeMeasureSpec(Math.max(1, maxW), MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED));
        end.setMaxWidth(was);
        return pack(maxW, Math.max(px(48), inner.getMeasuredHeight()));
    }
}
