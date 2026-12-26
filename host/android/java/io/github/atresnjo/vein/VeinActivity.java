// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.MutableContextWrapper;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import java.util.TimeZone;

/**
 * The one activity of a Vein app. It draws under the system's bars and tells the host the room it has: the size,
 * the safe area, light or dark, the text size and the direction. It keeps its views when the device turns or the
 * look changes (the manifest's configChanges), and only says that the room changed.
 */
public class VeinActivity extends Activity {
    private float[] last;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        Vein.activity = this;
        Vein.density = getResources().getDisplayMetrics().density;
        edgeToEdge(getWindow());
        // Views are made on a context that follows the activity: another activity of the same process, after the first
        // one ended, takes over the views the app has.
        if (Vein.context == null) Vein.context = new MutableContextWrapper(this); else Vein.context.setBaseContext(this);
        VeinBox root = new VeinBox(Vein.context, 0);
        VeinBox old = Vein.root;
        Vein.root = root;
        while (old != null && old.getChildCount() > 0) { View k = old.getChildAt(0); old.removeViewAt(0); root.addView(k); }
        root.setOnApplyWindowInsetsListener((v, insets) -> { room(); return insets; });
        root.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> { if (r - l != or - ol || b - t != ob - ot) room(); });
        setContentView(root);
        looks();
        Vein.begin(this, root, getFilesDir().getPath(), Vein.density);
        VeinSystemApp.began(this);
        VeinFieldKeys.moved();
        VeinGesture.moved();
    }

    /** Draws under the status bar, the navigation bar and the cutout; the app keeps out of them by the safe area. */
    private static void edgeToEdge(Window w) {
        if (Build.VERSION.SDK_INT >= 30) w.setDecorFitsSystemWindows(false);
        else w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        if (Build.VERSION.SDK_INT < 35) { w.setStatusBarColor(0); w.setNavigationBarColor(0); }
        if (Build.VERSION.SDK_INT >= 29) { w.setStatusBarContrastEnforced(false); w.setNavigationBarContrastEnforced(false); }
        WindowManager.LayoutParams p = w.getAttributes();
        p.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30 ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        w.setAttributes(p);
    }

    /** Dark as the system is, unless the app chose a look of its own (`appear`, VeinSystemApp). */
    private boolean dark() { return VeinSystemApp.dark(this, (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES); }

    /** The window's own color, under the app, and the bars' icons light or dark. */
    private void looks() {
        boolean dark = dark();
        getWindow().getDecorView().setBackgroundColor(dark ? 0xFF141218 : 0xFFFEF7FF);
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
                c.setSystemBarsAppearance(dark ? 0 : light, light);
            }
        } else {
            View d = getWindow().getDecorView();
            int f = d.getSystemUiVisibility();
            int light = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR; // both from Android 8
            f = dark ? f & ~light : f | light;
            d.setSystemUiVisibility(f);
        }
        VeinControl.stale();
    }

    /**
     * Tells the host the room, when it is another: width, height, the safe area's left, top, right and bottom (the bars,
     * the cutout, and at the bottom the keyboard), dark, the font scale, right to left, the zone's minutes, the version
     * of Android and the density. All of it in pixels.
     */
    void room() {
        View root = Vein.root;
        if (root == null || root.getWidth() == 0) return;
        float l = 0, t = 0, r = 0, b = 0;
        WindowInsets in = root.getRootWindowInsets();
        if (in != null) {
            if (Build.VERSION.SDK_INT >= 30) {
                Insets bars = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                Insets keys = in.getInsets(WindowInsets.Type.ime());
                l = bars.left; t = bars.top; r = bars.right; b = Math.max(bars.bottom, keys.bottom);
            } else {
                l = in.getSystemWindowInsetLeft(); t = in.getSystemWindowInsetTop(); r = in.getSystemWindowInsetRight(); b = in.getSystemWindowInsetBottom();
                if (in.getDisplayCutout() != null) {
                    l = Math.max(l, in.getDisplayCutout().getSafeInsetLeft()); t = Math.max(t, in.getDisplayCutout().getSafeInsetTop());
                    r = Math.max(r, in.getDisplayCutout().getSafeInsetRight()); b = Math.max(b, in.getDisplayCutout().getSafeInsetBottom());
                }
            }
        }
        b += Vein.above;
        Configuration c = getResources().getConfiguration();
        float zone = TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 60000f;
        float[] now = { root.getWidth(), root.getHeight(), l, t, r, b, dark() ? 1 : 0, c.fontScale,
            c.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL ? 1 : 0, zone, Build.VERSION.SDK_INT, Vein.density };
        if (java.util.Arrays.equals(now, last)) return;
        boolean grew = last != null && b > last[5]; // the keyboard came, or a bar on it
        last = now;
        if (laidAt != Vein.density) { if (laidAt != 0) resized(getWindow().getDecorView()); laidAt = Vein.density; }
        Vein.room(now);
        if (grew) { int top = Math.round(root.getHeight() - b); root.post(() -> root.post(() -> VeinGestureScroll.aboveKeyboard(top))); }
    }
    /** The density the views are laid out in, of whichever activity: the next one takes them over. */
    private static float laidAt;
    /**
     * The user chose another display size: a point has other pixels. The host sends every length again after this, and
     * each view is laid out and drawn again, also one whose frame comes to the same pixels.
     */
    private static void resized(View top) {
        VeinGestureScroll.closeRow();
        again(top);
        top.requestLayout();
        VeinNav.changed();
    }
    private static void again(View v) {
        v.forceLayout();
        v.invalidate();
        if (v instanceof ViewGroup) for (int i = 0; i < ((ViewGroup) v).getChildCount(); i++) again(((ViewGroup) v).getChildAt(i));
    }

    @Override public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        Vein.density = getResources().getDisplayMetrics().density;
        looks();
        room();
    }
    /** A link or a notice for the app while it runs: the activity is one task (singleTask). */
    @Override protected void onNewIntent(android.content.Intent i) { super.onNewIntent(i); setIntent(i); VeinSystemApp.intent(i); }
    @Override protected void onResume() { super.onResume(); room(); Vein.life(1); }
    @Override protected void onPause() { Vein.life(2); super.onPause(); }
    @Override protected void onStart() { super.onStart(); VeinLife.turned(this, true); }
    @Override protected void onStop() { Vein.life(3); VeinLife.turned(this, false); super.onStop(); }
    @Override public void onPictureInPictureModeChanged(boolean on, Configuration c) { super.onPictureInPictureModeChanged(on, c); VeinMediaPlayer.floated(on); }
    @Override public void onTrimMemory(int level) { super.onTrimMemory(level); if (level >= TRIM_MEMORY_RUNNING_LOW) Vein.life(4); }

    /**
     * Before Android 13 the back key and gesture come here. From 13 on they go to the callback that VeinNavBack registers
     * while the app can take them; without it Android does its own, with its preview of going home.
     */
    @SuppressWarnings("deprecation")
    @Override public void onBackPressed() { if (!Vein.back()) super.onBackPressed(); }
    /** Selecting text hears every touch first, and keys that nodes take go to them before the view with the focus. */
    @Override public boolean dispatchTouchEvent(android.view.MotionEvent e) { return VeinTextSelect.touch(e) || super.dispatchTouchEvent(e); }
    @Override public boolean dispatchKeyEvent(android.view.KeyEvent e) { return VeinFieldKeys.key(e) || super.dispatchKeyEvent(e); }
}
