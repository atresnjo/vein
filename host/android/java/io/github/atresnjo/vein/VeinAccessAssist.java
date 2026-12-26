package io.github.atresnjo.vein;

import android.app.UiModeManager;
import android.content.ComponentCallbacks;
import android.content.Context;
import android.content.res.Configuration;
import android.database.ContentObserver;
import android.os.Build;
import android.provider.Settings;
import android.util.TypedValue;
import android.view.accessibility.AccessibilityManager;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.Arrays;

/**
 * The source `assist`: what the user set up for themselves, as vein/access.blood reads it (`ON_ASSIST`, flags and the
 * size of text). A screen reader runs while touches explore (TalkBack, or another that speaks). Reduce Motion is
 * "Remove animations", the animator duration scale of 0, as A6 takes it (`VeinMotion.scale`). Contrast is the system's
 * contrast above standard, from Android 14. Text is how much larger body text is than at the standard size, after
 * Android 14's nonlinear scaling of large sizes.
 */
final class VeinAccessAssist {
    private VeinAccessAssist() {}

    static final int ON_ASSIST = 2802;
    /** The tickets of the sources (`Vein.ticket`). */
    private static final ArrayList<Long> slots = new ArrayList<>();
    private static byte[] last;
    private static boolean watching;

    static void source(int slot, boolean on) {
        slots.removeIf(t -> (int) (long) t == slot);
        if (!on) return;
        long t = Vein.ticket(slot);
        slots.add(t);
        watch();
        Vein.later(t, VeinAccess.EV_CUSTOM, ON_ASSIST, 0, now());
    }

    private static Context app() { Context c = Vein.context != null ? Vein.context : Vein.activity; return c == null ? null : c.getApplicationContext(); }

    static byte[] now() {
        Context c = app();
        int flags = 0;
        float text = 1;
        if (c != null) {
            if (VeinAccess.reading()) flags |= 1;
            if (VeinMotion.scale() == 0) flags |= 2;
            if (Build.VERSION.SDK_INT >= 34) {
                UiModeManager m = (UiModeManager) c.getSystemService(Context.UI_MODE_SERVICE);
                if (m != null && m.getContrast() > 0) flags |= 4;
            }
            android.util.DisplayMetrics d = c.getResources().getDisplayMetrics();
            float body = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 16, d);
            if (d.density > 0) text = body / (16 * d.density);
        }
        return ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN).putInt(flags).putFloat(text).array();
    }

    /** Tells every source when what it told last is no longer so. */
    private static void tell() {
        if (slots.isEmpty()) return;
        byte[] b = now();
        if (Arrays.equals(b, last)) return;
        last = b;
        for (long t : new ArrayList<>(slots)) Vein.later(t, VeinAccess.EV_CUSTOM, ON_ASSIST, 0, b);
    }
    private static void soon() { Vein.main.post(VeinAccessAssist::tell); }

    private static void watch() {
        if (watching) return;
        Context c = app();
        if (c == null) return;
        watching = true;
        last = now();
        AccessibilityManager m = (AccessibilityManager) c.getSystemService(Context.ACCESSIBILITY_SERVICE);
        if (m != null) {
            m.addAccessibilityStateChangeListener(on -> soon());
            m.addTouchExplorationStateChangeListener(on -> soon());
        }
        c.getContentResolver().registerContentObserver(Settings.Global.getUriFor(Settings.Global.ANIMATOR_DURATION_SCALE), false,
            new ContentObserver(Vein.main) { @Override public void onChange(boolean self) { soon(); } });
        c.registerComponentCallbacks(new ComponentCallbacks() {
            @Override public void onConfigurationChanged(Configuration n) { soon(); }
            @Override public void onLowMemory() {}
        });
        if (Build.VERSION.SDK_INT >= 34) {
            UiModeManager u = (UiModeManager) c.getSystemService(Context.UI_MODE_SERVICE);
            if (u != null) u.addContrastChangeListener(c.getMainExecutor(), contrast -> soon());
        }
    }
}
