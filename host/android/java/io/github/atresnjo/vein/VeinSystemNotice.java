package io.github.atresnjo.vein;

import android.Manifest;
import android.app.AlarmManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.RemoteInput;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.media.AudioAttributes;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.util.Base64;
import android.util.Log;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Calendar;
import java.util.Map;

/**
 * The notices the app shows itself, system/notices.blood: now, or later by the AlarmManager, again by the calendar.
 * What waits is kept, so that VeinSystemAlarm shows it while the app is not running and after a restart of the device.
 * A tap opens the app with the notice's id; a button that does not open it is heard by VeinSystemAlarm, and both reach
 * the source `notice`, which keeps them until a view listens.
 *
 * Android has no number on the app's icon: launchers mark an app that shows notices. `mobile.badge` goes with the notices
 * shown after it (Notification.Builder.setNumber), which launchers that show numbers read.
 */
final class VeinSystemNotice {
    private VeinSystemNotice() {}

    static final String ID = "vein.notice", ACTION = "vein.action", REPLY = "vein.reply";
    static final String FIRE = ".vein.NOTICE", TAP = ".vein.NOTICE_ACTION";
    private static final String CHANNEL = "vein", SILENT = "vein.silent", SOUND = "vein.sound.";
    private static final String KEPT = "vein.notices", TAPS = "vein.notices.taps";
    private static final int NUMBER = 1;

    /** What `mobile.badge` asked for. */
    static int badge;

    static NotificationManager manager(Context c) { return (NotificationManager) c.getSystemService(Context.NOTIFICATION_SERVICE); }

    // ---- notice.permission: 0 not asked, 1 denied, 2 granted

    static void permission(int request, boolean ask) {
        Context c = VeinSystem.app();
        if (Build.VERSION.SDK_INT < 33) { answer(request, c); return; }
        int s = VeinSystemAsk.allowed(Manifest.permission.POST_NOTIFICATIONS);
        if (!ask || s != VeinSystemAsk.NOT_ASKED) { answer(request, c); return; }
        VeinSystemAsk.ask(new String[] { Manifest.permission.POST_NOTIFICATIONS }, states -> answer(request, c));
    }
    private static void answer(int request, Context c) {
        int how;
        if (manager(c).areNotificationsEnabled()) how = 2;
        else if (Build.VERSION.SDK_INT >= 33 && VeinSystemAsk.allowed(Manifest.permission.POST_NOTIFICATIONS) == VeinSystemAsk.NOT_ASKED) how = 0;
        else how = 1;
        VeinSystem.reply(request, VeinSystem.DONE, new VeinSystem.Out().u32(how).bytes());
    }

    // ---- notice.show

    /** A notice as system/notices.blood wrote it. */
    static final class Spec {
        String id, title, subtitle, body, sound, group;
        long at;
        int repeat;
        boolean silent;
        String[][] actions; // id, title, opens, danger, reply
        static Spec read(byte[] bytes) {
            VeinSystem.In a = new VeinSystem.In(bytes);
            Spec s = new Spec();
            s.id = a.str(); s.title = a.str(); s.subtitle = a.str(); s.body = a.str();
            s.at = a.u64(); s.repeat = a.u32(); s.silent = a.bool(); s.sound = a.str(); s.group = a.str();
            int n = Math.max(0, Math.min(a.u32(), 16));
            s.actions = new String[n][];
            for (int i = 0; i < n; i++) s.actions[i] = new String[] { a.str(), a.str(), a.bool() ? "1" : "", a.bool() ? "1" : "", a.str() };
            return s;
        }
    }

    static void show(int request, byte[] args) {
        Context c = VeinSystem.app();
        if (!manager(c).areNotificationsEnabled()) { VeinSystem.reply(request, VeinSystem.DENIED, "the user does not allow the app's notices"); return; }
        Spec s = Spec.read(args);
        if (s.id.isEmpty()) { VeinSystem.reply(request, VeinSystem.FAILED, "a notice needs an id"); return; }
        unplan(c, s.id);
        long now = System.currentTimeMillis();
        if (s.repeat == 0 && s.at <= now) { post(c, s); VeinSystem.done(request); return; }
        keep(c).edit().putString(s.id, Base64.encodeToString(args, Base64.NO_WRAP)).apply();
        plan(c, s, now);
        VeinSystem.done(request);
    }
    static void cancel(String id) {
        Context c = VeinSystem.app();
        unplan(c, id);
        manager(c).cancel(id, NUMBER);
    }
    static void clear() {
        Context c = VeinSystem.app();
        for (String id : keep(c).getAll().keySet()) unplan(c, id);
        manager(c).cancelAll();
    }

    // ---- What waits

    private static SharedPreferences keep(Context c) { return c.getSharedPreferences(KEPT, Context.MODE_PRIVATE); }
    private static PendingIntent alarm(Context c, String id, int flags) {
        Intent i = new Intent(c, VeinSystemAlarm.class).setAction(c.getPackageName() + FIRE).putExtra(ID, id);
        return PendingIntent.getBroadcast(c, id.hashCode(), i, PendingIntent.FLAG_IMMUTABLE | flags);
    }
    private static void unplan(Context c, String id) {
        keep(c).edit().remove(id).apply();
        PendingIntent p = alarm(c, id, PendingIntent.FLAG_NO_CREATE);
        AlarmManager am = (AlarmManager) c.getSystemService(Context.ALARM_SERVICE);
        if (p != null && am != null) { am.cancel(p); p.cancel(); }
    }
    /** When it shows next: `at`, or for one that repeats the next time by the calendar after now. */
    static long next(Spec s, long now) {
        if (s.repeat == 0) return s.at;
        Calendar c = Calendar.getInstance();
        c.setTimeInMillis(s.at == 0 ? now : s.at);
        int field = s.repeat == 1 ? Calendar.HOUR_OF_DAY : s.repeat == 2 ? Calendar.DAY_OF_MONTH : s.repeat == 3 ? Calendar.WEEK_OF_YEAR : s.repeat == 4 ? Calendar.MONTH : Calendar.YEAR;
        while (c.getTimeInMillis() <= now) c.add(field, 1);
        return c.getTimeInMillis();
    }
    private static void plan(Context c, Spec s, long now) {
        AlarmManager am = (AlarmManager) c.getSystemService(Context.ALARM_SERVICE);
        if (am == null) return;
        long when = Math.max(next(s, now), now + 1000);
        PendingIntent p = alarm(c, s.id, PendingIntent.FLAG_UPDATE_CURRENT);
        if (Build.VERSION.SDK_INT < 31 || am.canScheduleExactAlarms()) am.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, when, p);
        else am.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, when, p);
    }
    /** VeinSystemAlarm: the time of a notice came. */
    static void fire(Context c, String id) {
        String kept = keep(c).getString(id, null);
        if (kept == null) return;
        Spec s = Spec.read(Base64.decode(kept, Base64.NO_WRAP));
        post(c, s);
        if (s.repeat != 0) plan(c, s, System.currentTimeMillis());
        else keep(c).edit().remove(id).apply();
    }
    /** VeinSystemAlarm: the device started again; the alarms are gone. */
    static void restart(Context c) {
        long now = System.currentTimeMillis();
        for (Map.Entry<String, ?> e : keep(c).getAll().entrySet()) {
            if (!(e.getValue() instanceof String)) continue;
            Spec s = Spec.read(Base64.decode((String) e.getValue(), Base64.NO_WRAP));
            if (s.repeat == 0 && s.at <= now) { post(c, s); keep(c).edit().remove(s.id).apply(); }
            else plan(c, s, now);
        }
    }

    // ---- Showing

    private static String channel(Context c, Spec s) {
        NotificationManager m = manager(c);
        if (s.silent) {
            if (m.getNotificationChannel(SILENT) == null) {
                NotificationChannel ch = new NotificationChannel(SILENT, "Quiet", NotificationManager.IMPORTANCE_LOW);
                ch.setSound(null, null);
                m.createNotificationChannel(ch);
            }
            return SILENT;
        }
        if (!s.sound.isEmpty()) {
            String id = SOUND + s.sound;
            if (m.getNotificationChannel(id) != null) return id;
            Uri u = sound(c, s.sound);
            if (u != null) {
                NotificationChannel ch = new NotificationChannel(id, s.sound, NotificationManager.IMPORTANCE_DEFAULT);
                ch.setSound(u, new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_NOTIFICATION).setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build());
                m.createNotificationChannel(ch);
                return id;
            }
        }
        if (m.getNotificationChannel(CHANNEL) == null) m.createNotificationChannel(new NotificationChannel(CHANNEL, "Notices", NotificationManager.IMPORTANCE_DEFAULT));
        return CHANNEL;
    }
    /** A sound the app ships, as a file the system may read: assets have none. */
    private static Uri sound(Context c, String name) {
        File f = new File(c.getFilesDir(), "vein-sounds/" + name.replace('/', '_'));
        if (!f.exists()) {
            File dir = f.getParentFile();
            if (dir != null) dir.mkdirs();
            try (InputStream in = c.getAssets().open(name)) { VeinSystemDisk.copy(in, new FileOutputStream(f)); } catch (IOException e) { return null; }
        }
        Uri u = VeinSystemFiles.uriFor(c, f);
        if (u != null) c.grantUriPermission("com.android.systemui", u, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        return u;
    }
    private static Intent opening(Context c, String id) {
        Intent i = c.getPackageManager().getLaunchIntentForPackage(c.getPackageName());
        if (i == null) i = new Intent(c, VeinActivity.class);
        return i.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP).putExtra(ID, id);
    }
    static void post(Context c, Spec s) {
        Notification.Builder b = new Notification.Builder(c, channel(c, s))
            .setSmallIcon(c.getApplicationInfo().icon)
            .setContentTitle(s.title)
            .setAutoCancel(true)
            .setWhen(System.currentTimeMillis())
            .setShowWhen(true);
        if (!s.body.isEmpty()) { b.setContentText(s.body); b.setStyle(new Notification.BigTextStyle().bigText(s.body)); }
        if (!s.subtitle.isEmpty()) b.setSubText(s.subtitle);
        if (!s.group.isEmpty()) b.setGroup(s.group);
        if (badge > 0) b.setNumber(badge);
        int code = s.id.hashCode();
        b.setContentIntent(PendingIntent.getActivity(c, code, opening(c, s.id), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        for (int k = 0; k < s.actions.length; k++) {
            String[] a = s.actions[k];
            boolean opens = !a[2].isEmpty(), replies = !a[4].isEmpty();
            int flags = PendingIntent.FLAG_UPDATE_CURRENT | (replies ? PendingIntent.FLAG_MUTABLE : PendingIntent.FLAG_IMMUTABLE);
            PendingIntent p = opens
                ? PendingIntent.getActivity(c, code + k + 1, opening(c, s.id).putExtra(ACTION, a[0]), flags)
                : PendingIntent.getBroadcast(c, code + k + 1, new Intent(c, VeinSystemAlarm.class).setAction(c.getPackageName() + TAP).putExtra(ID, s.id).putExtra(ACTION, a[0]), flags);
            Notification.Action.Builder ab = new Notification.Action.Builder(null, a[1], p);
            if (replies) ab.addRemoteInput(new RemoteInput.Builder(REPLY).setLabel(a[4]).build());
            b.addAction(ab.build());
        }
        try { manager(c).notify(s.id, NUMBER, b.build()); }
        catch (RuntimeException e) { Log.w(VeinSystem.TAG, "cannot show the notice " + s.id, e); }
    }

    // ---- Answers

    private static byte[] tap(String id, String action, CharSequence reply) {
        return new VeinSystem.Out().str(id).str(action == null ? "" : action).str(reply == null ? "" : reply.toString()).bytes();
    }
    private static CharSequence reply(Intent i) {
        Bundle r = RemoteInput.getResultsFromIntent(i);
        return r == null ? null : r.getCharSequence(REPLY);
    }
    /** The activity was opened by a notice: true when this intent is one. */
    static boolean tapped(Intent i) {
        String id = i.getStringExtra(ID);
        if (id == null) return false;
        VeinSystem.mail("notice", tap(id, i.getStringExtra(ACTION), reply(i)));
        CharSequence r = reply(i);
        if (r != null) manager(VeinSystem.app()).cancel(id, NUMBER);
        return true;
    }
    /** VeinSystemAlarm: a button that does not open the app. Kept until the app runs and a view listens. */
    static void heard(Context c, Intent i) {
        String id = i.getStringExtra(ID);
        if (id == null) return;
        manager(c).cancel(id, NUMBER);
        byte[] b = tap(id, i.getStringExtra(ACTION), reply(i));
        if (VeinSystem.live) { VeinSystem.mail("notice", b); return; }
        SharedPreferences p = c.getSharedPreferences(TAPS, Context.MODE_PRIVATE);
        p.edit().putString(Long.toString(System.nanoTime()), Base64.encodeToString(b, Base64.NO_WRAP)).apply();
    }
    /** Taps that came while the app was not running. */
    static void waiting(Context c) {
        SharedPreferences p = c.getSharedPreferences(TAPS, Context.MODE_PRIVATE);
        Map<String, ?> all = p.getAll();
        if (all.isEmpty()) return;
        java.util.TreeMap<String, ?> sorted = new java.util.TreeMap<>(all);
        for (Object v : sorted.values()) if (v instanceof String) VeinSystem.mail("notice", Base64.decode((String) v, Base64.NO_WRAP));
        p.edit().clear().apply();
    }
}
