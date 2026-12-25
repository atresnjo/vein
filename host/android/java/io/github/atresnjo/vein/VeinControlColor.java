package io.github.atresnjo.vein;

import android.app.AlertDialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.InsetDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.Shader;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.SeekBar;

/**
 * A color well. Android has no picker of colors: a press on the round swatch opens a dialog with a bar each for the
 * hue, the saturation, the brightness and, where the app lets it, the opacity. The app hears each change as it is
 * made, as on Apple; Cancel gives back the color there was.
 */
public final class VeinControlColor extends VeinControl {
    private int light, dark;
    private boolean opacity, off;
    private AlertDialog open;

    private VeinControlColor(Context c, int slot) { super(c, slot); }
    public static View make(int mode, int slot) {
        VeinControlColor v = new VeinControlColor(Vein.context, slot);
        v.ready();
        return v;
    }
    /** color's arguments; the color comes for both looks. */
    public void set(int light, int dark, boolean opacity, boolean off) {
        this.light = light; this.dark = dark; this.opacity = opacity; this.off = off;
        again();
    }
    private int value() { return pick(light, dark); }

    @Override View build(Context c) {
        ImageButton b = new ImageButton(c, null, 0, 0);
        b.setScaleType(ImageButton.ScaleType.FIT_CENTER);
        b.setPadding(px(6), px(6), px(6), px(6));
        b.setBackground(attrDrawable(c, android.R.attr.selectableItemBackgroundBorderless));
        b.setOnClickListener(v -> { if (!off) choose(); });
        return b;
    }
    @Override void show() {
        ImageButton b = (ImageButton) inner;
        b.setImageDrawable(swatch(b.getContext(), value(), dp(14)));
        b.setEnabled(!off);
        b.setImageAlpha(off ? 97 : 255);
        b.setContentDescription(hex(value()));
    }
    @Override long fit(int maxW) { return pack(px(40), px(40)); }

    private static String hex(int color) { return String.format((color >>> 24) == 255 ? "#%06X" : "#%08X", (color >>> 24) == 255 ? color & 0xFFFFFF : color); }
    /** The color in a ring, over a chequered ground where it is not opaque. */
    private static LayerDrawable swatch(Context c, int color, float radius) {
        int n = px(4);
        Bitmap m = Bitmap.createBitmap(n * 2, n * 2, Bitmap.Config.ARGB_8888);
        m.eraseColor(0xFFFFFFFF);
        for (int y = 0; y < n * 2; y++) for (int x = 0; x < n * 2; x++) if ((x < n) != (y < n)) m.setPixel(x, y, 0xFFCCCCCC);
        BitmapDrawable ground = new BitmapDrawable(c.getResources(), m);
        ground.setTileModeXY(Shader.TileMode.REPEAT, Shader.TileMode.REPEAT);
        GradientDrawable over = round(color, radius);
        over.setStroke(px(1), alpha(label(c), 0.3f));
        // Only a clear color shows the ground, which has no round corners of its own.
        LayerDrawable d = new LayerDrawable((color >>> 24) == 255 ? new android.graphics.drawable.Drawable[] { over } : new android.graphics.drawable.Drawable[] { ground, over });
        for (int i = 0; i < d.getNumberOfLayers(); i++) d.setLayerSize(i, Math.round(radius * 2), Math.round(radius * 2));
        return d;
    }

    private void choose() {
        if (open != null) return;
        Context c = themed();
        int before = value();
        float[] hsv = new float[3];
        Color.colorToHSV(before, hsv);
        int[] a = { opacity ? before >>> 24 : 255 };
        LinearLayout all = new LinearLayout(c);
        all.setOrientation(LinearLayout.VERTICAL);
        all.setPadding(px(24), px(20), px(24), 0);
        View sample = new View(c);
        LinearLayout.LayoutParams wide = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(56));
        wide.bottomMargin = px(12);
        all.addView(sample, wide);
        SeekBar[] bars = new SeekBar[opacity ? 4 : 3];
        Runnable paint = () -> {
            int now = Color.HSVToColor(a[0], hsv);
            sample.setBackground(round(now, dp(12)));
            int pure = Color.HSVToColor(new float[] { hsv[0], 1, 1 });
            track(bars[0], 0xFFFF0000, 0xFFFFFF00, 0xFF00FF00, 0xFF00FFFF, 0xFF0000FF, 0xFFFF00FF, 0xFFFF0000);
            track(bars[1], Color.HSVToColor(new float[] { hsv[0], 0, hsv[2] }), Color.HSVToColor(new float[] { hsv[0], 1, hsv[2] }));
            track(bars[2], 0xFF000000, Color.HSVToColor(new float[] { hsv[0], hsv[1], 1 }));
            if (bars.length > 3) track(bars[3], pure & 0xFFFFFF, now | 0xFF000000);
        };
        int[] ends = { 360, 100, 100, 255 };
        int[] at = { Math.round(hsv[0]), Math.round(hsv[1] * 100), Math.round(hsv[2] * 100), a[0] };
        for (int i = 0; i < bars.length; i++) {
            final int n = i;
            SeekBar b = bars[i] = new SeekBar(c);
            b.setMax(ends[i]);
            b.setProgress(at[i]);
            b.setSplitTrack(false);
            b.setProgressTintList(null);
            b.setThumbTintList(ColorStateList.valueOf(label(c)));
            b.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                @Override public void onProgressChanged(SeekBar s, int now, boolean user) {
                    if (!user) return;
                    if (n == 0) hsv[0] = Math.min(now, 359.9f); else if (n < 3) hsv[n] = now / 100f; else a[0] = now;
                    paint.run();
                    say(Color.HSVToColor(a[0], hsv));
                }
                @Override public void onStartTrackingTouch(SeekBar s) {}
                @Override public void onStopTrackingTouch(SeekBar s) {}
            });
            all.addView(b, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(48)));
        }
        paint.run();
        open = new AlertDialog.Builder(c).setView(all)
            .setPositiveButton(android.R.string.ok, null)
            .setNegativeButton(android.R.string.cancel, (d, w) -> say(before))
            .setOnCancelListener(d -> say(before))
            .setOnDismissListener(d -> open = null)
            .show();
    }
    private void say(int color) { emit(ON_VALUE, 0, words(color)); }
    private static void track(SeekBar b, int... colors) {
        GradientDrawable g = (GradientDrawable) b.getTag();
        if (g == null) {
            g = new GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT, colors);
            g.setCornerRadius(dp(6));
            b.setTag(g);
            // The bar is as high as a finger wants, its track 12 points in the middle of it.
            b.setProgressDrawable(new InsetDrawable(g, 0, px(18), 0, px(18)));
        } else g.setColors(colors);
        if (b.getLayoutDirection() == LAYOUT_DIRECTION_RTL) g.setOrientation(GradientDrawable.Orientation.RIGHT_LEFT);
    }
}
