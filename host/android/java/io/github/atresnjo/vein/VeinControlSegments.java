package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.CheckBox;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.TextView;
import java.util.ArrayList;

/**
 * A row of parts to choose from, which Android's own widgets lack: Material's outlined row of segments, of which one,
 * several or none is chosen, and its bar at the bottom of an app with a symbol over each title. Each part is a view
 * of its own, so that TalkBack and the keys find it.
 */
public final class VeinControlSegments extends VeinControl {
    static final int SEGMENTED = 0, KIND = 1, TABS = 2;
    static final int MULTIPLE = 1, MOMENTARY = 2, DISABLED = 4;

    final int mode;
    private int on, flags, size = 2, barLight, barDark;
    private boolean painted;
    private ArrayList<Title> shown = new ArrayList<>();
    private int shownSize = -1;
    private LinearLayout row;

    private VeinControlSegments(Context c, int mode, int slot) { super(c, slot); this.mode = mode; }
    public static View make(int mode, int slot) {
        VeinControlSegments v = new VeinControlSegments(Vein.context, mode, slot);
        v.ready();
        return v;
    }

    /** segmented_args, after its titles. `on`: the position chosen, or with MULTIPLE bits. */
    public void set(int on, int flags, int size, int tintLight, int tintDark) {
        this.on = on; this.flags = flags; this.size = size;
        tint(tintLight, tintDark);
        renew();
    }
    /** The titles of `View.segments` or `View.tabs` are there; and the bar's own fill. */
    public void titled(int barLight, int barDark) {
        this.barLight = barLight; this.barDark = barDark;
        renew();
    }
    /** OP_VALUE of either. */
    public void choose(int at, boolean off) { on = at; flags = off ? DISABLED : 0; renew(); }

    private void renew() { if (!items.equals(shown) || size != shownSize) ready(); else again(); }

    private boolean chosen(int i) {
        if ((flags & MOMENTARY) != 0) return false;
        return (flags & MULTIPLE) != 0 ? i < 32 && (on >>> i & 1) != 0 : on == i;
    }

    // ---- The parts

    @Override View build(Context c) {
        shown = new ArrayList<>(items);
        shownSize = size;
        row = new LinearLayout(c);
        row.setBaselineAligned(false);
        for (int i = 0; i < items.size(); i++) {
            Title t = items.get(i);
            View v = mode == TABS ? tab(c, t) : segment(c, t);
            final int at = i;
            v.setOnClickListener(x -> pressed(at));
            v.setContentDescription(t.said());
            if (t.text.isEmpty() || (mode == KIND && drawn(t.symbol))) v.setTooltipText(t.said());
            v.setAccessibilityDelegate(new AccessibilityDelegate() {
                @Override public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info) {
                    super.onInitializeAccessibilityNodeInfo(host, info);
                    if ((flags & MOMENTARY) != 0) return;
                    info.setClassName(((flags & MULTIPLE) != 0 ? CheckBox.class : RadioButton.class).getName());
                    info.setCheckable(true);
                    info.setChecked(chosen(at));
                }
            });
            row.addView(v, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        }
        if (mode != TABS) {
            int edge = alpha(label(c), 0.35f), line = Math.max(1, px(1));
            GradientDrawable outline = new GradientDrawable() {
                @Override protected void onBoundsChange(Rect r) { super.onBoundsChange(r); setCornerRadius(r.height() / 2f); }
            };
            outline.setColor(0);
            outline.setStroke(line, edge);
            row.setBackground(outline);
            row.setClipToOutline(true);
            GradientDrawable between = new GradientDrawable();
            between.setColor(edge);
            between.setSize(line, line);
            row.setDividerDrawable(between);
            row.setShowDividers(LinearLayout.SHOW_DIVIDER_MIDDLE);
        }
        return row;
    }
    private static final float[] TEXT = { 12, 13, 14, 15, 16 }, TALL = { 28, 32, 40, 48, 56 };
    private int at() { return Math.max(0, Math.min(4, size)); }

    private View segment(Context c, Title t) {
        LinearLayout v = new LinearLayout(c);
        v.setGravity(Gravity.CENTER);
        v.setPadding(px(12), 0, px(12), 0);
        v.setForeground(attrDrawable(c, android.R.attr.selectableItemBackground));
        v.setFocusable(true);
        // As on an iPhone there is no room in `View.segments` for both; its symbol stands alone when it is drawn.
        boolean symbol = drawn(t.symbol), alone = symbol && (t.text.isEmpty() || mode == KIND);
        if (symbol) {
            ImageView i = new ImageView(c);
            i.setScaleType(ImageView.ScaleType.CENTER);
            i.setTag(t.symbol);
            v.addView(i, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.MATCH_PARENT));
        }
        if (alone) return v;
        TextView title = new TextView(c);
        title.setSingleLine(true);
        title.setEllipsize(TextUtils.TruncateAt.END);
        // `View.segments` is laid out for 13 points, whatever the user's size of text.
        if (mode == KIND) title.setTextSize(TypedValue.COMPLEX_UNIT_PX, dp(13)); else title.setTextSize(TEXT[at()]);
        title.setTypeface(Typeface.create(Typeface.DEFAULT, 500, false));
        title.setText(t.text.isEmpty() ? t.label : t.text);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        if (symbol) p.setMarginStart(px(6));
        v.addView(title, p);
        return v;
    }
    /** Material's part of a bar: the symbol in a pill that is filled when it is chosen, and the title under it. */
    private View tab(Context c, Title t) {
        LinearLayout v = new LinearLayout(c);
        v.setOrientation(LinearLayout.VERTICAL);
        v.setGravity(Gravity.CENTER);
        v.setFocusable(true);
        v.setBackground(attrDrawable(c, android.R.attr.selectableItemBackgroundBorderless));
        if (drawn(t.symbol)) {
            ImageView i = new ImageView(c);
            i.setScaleType(ImageView.ScaleType.CENTER);
            i.setTag(t.symbol);
            v.addView(i, new LinearLayout.LayoutParams(px(56), px(30)));
        }
        TextView title = new TextView(c);
        title.setGravity(Gravity.CENTER);
        title.setSingleLine(true);
        title.setEllipsize(TextUtils.TruncateAt.END);
        title.setTextSize(12);
        title.setText(t.text.isEmpty() ? t.label : t.text);
        title.setPadding(px(4), px(2), px(4), 0);
        v.addView(title, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        return v;
    }

    private void pressed(int at) {
        if ((flags & DISABLED) != 0) return;
        if (mode == SEGMENTED) emit(ON_CHOOSE, at, null); else tell(EV_PICK, at);
        hush(this::show);
    }

    @Override void show() {
        Context c = row.getContext();
        boolean off = (flags & DISABLED) != 0;
        int tint = tint(), fill = tint != 0 ? tint : chosen(), over = tint != 0 ? on(tint) : onChosen();
        for (int i = 0; i < row.getChildCount(); i++) {
            View v = row.getChildAt(i);
            boolean is = chosen(i);
            v.setSelected(is);
            v.setEnabled(!off);
            int color = is ? (mode == TABS ? label(c) : over) : (mode == TABS ? secondary(c) : label(c)), mark = is ? over : color;
            if (off) { color = alpha(color, 0.38f); mark = alpha(mark, 0.38f); }
            if (mode != TABS) v.setBackgroundColor(is ? (off ? alpha(fill, 0.38f) : fill) : 0);
            LinearLayout l = (LinearLayout) v;
            for (int k = 0; k < l.getChildCount(); k++) {
                View p = l.getChildAt(k);
                if (p instanceof ImageView) {
                    if (mode == TABS) p.setBackground(is ? round(fill, dp(15)) : null);
                    ((ImageView) p).setImageDrawable(symbol(c, (String) p.getTag(), dp(mode == TABS ? 24 : mode == KIND ? 18 : TEXT[at()] * 1.35f), mark));
                } else {
                    ((TextView) p).setTextColor(color);
                    if (mode == TABS) ((TextView) p).setTypeface(Typeface.create(Typeface.DEFAULT, is ? 700 : 500, false));
                }
            }
        }
        if (mode == TABS && !painted) row.setBackgroundColor(pick(barLight, barDark));
    }
    /** A bar the app fills itself has no fill of its own. */
    @Override public void paint(int bg, int hover, int border, float borderPx, float radiusPx, int flags) {
        super.paint(bg, hover, border, borderPx, radiusPx, flags);
        painted = bg != 0;
        if (mode == TABS && inner != null) row.setBackgroundColor(painted ? 0 : pick(barLight, barDark));
    }

    /** All parts are as wide as the widest needs. */
    @Override long fit(int maxW) {
        int free = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED), wide = 0, n = row.getChildCount();
        for (int i = 0; i < n; i++) {
            row.getChildAt(i).measure(free, free);
            wide = Math.max(wide, row.getChildAt(i).getMeasuredWidth());
        }
        wide = Math.max(wide, px(40));
        return pack(Math.min(maxW, n * wide + Math.max(0, n - 1) * Math.max(1, px(1))), px(mode == TABS ? 56 : TALL[at()]));
    }
}
