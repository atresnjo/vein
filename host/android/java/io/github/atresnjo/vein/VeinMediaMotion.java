package io.github.atresnjo.vein;

import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;

/**
 * mobile/sensors.blood's `on_motion`: Android's sensors, in the units and directions the app knows from iOS. Both have x
 * to the right, y to the top and z out of the screen, but what lies on a table reads 9.8 m/s² upwards here and -1 g there.
 * They are off while the app sleeps in the background.
 */
final class VeinMediaMotion {
    private VeinMediaMotion() {}

    /** `kind`: 0 with gravity, 1 without it, 2 gravity, 3 turning, 4 the magnetic field, 5 roll, pitch and yaw. */
    static VeinMedia.Stop start(long ticket, VeinMedia.Args a) {
        int kind = a.u32();
        int every = Math.max(a.u32(), 10);
        SensorManager m = Vein.context.getSystemService(SensorManager.class);
        Sensor s = m == null ? null : m.getDefaultSensor(sensor(kind));
        if (s == null && kind == 5 && m != null) s = m.getDefaultSensor(Sensor.TYPE_ROTATION_VECTOR);
        VeinMedia.Stop[] me = new VeinMedia.Stop[1];
        VeinMedia.Alive alive = VeinMedia.source(ticket, me);
        if (s == null) {
            me[0] = () -> {};
            // The source is there once this returns.
            Vein.main.post(() -> VeinMedia.emit(alive, ticket, VeinMedia.ON_MOTION_FAIL, 0, VeinMedia.utf8("there is no " + name(kind))));
            return me[0];
        }
        SensorEventListener heard = new SensorEventListener() {
            private final float[] turn = new float[9];
            private long last;
            @Override public void onSensorChanged(SensorEvent e) {
                // Another app may have the sensor run faster.
                if (last != 0 && e.timestamp - last < every * 800_000L) return;
                last = e.timestamp;
                float x = e.values[0], y = e.values[1], z = e.values[2];
                if (kind <= 2) {
                    x /= -SensorManager.GRAVITY_EARTH;
                    y /= -SensorManager.GRAVITY_EARTH;
                    z /= -SensorManager.GRAVITY_EARTH;
                } else if (kind == 5) {
                    SensorManager.getRotationMatrixFromVector(turn, e.values);
                    // Turned about z, then x, then y, as Core Motion has it.
                    x = (float) Math.atan2(-turn[6], turn[8]);
                    y = (float) Math.asin(Math.max(-1, Math.min(1, turn[7])));
                    z = (float) Math.atan2(-turn[1], turn[4]);
                }
                VeinMedia.emit(alive, ticket, VeinMedia.ON_MOTION, 0, new VeinMedia.Out().f32(x).f32(y).f32(z).done());
            }
            @Override public void onAccuracyChanged(Sensor s, int accuracy) {}
        };
        Sensor of = s;
        VeinLife.Life life = new VeinLife.Life() {
            @Override public void awake(boolean on) { if (on) m.registerListener(heard, of, every * 1000, Vein.main); else m.unregisterListener(heard); }
        };
        if (VeinLife.awake()) life.awake(true);
        VeinLife.on(life);
        me[0] = () -> { VeinLife.off(life); m.unregisterListener(heard); };
        return me[0];
    }
    private static int sensor(int kind) {
        switch (kind) {
            case 0: return Sensor.TYPE_ACCELEROMETER;
            case 1: return Sensor.TYPE_LINEAR_ACCELERATION;
            case 2: return Sensor.TYPE_GRAVITY;
            case 3: return Sensor.TYPE_GYROSCOPE;
            case 4: return Sensor.TYPE_MAGNETIC_FIELD;
            default: return Sensor.TYPE_GAME_ROTATION_VECTOR;
        }
    }
    private static String name(int kind) { return kind == 0 ? "accelerometer" : kind == 3 ? "gyroscope" : kind == 4 ? "magnetometer" : "motion sensor"; }
}
