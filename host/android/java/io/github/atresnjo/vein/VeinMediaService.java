package io.github.atresnjo.vein;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import java.util.HashMap;

/**
 * Keeps the app alive while a player with `background` plays, or a recording goes on that the app keeps in the background:
 * a service in the foreground, with the notification Android asks of one. It is started while the app is in front, as
 * Android 12 and later want, and ends when nothing needs it any longer. The manifest names it for apps with `video` in
 * USES, or with FOREGROUND_SERVICE_MICROPHONE in MANIFEST.
 */
public final class VeinMediaService extends Service {
    static final int PLAY = 1, RECORD = 2;
    private static final HashMap<Object, Integer> wants = new HashMap<>();
    /** What it was started for; 0 while it is not. */
    private static int started;
    private static VeinMediaService running;

    /** What `who` needs it for now: PLAY, RECORD, or 0 for nothing. */
    static void keep(Object who, int what) {
        if (what == 0) wants.remove(who); else wants.put(who, what);
        keep();
    }
    private static int wanted() { int all = 0; for (int w : wants.values()) all |= w; return all; }
    private static void keep() {
        Context c = Vein.context;
        if (c == null) return;
        int all = wanted();
        if (all == 0) {
            // One that has not begun yet ends itself once it has: Android ends an app whose service it stops before.
            if (running != null) running.stopSelf();
            return;
        }
        if ((started & all) == all || !VeinLife.front) return; // only from the front; what goes on keeps it from there
        try { c.startForegroundService(new Intent(c, VeinMediaService.class)); started = all; }
        catch (RuntimeException e) { VeinMedia.complain("background", e); }
    }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        int all = wanted();
        boolean records = (all & RECORD) != 0;
        String channel = records ? "vein.record" : "vein.media";
        NotificationManager m = getSystemService(NotificationManager.class);
        if (m != null) m.createNotificationChannel(new NotificationChannel(channel, records ? "Recording" : "Playing", NotificationManager.IMPORTANCE_LOW));
        Intent open = getPackageManager().getLaunchIntentForPackage(getPackageName());
        PendingIntent tap = open == null ? null : PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        CharSequence name = getApplicationInfo().loadLabel(getPackageManager());
        Notification n = new Notification.Builder(this, channel)
            .setSmallIcon(records ? android.R.drawable.ic_btn_speak_now : android.R.drawable.ic_media_play)
            .setContentTitle(name)
            .setContentIntent(tap)
            .setOngoing(true)
            .setCategory(records ? Notification.CATEGORY_SERVICE : Notification.CATEGORY_TRANSPORT)
            .build();
        try {
            // Before Android 11 there is no kind for the microphone: then it is of all the kinds the manifest names.
            if (Build.VERSION.SDK_INT >= 30) startForeground(1, n, (records ? ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE : 0) | (records && (all & PLAY) == 0 ? 0 : ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK));
            else startForeground(1, n);
        } catch (RuntimeException e) { VeinMedia.complain("background", e); wants.clear(); }
        running = this;
        if (wants.isEmpty()) stopSelf();
        return START_NOT_STICKY;
    }
    @Override public void onDestroy() { running = null; started = 0; super.onDestroy(); keep(); }
    @Override public IBinder onBind(Intent i) { return null; }
}
