package io.github.atresnjo.vein;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.ActivityNotFoundException;
import android.content.ComponentCallbacks;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.util.Log;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import java.util.Locale;

/**
 * The app and the device: what they are, links into and out of the app, the appearance, haptics, the screen around the
 * app (mobile/screen.blood), the names of dates, and the user's own colors.
 */
public final class VeinSystemApp {
    private VeinSystemApp() {}

    private static final String PREFERENCES = "vein.app";

    /** Once the activity is there: the link or notice it was started for, and what follows the configuration. */
    static void begin() {
        VeinSystem.main.post(() -> {
            Activity a = Vein.activity;
            if (a == null) return;
            VeinSystem.live = true;
            intent(a.getIntent());
            VeinSystemNotice.waiting(a);
            colorsChanged();
            a.getApplicationContext().registerComponentCallbacks(new ComponentCallbacks() {
                @Override public void onConfigurationChanged(Configuration c) {
                    // After the activity's own: the bars as the app asked, the user's colors and language.
                    VeinSystem.main.post(() -> {
                        try { bars(); colorsChanged(); } catch (RuntimeException e) { Log.w(VeinSystem.TAG, "the configuration", e); }
                        VeinSystemState.locale.changed();
                    });
                }
                @Override @SuppressWarnings("deprecation") public void onLowMemory() {}
            });
        });
    }

    /**
     * VeinActivity began, the first one or one after it, which takes over the views: what it was started for, and the
     * screen around the app as the app asked.
     */
    static void began(Activity a) {
        intent(a.getIntent());
        if (!VeinSystem.live) return;
        bars();
        if (awake) awake(true);
        if (turned != 0) turn(turned);
    }

    // ---- Intents: links that open the app and taps on notices

    private static Intent last;
    /** The activity's intent, from its start or `onNewIntent`. */
    static void intent(Intent i) {
        if (i == null || i == last) return;
        last = i;
        if (VeinSystemNotice.tapped(i)) return;
        Uri u = i.getData();
        if (!Intent.ACTION_VIEW.equals(i.getAction()) || u == null) return;
        String s = u.toString();
        String scheme = u.getScheme() == null ? "" : u.getScheme().toLowerCase(Locale.ROOT);
        if (s.isEmpty() || s.length() > 16384 || scheme.equals("file") || scheme.equals("content")) return;
        VeinSystem.mail("link", VeinSystem.utf8(s));
    }

    // ---- about

    static void about(int request) {
        Context c = VeinSystem.app();
        PackageManager pm = c.getPackageManager();
        String name = "", version = "", build = "";
        try {
            PackageInfo p = pm.getPackageInfo(c.getPackageName(), 0);
            version = p.versionName == null ? "" : p.versionName;
            build = Long.toString(p.getLongVersionCode());
            name = String.valueOf(c.getApplicationInfo().loadLabel(pm));
        } catch (PackageManager.NameNotFoundException e) { /* not a package */ }
        ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        if (am != null) am.getMemoryInfo(m);
        int device = c.getResources().getConfiguration().smallestScreenWidthDp >= 600 ? 2 : 1;
        VeinSystem.reply(request, VeinSystem.DONE, new VeinSystem.Out().u32(device).u32(Runtime.getRuntime().availableProcessors()).u64(m.totalMem)
            .str(name).str(c.getPackageName()).str(version).str(build).str(Build.MODEL).str(Build.VERSION.RELEASE)
            .str(c.getFilesDir().getPath()).str(c.getCacheDir().getPath()).bytes());
    }

    // ---- open

    static void open(int request, String url) {
        Uri u = Uri.parse(url);
        String scheme = u.getScheme() == null ? "" : u.getScheme().toLowerCase(Locale.ROOT);
        switch (scheme) {
            case "": case "javascript": case "data": case "blob": case "file": case "about":
                VeinSystem.reply(request, VeinSystem.DENIED, "not an address other apps may open");
                return;
            default:
        }
        Activity a = Vein.activity;
        try {
            a.startActivity(new Intent(Intent.ACTION_VIEW, u));
            VeinSystem.done(request);
        } catch (ActivityNotFoundException e) {
            VeinSystem.reply(request, VeinSystem.NOTHING, "no app opens " + url);
        } catch (RuntimeException e) {
            VeinSystem.reply(request, VeinSystem.FAILED, VeinSystem.why(e));
        }
    }

    // ---- haptic: system/feel.blood's `Haptic`

    static void haptic(int kind) {
        View v = Vein.root;
        if (v == null) return;
        boolean r = Build.VERSION.SDK_INT >= 30;
        int k;
        switch (kind) {
            case 0: k = Build.VERSION.SDK_INT >= 34 ? HapticFeedbackConstants.SEGMENT_TICK : HapticFeedbackConstants.CLOCK_TICK; break;
            case 1: k = HapticFeedbackConstants.KEYBOARD_TAP; break;
            case 2: k = HapticFeedbackConstants.VIRTUAL_KEY; break;
            case 3: k = HapticFeedbackConstants.LONG_PRESS; break;
            case 4: k = HapticFeedbackConstants.TEXT_HANDLE_MOVE; break;
            case 5: k = HapticFeedbackConstants.CONTEXT_CLICK; break;
            case 6: k = r ? HapticFeedbackConstants.CONFIRM : HapticFeedbackConstants.VIRTUAL_KEY; break;
            case 7: k = HapticFeedbackConstants.LONG_PRESS; break;
            default: k = r ? HapticFeedbackConstants.REJECT : HapticFeedbackConstants.LONG_PRESS;
        }
        v.performHapticFeedback(k);
    }

    // ---- appear: light or dark whatever the system does

    /** 0 the system's, 1 light, 2 dark; -1 until the kept one was read. */
    private static int look = -1;
    private static SharedPreferences preferences(Context c) { return c.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE); }
    /** Whether the app shows dark, when the system's look is `system`: VeinActivity asks. */
    static boolean dark(Context c, boolean system) {
        if (look < 0) look = preferences(c).getInt("look", 0);
        return look == 0 ? system : look == 2;
    }
    static void appear(int how, boolean keep) {
        Activity a = Vein.activity;
        look = how < 0 || how > 2 ? 0 : how;
        if (a == null) return;
        if (keep || look == 0) preferences(a).edit().putInt("look", look).apply();
        // The activity paints the window and the bars again, and tells the host the room with the new look.
        a.onConfigurationChanged(a.getResources().getConfiguration());
        // Views that make themselves again for another look (A5's bars, A9's editors) hear it as of the system's.
        a.getWindow().getDecorView().dispatchConfigurationChanged(a.getResources().getConfiguration());
    }

    // ---- The screen around the app

    private static int bar; // 0 follows the look, 1 light text, 2 dark text
    private static boolean barHidden, navigationHidden;

    static void statusBar(int how, boolean hidden) { bar = how; barHidden = hidden; bars(); }
    static void homeIndicator(boolean hidden) { navigationHidden = hidden; bars(); }

    /** The bars as the app asked; VeinActivity sets them by the look after each change, and this follows it. */
    @SuppressWarnings("deprecation")
    static void bars() {
        Activity a = Vein.activity;
        if (a == null) return;
        Window w = a.getWindow();
        boolean night = (a.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
        boolean darkText = bar == 0 ? !dark(a, night) : bar == 2;
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = w.getInsetsController();
            if (c == null) return;
            if (bar != 0) c.setSystemBarsAppearance(darkText ? WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS : 0, WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            if (barHidden) c.hide(WindowInsets.Type.statusBars()); else c.show(WindowInsets.Type.statusBars());
            if (navigationHidden) c.hide(WindowInsets.Type.navigationBars()); else c.show(WindowInsets.Type.navigationBars());
        } else {
            View d = w.getDecorView();
            int f = d.getSystemUiVisibility();
            if (bar != 0) f = darkText ? f | View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR : f & ~View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR;
            f = barHidden ? f | View.SYSTEM_UI_FLAG_FULLSCREEN : f & ~View.SYSTEM_UI_FLAG_FULLSCREEN;
            f = navigationHidden ? f | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY : f & ~(View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            d.setSystemUiVisibility(f);
        }
    }
    private static boolean awake;
    private static int turned;
    static void turn(int how) {
        turned = how;
        Activity a = Vein.activity;
        if (a == null) return;
        a.setRequestedOrientation(how == 1 ? ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT : how == 2 ? ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE : ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED);
    }
    static void awake(boolean on) {
        awake = on;
        Activity a = Vein.activity;
        if (a == null) return;
        if (on) a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON); else a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }
    /** The app's page in the system's settings. */
    static void settings() {
        Activity a = Vein.activity;
        if (a == null) return;
        try { a.startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", a.getPackageName(), null))); }
        catch (RuntimeException e) { Log.w(VeinSystem.TAG, "no settings page", e); }
    }
    /**
     * A web page in the browser's tab over the app (Custom Tabs, which browsers understand without a library: an
     * intent with a session extra), answered when the user closes it.
     */
    static void browse(int request, String url) {
        String scheme = Uri.parse(url).getScheme();
        if (scheme == null || !(scheme.equalsIgnoreCase("https") || scheme.equalsIgnoreCase("http"))) {
            VeinSystem.reply(request, VeinSystem.FAILED, "the browser shows web addresses only");
            return;
        }
        Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
        Bundle extras = new Bundle();
        extras.putBinder("android.support.customtabs.extra.SESSION", null);
        i.putExtras(extras);
        i.putExtra("androidx.browser.customtabs.extra.SHARE_STATE", 0);
        VeinSystemAsk.start(i, (code, data, failed) -> {
            if (failed) VeinSystem.reply(request, VeinSystem.NOTHING, "no browser shows " + url);
            else VeinSystem.done(request);
        });
    }

    // ---- locale.dates: the names, patterns and weeks of dates in a locale, for base's `DateWords`

    static void dates(int request, String tag) {
        Locale l = tag.isEmpty() ? VeinSystemState.written() : Locale.forLanguageTag(tag);
        android.icu.util.ULocale u = android.icu.util.ULocale.forLocale(l);
        android.icu.util.GregorianCalendar g = new android.icu.util.GregorianCalendar(u);
        StringBuilder s = new StringBuilder();
        pattern(s, android.icu.text.DateFormat.getDateInstance(g, android.icu.text.DateFormat.SHORT, u));
        pattern(s, android.icu.text.DateFormat.getDateInstance(g, android.icu.text.DateFormat.MEDIUM, u));
        pattern(s, android.icu.text.DateFormat.getDateInstance(g, android.icu.text.DateFormat.LONG, u));
        pattern(s, android.icu.text.DateFormat.getTimeInstance(g, android.icu.text.DateFormat.SHORT, u));
        android.icu.text.DateFormatSymbols d = new android.icu.text.DateFormatSymbols(g, u);
        int F = android.icu.text.DateFormatSymbols.FORMAT, S = android.icu.text.DateFormatSymbols.STANDALONE;
        int WIDE = android.icu.text.DateFormatSymbols.WIDE, SHORT = android.icu.text.DateFormatSymbols.ABBREVIATED, NARROW = android.icu.text.DateFormatSymbols.NARROW;
        names(s, d.getMonths(F, WIDE), 0);
        names(s, d.getMonths(S, WIDE), 0);
        names(s, d.getMonths(F, SHORT), 0);
        names(s, d.getWeekdays(F, WIDE), 1); // the first is empty: Sunday is 1
        names(s, d.getWeekdays(F, SHORT), 1);
        names(s, d.getWeekdays(S, NARROW), 1);
        String[] ampm = d.getAmPmStrings();
        line(s, ampm.length > 0 ? ampm[0] : "AM");
        line(s, ampm.length > 1 ? ampm[1] : "PM");
        line(s, Integer.toString((g.getFirstDayOfWeek() + 6) % 7));
        line(s, Integer.toString(g.getMinimalDaysInFirstWeek()));
        s.setLength(Math.max(0, s.length() - 1));
        VeinSystem.reply(request, VeinSystem.DONE, VeinSystem.utf8(s.toString()));
    }
    private static void line(StringBuilder s, String t) { s.append(t.replace('\n', ' ')).append('\n'); }
    private static void pattern(StringBuilder s, android.icu.text.DateFormat f) {
        line(s, f instanceof android.icu.text.SimpleDateFormat ? ((android.icu.text.SimpleDateFormat) f).toPattern() : "");
    }
    private static void names(StringBuilder s, String[] all, int from) { for (int i = from; i < all.length; i++) line(s, all[i]); }

    // ---- The user's own colors, Android 12 and later

    /**
     * The system's colors 1 to 14 of vein/types.blood in the user's colors, light and dark for each (28 numbers,
     * 0xAARRGGBB); 0 keeps Material's baseline. Empty before Android 12. host/android/system/colors.blood asks.
     */
    static int[] palette() {
        Context c = VeinSystem.app();
        if (c == null || Build.VERSION.SDK_INT < 31) return new int[0];
        try { return Build.VERSION.SDK_INT >= 34 ? roles(c) : tones(c); }
        catch (RuntimeException e) { Log.w(VeinSystem.TAG, "no colors of the user's", e); return new int[0]; }
    }
    private static int k(Context c, int id) { return c.getColor(id); }
    private static int alpha(int color, int a) { return (color & 0xFFFFFF) | (a << 24); }
    /** Android 14 names the roles of Material's colors itself. */
    private static int[] roles(Context c) {
        int label = k(c, android.R.color.system_on_surface_light), labelD = k(c, android.R.color.system_on_surface_dark);
        return new int[] {
            label, labelD,
            k(c, android.R.color.system_on_surface_variant_light), k(c, android.R.color.system_on_surface_variant_dark),
            k(c, android.R.color.system_outline_light), k(c, android.R.color.system_outline_dark),
            k(c, android.R.color.system_primary_light), k(c, android.R.color.system_primary_dark),
            k(c, android.R.color.system_background_light), k(c, android.R.color.system_background_dark),
            k(c, android.R.color.system_surface_container_light), k(c, android.R.color.system_surface_container_dark),
            k(c, android.R.color.system_outline_variant_light), k(c, android.R.color.system_outline_variant_dark),
            alpha(label, 0x14), alpha(labelD, 0x1F),
            k(c, android.R.color.system_secondary_container_light), k(c, android.R.color.system_secondary_container_dark),
            k(c, android.R.color.system_on_secondary_container_light), k(c, android.R.color.system_on_secondary_container_dark),
            0, 0, 0, 0, 0, 0, 0, 0,
        };
    }
    /** Android 12 and 13 give the tonal palettes: the roles are their tones, as Material 3 takes them. */
    private static int[] tones(Context c) {
        int label = k(c, android.R.color.system_neutral1_900), labelD = k(c, android.R.color.system_neutral1_100);
        return new int[] {
            label, labelD,
            k(c, android.R.color.system_neutral2_700), k(c, android.R.color.system_neutral2_200),
            k(c, android.R.color.system_neutral2_500), k(c, android.R.color.system_neutral2_400),
            k(c, android.R.color.system_accent1_600), k(c, android.R.color.system_accent1_200),
            k(c, android.R.color.system_neutral1_10), k(c, android.R.color.system_neutral1_900),
            k(c, android.R.color.system_neutral1_50), k(c, android.R.color.system_neutral1_800),
            k(c, android.R.color.system_neutral2_200), k(c, android.R.color.system_neutral2_700),
            alpha(label, 0x14), alpha(labelD, 0x1F),
            k(c, android.R.color.system_accent2_100), k(c, android.R.color.system_accent2_700),
            k(c, android.R.color.system_accent2_900), k(c, android.R.color.system_accent2_100),
            0, 0, 0, 0, 0, 0, 0, 0,
        };
    }
    private static int[] shown;
    /** The user may have chosen other colors: the host paints again when they are other ones. */
    private static void colorsChanged() {
        int[] now = palette();
        if (shown != null && java.util.Arrays.equals(now, shown)) return;
        shown = now;
        VeinSystem.recolor();
    }
}
