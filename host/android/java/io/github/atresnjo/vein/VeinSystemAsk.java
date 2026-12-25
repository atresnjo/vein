// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.util.Log;
import android.util.SparseArray;
import java.util.ArrayDeque;
import java.util.HashSet;
import java.util.Set;

/**
 * Asks the user to allow what the app needs, and starts other activities for their result: Android tells both only to
 * the activity that asked (`onRequestPermissionsResult`, `onActivityResult`), so a headless fragment of the activity,
 * kept through configuration changes, asks and hears. Requests for permissions are asked one after the other.
 *
 * For Java of other parts: `allowed`, `ask` and `start`, each answered once on the main thread. For their Blood:
 * host/android/system/ask.blood, which comes here with a ticket.
 *
 * A permission's state is mobile/permission.blood's `Allowed`: 0 not asked, 1 denied (Android asks no more), 3 granted,
 * 5 unavailable (the manifest does not name it, so Android never grants it).
 */
public final class VeinSystemAsk {
    private VeinSystemAsk() {}

    public static final int NOT_ASKED = 0, DENIED = 1, GRANTED = 3, UNAVAILABLE = 5;

    /** The answer to `ask`: the state of each permission, in their order; null when the activity ended first. */
    public interface Allowed { void allowed(int[] states); }
    /**
     * The result of `start`: the activity's result code (Activity.RESULT_OK, RESULT_CANCELED) and its data; `failed` when
     * nothing could be started, no app takes the intent or the app is in the background.
     */
    public interface Result { void result(int code, Intent data, boolean failed); }

    private static final String PREFERENCES = "vein.permissions";
    private static final String REFUSED = "refused";
    private static final String TAG = "io.github.atresnjo.vein.VeinSystemAsk";

    /** The state of `permission` now, without asking. */
    public static int allowed(String permission) {
        Activity a = Vein.activity;
        Context c = a == null ? null : a.getApplicationContext();
        if (c == null) return UNAVAILABLE;
        if (c.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED) return GRANTED;
        if (!declared(c, permission)) return UNAVAILABLE;
        // Android still asks after a refusal while it shows a reason.
        if (a.shouldShowRequestPermissionRationale(permission)) return NOT_ASKED;
        return refused(c).contains(permission) ? DENIED : NOT_ASKED;
    }

    /** Whether the app's manifest names the permission. */
    static boolean declared(Context c, String permission) {
        try {
            PackageInfo info = c.getPackageManager().getPackageInfo(c.getPackageName(), PackageManager.GET_PERMISSIONS);
            if (info.requestedPermissions == null) return false;
            for (String p : info.requestedPermissions) if (p.equals(permission)) return true;
        } catch (PackageManager.NameNotFoundException e) {
            // Not installed as a package: nothing is declared.
        }
        return false;
    }

    /** Asks for the permissions, the system's prompt for those it still asks about, and answers their states. */
    public static void ask(String[] permissions, Allowed then) {
        VeinSystem.post(() -> {
            Activity a = Vein.activity;
            boolean asking = false;
            for (String p : permissions) { int s = allowed(p); asking |= s == NOT_ASKED; }
            if (!asking || a == null || a.isFinishing() || a.isDestroyed()) { then.allowed(states(permissions)); return; }
            Asker asker = asker(a);
            if (asker == null) { then.allowed(states(permissions)); return; }
            asker.ask(permissions, then);
        });
    }
    /** Asks also for what is settled already: from Android 14 on the user then changes which photos the app may read. */
    static void again(String[] permissions, Allowed then) {
        VeinSystem.post(() -> {
            Activity a = Vein.activity;
            Asker asker = a == null || a.isFinishing() || a.isDestroyed() ? null : asker(a);
            if (asker == null) then.allowed(states(permissions)); else asker.ask(permissions, then);
        });
    }
    static int[] states(String[] permissions) {
        int[] out = new int[permissions.length];
        for (int i = 0; i < out.length; i++) out[i] = allowed(permissions[i]);
        return out;
    }

    /** Starts `intent` from the activity and answers its result. */
    public static void start(Intent intent, Result then) {
        VeinSystem.post(() -> {
            Activity a = Vein.activity;
            if (a == null || a.isFinishing() || a.isDestroyed()) { then.result(Activity.RESULT_CANCELED, null, true); return; }
            Results r = results(a);
            if (r == null) { then.result(Activity.RESULT_CANCELED, null, true); return; }
            r.start(intent, then);
        });
    }

    // ---- For host/android/system/ask.blood

    /** Answers with the bytes: a count and each state. */
    static void ask(int ticket, String[] permissions) {
        ask(permissions, states -> {
            VeinSystem.Out o = new VeinSystem.Out();
            int[] s = states == null ? states(permissions) : states;
            o.u32(s.length);
            for (int n : s) o.u32(n);
            VeinSystem.hand(ticket, o.bytes(), null);
        });
    }
    static int state(String permission) { return allowed(permission); }
    /** Answers with the result's data and the bytes: the code and whether it failed. */
    static void start(int ticket, Intent intent) {
        start(intent, (code, data, failed) -> VeinSystem.hand(ticket, new VeinSystem.Out().u32(code).bool(failed).bytes(), data));
    }

    // ---- What the user refused for good

    private static SharedPreferences preferences(Context c) { return c.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE); }
    private static Set<String> refused(Context c) { return preferences(c).getStringSet(REFUSED, new HashSet<>()); }
    private static void remember(Activity a, String[] permissions, int[] results) {
        Set<String> refused = new HashSet<>(refused(a));
        for (int i = 0; i < permissions.length && i < results.length; i++) {
            if (results[i] != PackageManager.PERMISSION_GRANTED && !a.shouldShowRequestPermissionRationale(permissions[i])) refused.add(permissions[i]);
            else refused.remove(permissions[i]);
        }
        preferences(a).edit().putStringSet(REFUSED, refused).apply();
    }

    // ---- The fragments

    /** The activity's asking fragment, added when missing; null once the activity saved its state. */
    @SuppressWarnings("deprecation")
    private static Asker asker(Activity a) {
        android.app.FragmentManager f = a.getFragmentManager();
        if (f.isStateSaved()) return null;
        Asker asker = (Asker) f.findFragmentByTag(TAG + ".ask");
        if (asker != null) return asker;
        asker = new Asker();
        try { f.beginTransaction().add(asker, TAG + ".ask").commitNow(); } catch (IllegalStateException e) { return null; }
        return asker;
    }
    @SuppressWarnings("deprecation")
    private static Results results(Activity a) {
        android.app.FragmentManager f = a.getFragmentManager();
        if (f.isStateSaved()) return null;
        Results r = (Results) f.findFragmentByTag(TAG + ".results");
        if (r != null) return r;
        r = new Results();
        try { f.beginTransaction().add(r, TAG + ".results").commitNow(); } catch (IllegalStateException e) { Log.w(VeinSystem.TAG, "no fragment for results", e); return null; }
        return r;
    }

    /** Asks for one request after the other and answers each, through configuration changes. */
    @SuppressWarnings("deprecation")
    public static final class Asker extends android.app.Fragment {
        private static final int CODE = 0x5641;
        private final ArrayDeque<Object[]> waiting = new ArrayDeque<>();
        private boolean asking;

        @Override public void onCreate(Bundle state) { super.onCreate(state); setRetainInstance(true); }

        void ask(String[] permissions, Allowed then) { waiting.add(new Object[] { permissions, then }); next(); }
        private void next() {
            if (asking || waiting.isEmpty()) return;
            asking = true;
            requestPermissions((String[]) waiting.peek()[0], CODE);
        }
        @Override public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
            if (code != CODE) { super.onRequestPermissionsResult(code, permissions, results); return; }
            asking = false;
            Object[] r = waiting.poll();
            Activity a = getActivity();
            if (a != null) remember(a, permissions, results);
            if (r != null) ((Allowed) r[1]).allowed(states((String[]) r[0]));
            next();
        }
        /** The activity ended for good: nobody answers what waits. */
        @Override public void onDestroy() {
            super.onDestroy();
            Object[][] left = waiting.toArray(new Object[0][]);
            waiting.clear();
            for (Object[] r : left) ((Allowed) r[1]).allowed(null);
        }
    }

    /** Starts activities and hears their results: headless, kept through configuration changes. */
    @SuppressWarnings("deprecation")
    public static final class Results extends android.app.Fragment {
        private final SparseArray<Result> answers = new SparseArray<>();
        private int next = 0x5600;

        @Override public void onCreate(Bundle state) { super.onCreate(state); setRetainInstance(true); }
        @Override public void onDestroy() {
            super.onDestroy();
            for (int i = 0; i < answers.size(); i++) answers.valueAt(i).result(Activity.RESULT_CANCELED, null, true);
            answers.clear();
        }
        void start(Intent intent, Result then) {
            int code = next++;
            if (next > 0x56ff) next = 0x5600;
            answers.put(code, then);
            try {
                startActivityForResult(intent, code);
            } catch (ActivityNotFoundException e) {
                answers.remove(code);
                then.result(Activity.RESULT_CANCELED, null, true);
            } catch (RuntimeException e) {
                Log.w(VeinSystem.TAG, "cannot start the activity", e);
                answers.remove(code);
                then.result(Activity.RESULT_CANCELED, null, true);
            }
        }
        @Override public void onActivityResult(int code, int result, Intent data) {
            Result then = answers.get(code);
            if (then == null) { super.onActivityResult(code, result, data); return; }
            answers.remove(code);
            then.result(result, data, false);
        }
    }
}
