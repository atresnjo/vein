package io.github.atresnjo.vein;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.BatteryManager;
import android.os.Build;
import android.os.LocaleList;
import android.os.PowerManager;
import android.text.TextUtils;
import android.text.format.DateFormat;
import android.util.LongSparseArray;
import android.view.View;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Calendar;
import java.util.Locale;
import java.util.TimeZone;

/**
 * What is, and changes: the network, power, the user's language and region, and the app's texts. A call answers it
 * now; a source tells it at once and each time it is another.
 */
final class VeinSystemState {
    private VeinSystemState() {}

    /** A state: `now` gives its bytes (null while unknown), `follow` starts or stops hearing its changes. */
    abstract static class State {
        /** What each source heard last, by its ticket (`Vein.ticket`). */
        private final LongSparseArray<byte[]> told = new LongSparseArray<>();
        private final ArrayList<Integer> asked = new ArrayList<>();
        private boolean following;
        abstract byte[] now();
        abstract void follow(boolean on);

        private void hear(boolean on) {
            if (on == following) return;
            following = on;
            follow(on);
        }
        private void quiet() { if (told.size() == 0 && asked.isEmpty()) hear(false); }
        /** It may have changed: those that listen hear it when it is another, those that asked get it once it is known. */
        final void changed() {
            VeinSystem.post(() -> {
                byte[] b;
                try { b = now(); } catch (RuntimeException e) { android.util.Log.w(VeinSystem.TAG, "a state", e); return; }
                if (b == null) return;
                for (int i = 0; i < told.size(); i++) {
                    long ticket = told.keyAt(i);
                    if (Arrays.equals(told.valueAt(i), b)) continue;
                    told.setValueAt(i, b);
                    VeinSystem.emit(ticket, 0, 0, b);
                }
                for (int r : asked) VeinSystem.reply(r, VeinSystem.DONE, b);
                asked.clear();
                quiet();
            });
        }
        final void call(int request) {
            byte[] b;
            try { b = now(); } catch (RuntimeException e) { VeinSystem.reply(request, VeinSystem.FAILED, VeinSystem.why(e)); return; }
            if (b != null) { VeinSystem.reply(request, VeinSystem.DONE, b); return; }
            asked.add(request);
            hear(true);
        }
        final VeinSystem.Source source(long ticket) {
            told.put(ticket, new byte[0]);
            hear(true);
            changed();
            return () -> { told.remove(ticket); quiet(); };
        }
    }

    static Context app() { return VeinSystem.app(); }

    /** Hears broadcasts of the system while on; for states. */
    static final class Hearing {
        private BroadcastReceiver receiver;
        void on(State s, String... actions) {
            if (receiver != null) return;
            receiver = new BroadcastReceiver() { @Override public void onReceive(Context c, Intent i) { s.changed(); } };
            IntentFilter f = new IntentFilter();
            for (String a : actions) f.addAction(a);
            if (Build.VERSION.SDK_INT >= 33) app().registerReceiver(receiver, f, Context.RECEIVER_NOT_EXPORTED);
            else app().registerReceiver(receiver, f);
        }
        void off() { if (receiver != null) { try { app().unregisterReceiver(receiver); } catch (RuntimeException e) { /* gone */ } receiver = null; } }
    }

    // ---- The network: system/socket.blood's `Network`

    static final State network = new State() {
        private ConnectivityManager.NetworkCallback callback;
        private final Hearing saver = new Hearing();
        @Override byte[] now() {
            ConnectivityManager m = (ConnectivityManager) app().getSystemService(Context.CONNECTIVITY_SERVICE);
            if (m == null) return new VeinSystem.Out().u32(0).u32(0).u32(0).u32(0).bytes();
            int link = 1;
            boolean expensive = false;
            try {
                Network n = m.getActiveNetwork();
                NetworkCapabilities c = n == null ? null : m.getNetworkCapabilities(n);
                if (c != null) {
                    link = c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ? 2 : c.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) ? 3
                        : c.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) ? 4 : 5;
                    boolean free = c.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED)
                        || (Build.VERSION.SDK_INT >= 30 && c.hasCapability(NetworkCapabilities.NET_CAPABILITY_TEMPORARILY_NOT_METERED));
                    expensive = !free;
                }
            } catch (SecurityException e) {
                link = 0;
            }
            // Data Saver, while the user has not let the app use data in the background.
            boolean constrained = m.getRestrictBackgroundStatus() == ConnectivityManager.RESTRICT_BACKGROUND_STATUS_ENABLED;
            return new VeinSystem.Out().u32(link).bool(expensive).bool(constrained).u32(0).bytes();
        }
        @Override void follow(boolean on) {
            ConnectivityManager m = (ConnectivityManager) app().getSystemService(Context.CONNECTIVITY_SERVICE);
            if (m == null) return;
            if (on) {
                callback = new ConnectivityManager.NetworkCallback() {
                    @Override public void onAvailable(Network n) { changed(); }
                    @Override public void onLost(Network n) { changed(); }
                    @Override public void onCapabilitiesChanged(Network n, NetworkCapabilities c) { changed(); }
                };
                try { m.registerDefaultNetworkCallback(callback); } catch (RuntimeException e) { callback = null; }
                saver.on(this, ConnectivityManager.ACTION_RESTRICT_BACKGROUND_CHANGED);
            } else {
                if (callback != null) try { m.unregisterNetworkCallback(callback); } catch (RuntimeException e) { /* gone */ }
                callback = null;
                saver.off();
            }
        }
    };

    // ---- Power: system/device.blood's `Power`

    static final State power = new State() {
        private final Hearing battery = new Hearing();
        private PowerManager.OnThermalStatusChangedListener heat;
        @Override byte[] now() {
            Intent b = app().registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            float level = -1;
            int charge = 0;
            if (b != null && b.getBooleanExtra(BatteryManager.EXTRA_PRESENT, true)) {
                int l = b.getIntExtra(BatteryManager.EXTRA_LEVEL, -1), scale = b.getIntExtra(BatteryManager.EXTRA_SCALE, -1);
                if (l >= 0 && scale > 0) level = l / (float) scale;
                int status = b.getIntExtra(BatteryManager.EXTRA_STATUS, BatteryManager.BATTERY_STATUS_UNKNOWN);
                int plugged = b.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0);
                if (status == BatteryManager.BATTERY_STATUS_UNKNOWN) charge = 0;
                else if (plugged == 0) charge = 1;
                else charge = status == BatteryManager.BATTERY_STATUS_FULL ? 3 : 2;
            }
            PowerManager p = (PowerManager) app().getSystemService(Context.POWER_SERVICE);
            boolean saving = p != null && p.isPowerSaveMode();
            int heat = 0;
            if (p != null && Build.VERSION.SDK_INT >= 29) {
                int t = p.getCurrentThermalStatus();
                heat = t >= PowerManager.THERMAL_STATUS_CRITICAL ? 3 : t >= PowerManager.THERMAL_STATUS_SEVERE ? 2 : t >= PowerManager.THERMAL_STATUS_LIGHT ? 1 : 0;
            }
            return new VeinSystem.Out().f32(level).u32(charge).bool(saving).u32(heat).bytes();
        }
        @Override void follow(boolean on) {
            PowerManager p = (PowerManager) app().getSystemService(Context.POWER_SERVICE);
            if (on) {
                battery.on(this, Intent.ACTION_BATTERY_CHANGED, PowerManager.ACTION_POWER_SAVE_MODE_CHANGED, Intent.ACTION_POWER_CONNECTED, Intent.ACTION_POWER_DISCONNECTED);
                if (p != null && Build.VERSION.SDK_INT >= 29) { heat = s -> changed(); p.addThermalStatusListener(heat); }
            } else {
                battery.off();
                if (p != null && heat != null && Build.VERSION.SDK_INT >= 29) p.removeThermalStatusListener(heat);
                heat = null;
            }
        }
    };

    // ---- Language and region: system/device.blood's `Locale`, and the app's own language of i18n/words.blood

    /** The language the app set, or null while it follows the user's. */
    static String chosen;

    /** A tag without the extensions of the user's choices. */
    static String tag(Locale l) {
        try { return new Locale.Builder().setLocale(l).clearExtensions().build().toLanguageTag(); } catch (RuntimeException e) { return l.toLanguageTag(); }
    }
    static Locale user() { return Locale.getDefault(); }
    /** How the app writes for the user: its language, or the user's. */
    static Locale written() { return chosen != null ? Locale.forLanguageTag(chosen) : user(); }
    static String localeTag() { return chosen != null ? chosen : tag(user()); }
    /** The languages the user reads, the best first, after the app's own. */
    static String[] languages() {
        ArrayList<String> all = new ArrayList<>();
        if (chosen != null) all.add(chosen);
        LocaleList l = LocaleList.getDefault();
        for (int i = 0; i < l.size(); i++) { String t = tag(l.get(i)); if (!all.contains(t)) all.add(t); }
        if (all.isEmpty()) all.add(tag(user()));
        return all.toArray(new String[0]);
    }
    private static boolean fahrenheit(Locale l) {
        String mu = l.getUnicodeLocaleType("mu");
        if (mu != null) return mu.equals("fahrenhe");
        switch (l.getCountry()) { case "US": case "BS": case "BZ": case "KY": case "PW": case "LR": case "FM": case "MH": return true; default: return false; }
    }

    static final State locale = new State() {
        private final Hearing changes = new Hearing();
        @Override byte[] now() {
            Locale l = user(), w = written();
            boolean twelve = !DateFormat.is24HourFormat(app());
            int first = Calendar.getInstance(l).getFirstDayOfWeek(); // 1 for Sunday
            android.icu.util.LocaleData.MeasurementSystem m = android.icu.util.LocaleData.getMeasurementSystem(android.icu.util.ULocale.forLocale(l));
            int units = m == android.icu.util.LocaleData.MeasurementSystem.US ? 1 : m == android.icu.util.LocaleData.MeasurementSystem.UK ? 2 : 0;
            String[] langs = languages();
            boolean rtl = TextUtils.getLayoutDirectionFromLocale(Locale.forLanguageTag(langs[0])) == View.LAYOUT_DIRECTION_RTL;
            android.icu.text.DecimalFormatSymbols signs = android.icu.text.DecimalFormatSymbols.getInstance(w);
            VeinSystem.Out o = new VeinSystem.Out().bool(twelve).u32((first + 5) % 7 + 1).u32(units).bool(fahrenheit(l)).bool(rtl)
                .u32(signs.getDecimalSeparator()).u32(signs.getGroupingSeparator()).str(localeTag()).str(TimeZone.getDefault().getID());
            for (String s : langs) o.str(s);
            return o.bytes();
        }
        @Override void follow(boolean on) {
            if (on) changes.on(this, Intent.ACTION_LOCALE_CHANGED, Intent.ACTION_TIMEZONE_CHANGED, Intent.ACTION_TIME_CHANGED);
            else changes.off();
        }
    };

    /** `i18n.language`: the app shows itself in this language, or in the user's again for "". */
    static void language(String tag) {
        String now = tag.isEmpty() ? null : tag;
        if (now == null ? chosen == null : now.equals(chosen)) return;
        chosen = now;
        locale.changed();
        for (long t : new ArrayList<>(texts)) tellLanguages(t);
    }

    // ---- i18n: the app's texts and the languages the user reads

    static final int ON_TEXTS = 6800, ON_LANGUAGES = 6801;
    /** The tickets of the sources. */
    private static final ArrayList<Long> texts = new ArrayList<>();
    private static void tellLanguages(long ticket) {
        VeinSystem.Out o = new VeinSystem.Out().str(localeTag());
        for (String s : languages()) o.str(s);
        VeinSystem.emit(ticket, ON_LANGUAGES, 0, o.bytes());
    }
    private static BroadcastReceiver localeReceiver;
    static VeinSystem.Source i18n(long ticket) {
        texts.add(ticket);
        tellLanguages(ticket);
        try (InputStream in = app().getAssets().open("locales.bin")) {
            VeinSystem.emit(ticket, ON_TEXTS, 0, VeinSystemDisk.bytes(in));
        } catch (IOException e) {
            // The app has no texts of its own.
        }
        if (localeReceiver == null) {
            localeReceiver = new BroadcastReceiver() {
                @Override public void onReceive(Context c, Intent i) { for (long t : new ArrayList<>(texts)) tellLanguages(t); }
            };
            IntentFilter f = new IntentFilter(Intent.ACTION_LOCALE_CHANGED);
            if (Build.VERSION.SDK_INT >= 33) app().registerReceiver(localeReceiver, f, Context.RECEIVER_NOT_EXPORTED);
            else app().registerReceiver(localeReceiver, f);
        }
        return () -> {
            texts.remove(Long.valueOf(ticket));
            if (texts.isEmpty() && localeReceiver != null) {
                try { app().unregisterReceiver(localeReceiver); } catch (RuntimeException e) { /* gone */ }
                localeReceiver = null;
            }
        };
    }
}
