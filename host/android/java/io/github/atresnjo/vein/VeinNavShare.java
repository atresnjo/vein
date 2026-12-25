package io.github.atresnjo.vein;

import android.content.Context;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.view.Gravity;
import android.widget.TextView;

/**
 * The share button (`share`, native/share.blood): its title, or the share glyph alone, and Android's share sheet with
 * the text and the link when pressed.
 */
final class VeinNavShare extends TextView {
    static final int DISABLED = 4;
    final int slot;
    private String text = "", url = "";
    private final RippleDrawable ripple;
    private final GradientDrawable mask = new GradientDrawable();

    VeinNavShare(Context c, int slot) {
        super(c);
        this.slot = slot;
        setGravity(Gravity.CENTER);
        setSingleLine(true);
        setTypeface(Typeface.create(Typeface.DEFAULT, 500, false));
        setOnClickListener(v -> share());
        // Made once: the node's own fill and border (Vein.paint, A3's VeinDrawDecor) take its place, which `set` keeps.
        mask.setColor(0xFFFFFFFF);
        ripple = new RippleDrawable(ColorStateList.valueOf(0x1F000000), null, mask);
        setBackground(ripple);
    }

    /** The button's arguments as native/button.blood writes them, then the text and the link. */
    void set(int flags, int tintL, int tintD, String title, String text, String url) {
        this.text = text == null ? "" : text;
        this.url = url == null ? "" : url;
        setTextSize(14);
        mask.setCornerRadius(VeinNav.dp(20));
        boolean on = (flags & DISABLED) == 0;
        int tint = VeinNav.color(tintL, tintD, VeinNav.primary());
        ripple.setColor(ColorStateList.valueOf((tint & 0x00FFFFFF) | 0x1F000000));
        // Disabled is dimmer ink, not the view's alpha, which is the node's opacity (Vein.paint, A6's motion).
        if (!on) tint = (tint & 0x00FFFFFF) | (Math.round((tint >>> 24) * 0.38f) << 24);
        String[] parts = VeinNavItem.parts(title == null || title.isEmpty() ? "square.and.arrow.up#Share|" : title);
        Drawable icon = VeinNavIcons.named(parts[0], tint);
        setText(parts[1]);
        setTextColor(tint);
        setCompoundDrawablesRelativeWithIntrinsicBounds(icon, null, null, null);
        setCompoundDrawablePadding(parts[1].isEmpty() ? 0 : VeinNav.dp(8));
        setPadding(VeinNav.dp(parts[1].isEmpty() ? 12 : 16), 0, VeinNav.dp(parts[1].isEmpty() ? 12 : 16), 0);
        setContentDescription(parts[2]);
        setEnabled(on);
    }
    private void share() {
        StringBuilder all = new StringBuilder(text);
        if (!url.isEmpty()) { if (all.length() > 0) all.append('\n'); all.append(url); }
        Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, all.toString());
        try { getContext().startActivity(Intent.createChooser(send, null).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)); } catch (Exception ignored) {}
    }

    /** Its natural size for a title, in pixels: the width above, the height below. */
    static long size(String title) {
        String[] parts = VeinNavItem.parts(title == null || title.isEmpty() ? "square.and.arrow.up#Share|" : title);
        float w;
        if (parts[1].isEmpty()) w = VeinNav.dp(48);
        else {
            Paint p = new Paint();
            p.setTextSize(14 * Vein.context.getResources().getDisplayMetrics().scaledDensity);
            p.setTypeface(Typeface.create(Typeface.DEFAULT, 500, false));
            w = p.measureText(parts[1]) + VeinNav.dp(32) + (VeinNavIcons.has(parts[0]) ? VeinNav.dp(32) : 0);
        }
        float h = VeinNav.dp(parts[1].isEmpty() ? 48 : 40);
        return ((long) Float.floatToIntBits(w) << 32) | (Float.floatToIntBits(h) & 0xFFFFFFFFL);
    }
}
