package io.github.atresnjo.vein;

import android.app.Activity;
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.HashSet;

/**
 * Whether the app is in front, and whether it is awake. iOS stops an app a few seconds after it left the screen, unless
 * something it asked for goes on; Android lets it run on, so what would only use up the battery is stopped here:
 * - in front: from the activity's onStart to its onStop, so also behind a question of the system's and while a video floats;
 * - awake: in front, or while something holds it: sound in the background, a recording or a place the app keeps going.
 * Asleep, the source `every` waits (host/android/time.blood), and the motion sensors are off.
 */
final class VeinLife {
    private VeinLife() {}

    interface Life {
        /** The app went to the background, or came back. */
        default void life(boolean front) {}
        /** Nothing holds it awake any more in the background, or it is awake again. */
        default void awake(boolean on) {}
    }

    static boolean front = true;
    private static boolean awake = true;
    private static final ArrayList<WeakReference<Life>> lives = new ArrayList<>();
    private static final HashSet<Object> holds = new HashSet<>();

    static boolean awake() { return awake; }
    /** `l` hears of it for as long as something else keeps it, or until `off`. */
    static void on(Life l) { lives.add(new WeakReference<>(l)); }
    static void off(Life l) { lives.removeIf(w -> w.get() == null || w.get() == l); }
    private static ArrayList<Life> all() {
        ArrayList<Life> out = new ArrayList<>();
        lives.removeIf(w -> { Life l = w.get(); if (l != null) out.add(l); return l == null; });
        return out;
    }

    /** `who` keeps the app awake in the background, or no longer does. */
    static void hold(Object who, boolean on) { if (on ? holds.add(who) : holds.remove(who)) settle(); }

    /** The activity shows, or no longer does. One that another one took over from says nothing any more. */
    static void turned(Activity a, boolean on) {
        if (a != Vein.activity || front == on || !on && a.isChangingConfigurations()) return;
        front = on;
        Vein.beat();
        for (Life l : all()) l.life(on);
        settle();
    }
    private static void settle() {
        boolean now = front || !holds.isEmpty();
        if (now == awake) return;
        awake = now;
        Vein.life(now ? 6 : 5);
        for (Life l : all()) l.awake(now);
    }
}
