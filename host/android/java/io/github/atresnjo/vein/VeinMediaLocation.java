package io.github.atresnjo.vein;

import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.location.LocationRequest;
import android.os.Build;
import android.os.Bundle;
import android.os.Looper;
import android.os.SystemClock;
import java.util.ArrayList;

/**
 * mobile/location.blood's `locate` and `follow_location`, and the map's blue dot: Android's own LocationManager, without
 * Google's services. From Android 12 on it mixes satellites and networks itself; before that both are asked, and a
 * network's guess is left out while the satellites answer.
 */
final class VeinMediaLocation {
    private VeinMediaLocation() {}

    interface Heard {
        void at(Location l);
        /** `denied`: the user, or the device's settings, do not allow it. */
        void lost(String words, boolean denied);
    }

    /** Tells of each new position until it is stopped. The app must have the permission already. Main thread. */
    static final class Finder implements VeinMedia.Stop, LocationListener, VeinLife.Life {
        private final int accuracy;
        private final float meters;
        private Heard heard;
        private LocationManager from;
        private long satellites;

        /** `accuracy`: 0 the best, 1 ten meters, 2 a hundred, 3 a kilometer. */
        Finder(int accuracy, float meters, Heard heard) { this.accuracy = accuracy; this.meters = Math.max(0, meters); this.heard = heard; }

        void start() {
            from = Vein.context.getSystemService(LocationManager.class);
            if (from == null) { lost("this device knows no places", false); return; }
            if (!from.isLocationEnabled()) { lost("location is turned off in the device's settings", true); return; }
            long every = accuracy == 0 ? 1000 : accuracy == 1 ? 2000 : 10000;
            boolean any = false;
            try {
                if (Build.VERSION.SDK_INT >= 31 && from.hasProvider(LocationManager.FUSED_PROVIDER)) {
                    LocationRequest q = new LocationRequest.Builder(every)
                        .setQuality(accuracy <= 1 ? LocationRequest.QUALITY_HIGH_ACCURACY : accuracy == 2 ? LocationRequest.QUALITY_BALANCED_POWER_ACCURACY : LocationRequest.QUALITY_LOW_POWER)
                        .setMinUpdateDistanceMeters(meters)
                        .build();
                    from.requestLocationUpdates(LocationManager.FUSED_PROVIDER, q, Vein.context.getMainExecutor(), this);
                    return;
                }
                for (String p : providers()) {
                    from.requestLocationUpdates(p, every, meters, this, Looper.getMainLooper());
                    any = true;
                }
            } catch (SecurityException e) { lost("location is not allowed", true); return; }
            if (!any) lost("nothing here can tell where the device is", false);
        }
        private ArrayList<String> providers() {
            ArrayList<String> all = new ArrayList<>();
            boolean fine = VeinSystemAsk.allowed("android.permission.ACCESS_FINE_LOCATION") == VeinSystemAsk.GRANTED;
            boolean net = from.getAllProviders().contains(LocationManager.NETWORK_PROVIDER), sky = fine && from.getAllProviders().contains(LocationManager.GPS_PROVIDER);
            if (net) all.add(LocationManager.NETWORK_PROVIDER);
            if (sky && (accuracy <= 1 || !net)) all.add(LocationManager.GPS_PROVIDER);
            return all;
        }
        /** A position no older than a few seconds, when the system has one. */
        Location recent() {
            Location best = null;
            try {
                for (String p : from.getAllProviders()) {
                    Location l = from.getLastKnownLocation(p);
                    if (l == null || SystemClock.elapsedRealtimeNanos() - l.getElapsedRealtimeNanos() > 15_000_000_000L) continue;
                    if (best == null || l.getAccuracy() < best.getAccuracy()) best = l;
                }
            } catch (SecurityException e) { /* none it may know */ }
            return best;
        }

        /**
         * What the app follows rests in the background, unless its MANIFEST names ACCESS_BACKGROUND_LOCATION and the user
         * allowed that (`ask(.LocationAlways)`).
         */
        void follow() { VeinLife.on(this); start(); life(VeinLife.front); }
        private boolean rests;
        @Override public void life(boolean front) {
            if (heard == null || from == null) return;
            boolean keeps = VeinSystemAsk.declared(Vein.context, "android.permission.ACCESS_BACKGROUND_LOCATION") && VeinMedia.may("location_always");
            VeinLife.hold(this, !front && keeps);
            if (!front && !keeps) { rests = true; from.removeUpdates(this); }
            else if (rests) { rests = false; start(); }
        }

        @Override public void stop() {
            heard = null;
            VeinLife.hold(this, false);
            if (from != null) from.removeUpdates(this);
        }
        private void lost(String words, boolean denied) { if (heard != null) heard.lost(words, denied); }

        @Override public void onLocationChanged(Location l) {
            long now = SystemClock.elapsedRealtime();
            if (LocationManager.GPS_PROVIDER.equals(l.getProvider())) satellites = now;
            else if (LocationManager.NETWORK_PROVIDER.equals(l.getProvider()) && satellites != 0 && now - satellites < 10000) return;
            if (heard != null) heard.at(l);
        }
        // Before Android 11 these three have no body of their own.
        @Override public void onProviderDisabled(String p) { if (from != null && !from.isLocationEnabled()) lost("location is turned off in the device's settings", true); }
        @Override public void onProviderEnabled(String p) {}
        @SuppressWarnings("deprecation") @Override public void onStatusChanged(String p, int status, Bundle more) {}
    }

    /** mobile/location.blood's `Position`. */
    static byte[] bytes(Location l) {
        return new VeinMedia.Out()
            .f64(l.getLatitude()).f64(l.getLongitude())
            .f32(l.hasAccuracy() ? l.getAccuracy() : -1)
            .f32(l.hasAltitude() ? (float) l.getAltitude() : -1)
            .f32(l.hasVerticalAccuracy() ? l.getVerticalAccuracyMeters() : -1)
            .f32(l.hasBearing() ? l.getBearing() : -1)
            .f32(l.hasSpeed() ? l.getSpeed() : -1)
            .f64(l.getTime())
            .done();
    }

    /** One position: the first that is close enough, or after a while the best there was. */
    static void locate(int request, VeinMedia.Args a) {
        int accuracy = a.u32();
        VeinMedia.permit("location", ok -> {
            if (!ok) { VeinMedia.replyText(request, VeinMedia.DENIED, "location is not allowed"); return; }
            new Once(request, accuracy).start();
        });
    }
    private static final class Once implements Heard {
        private static final float[] CLOSE = { 20, 30, 150, 3000 };
        private final int request;
        private final float close;
        private final Finder finder;
        private Location best;
        private boolean over;
        Once(int request, int accuracy) { this.request = request; close = CLOSE[Math.min(Math.max(accuracy, 0), 3)]; finder = new Finder(accuracy, 0, this); }
        void start() {
            finder.start();
            if (over) return;
            Location l = finder.recent();
            if (l != null) at(l);
            Vein.main.postDelayed(() -> { if (best != null) end(VeinMedia.DONE, bytes(best)); }, 8000);
            Vein.main.postDelayed(() -> end(VeinMedia.FAILED, VeinMedia.utf8("no position was found")), 30000);
        }
        private long begun = SystemClock.elapsedRealtime();
        @Override public void at(Location l) {
            if (best == null || !l.hasAccuracy() || l.getAccuracy() <= best.getAccuracy()) best = l;
            if (best.hasAccuracy() && best.getAccuracy() <= close || SystemClock.elapsedRealtime() - begun >= 8000) end(VeinMedia.DONE, bytes(best));
        }
        @Override public void lost(String words, boolean denied) { end(denied ? VeinMedia.DENIED : VeinMedia.FAILED, VeinMedia.utf8(words)); }
        private void end(int status, byte[] body) {
            if (over) return;
            over = true;
            finder.stop();
            VeinMedia.reply(request, status, body);
        }
    }

    /** Each position while the source is there. */
    static VeinMedia.Stop follow(long ticket, VeinMedia.Args a) {
        int accuracy = a.u32();
        float meters = a.f32();
        VeinMedia.Stop[] me = new VeinMedia.Stop[1];
        VeinMedia.Alive alive = VeinMedia.source(ticket, me);
        Finder f = new Finder(accuracy, meters, new Heard() {
            @Override public void at(Location l) { VeinMedia.emit(alive, ticket, VeinMedia.ON_LOCATED, 0, bytes(l)); }
            @Override public void lost(String words, boolean denied) { VeinMedia.emit(alive, ticket, VeinMedia.ON_LOCATE_FAIL, 0, VeinMedia.utf8(words)); }
        });
        me[0] = f;
        // The source is there once this returns.
        Vein.main.post(() -> {
            if (!alive.alive()) return;
            VeinMedia.permit("location", ok -> { if (!alive.alive()) return; if (ok) f.follow(); else f.lost("location is not allowed", true); });
        });
        return f;
    }
}
