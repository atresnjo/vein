package io.github.atresnjo.vein;

import android.app.Activity;
import android.os.Build;
import android.os.Debug;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;
import android.view.FrameMetrics;
import android.view.Window;
import java.util.ArrayList;
import java.util.Arrays;

/**
 * The performance monitor of system/monitor.blood, as on iOS only in the log: once a second a line of what the frames
 * cost, from the system's FrameMetrics of the window. A frame counts when the window drew. Android tells the main
 * thread's part of a frame but not Vein's own share of it, which reads 0. Turned off, nothing measures.
 */
final class VeinSystemMonitor {
    private VeinSystemMonitor() {}

    private static int mode; // 0 off, 1 hidden, 2 pill, 3 panel: a phone has the log alone
    /** The tickets of the sources (`Vein.ticket`). */
    private static final ArrayList<Long> slots = new ArrayList<>();
    private static HandlerThread thread;
    private static Window.OnFrameMetricsAvailableListener heard;
    /** Of the last 120 frames: the main thread's work in milliseconds, and whether each was later than a refresh. */
    private static final float[] work = new float[120];
    private static final boolean[] late = new boolean[120];
    private static int count, next, second;
    private static byte[] last;

    static void set(int how) {
        int was = mode;
        mode = Math.max(0, Math.min(3, how));
        if ((was == 0) != (mode == 0)) { if (mode == 0) off(); else on(); }
        last = body(false, 0, 0, 0, 0, 0);
        for (long t : slots) VeinSystem.emit(t, 0, 0, last);
    }
    static VeinSystem.Source listen(long ticket) {
        slots.add(ticket);
        VeinSystem.emit(ticket, 0, 0, last != null ? last : body(false, 0, 0, 0, 0, 0));
        return () -> slots.remove(Long.valueOf(ticket));
    }

    @SuppressWarnings("deprecation")
    private static float hz() {
        Activity a = Vein.activity;
        if (a == null) return 0;
        android.view.Display d = Build.VERSION.SDK_INT >= 30 ? a.getDisplay() : a.getWindowManager().getDefaultDisplay();
        return d == null ? 0 : d.getRefreshRate();
    }
    private static void on() {
        Activity a = Vein.activity;
        if (a == null) return;
        thread = new HandlerThread("vein.monitor");
        thread.start();
        count = 0; next = 0; second = 0;
        heard = (w, m, dropped) -> {
            if (m.getMetric(FrameMetrics.FIRST_DRAW_FRAME) == 1) return;
            long ns = m.getMetric(FrameMetrics.UNKNOWN_DELAY_DURATION) + m.getMetric(FrameMetrics.INPUT_HANDLING_DURATION) + m.getMetric(FrameMetrics.ANIMATION_DURATION)
                + m.getMetric(FrameMetrics.LAYOUT_MEASURE_DURATION) + m.getMetric(FrameMetrics.DRAW_DURATION) + m.getMetric(FrameMetrics.SYNC_DURATION);
            long total = m.getMetric(FrameMetrics.TOTAL_DURATION);
            float hz = hz();
            synchronized (work) {
                work[next] = ns / 1e6f;
                late[next] = hz > 0 && total > 1e9 / hz;
                next = (next + 1) % 120;
                if (count < 120) count++;
                second++;
            }
        };
        a.getWindow().addOnFrameMetricsAvailableListener(heard, new Handler(thread.getLooper()));
        VeinSystem.main.removeCallbacks(BEAT);
        VeinSystem.main.postDelayed(BEAT, 1000);
    }
    private static void off() {
        VeinSystem.main.removeCallbacks(BEAT);
        Activity a = Vein.activity;
        if (a != null && heard != null) try { a.getWindow().removeOnFrameMetricsAvailableListener(heard); } catch (RuntimeException e) { /* not there */ }
        heard = null;
        if (thread != null) thread.quitSafely();
        thread = null;
    }
    /** One runnable, so that turning it off and on again within a second leaves one beat, not two. */
    private static final Runnable BEAT = VeinSystemMonitor::beat;
    /** Once a second while it is on. */
    private static void beat() {
        if (mode == 0) return;
        float fps, dropped, mean;
        float[] sorted;
        synchronized (work) {
            fps = second;
            second = 0;
            int lates = 0;
            float all = 0;
            sorted = Arrays.copyOf(work, count);
            for (int i = 0; i < count; i++) { all += work[i]; if (late[i]) lates++; }
            dropped = count == 0 ? 0 : lates / (float) count;
            mean = count == 0 ? 0 : all / count;
        }
        Arrays.sort(sorted);
        float hz = hz();
        Debug.MemoryInfo mi = new Debug.MemoryInfo();
        Debug.getMemoryInfo(mi);
        long memory = mi.getTotalPss() * 1024L;
        float p50 = sorted.length == 0 ? 0 : sorted[(sorted.length - 1) / 2];
        float p95 = sorted.length == 0 ? 0 : sorted[Math.max(0, (int) Math.ceil(sorted.length * 0.95) - 1)];
        float most = sorted.length == 0 ? 0 : sorted[sorted.length - 1];
        Log.i(VeinSystem.TAG, String.format(java.util.Locale.ROOT, "monitor: %.0f fps of %.0f Hz, %.0f%% dropped, main %.1f/%.1f/%.1f/%.1f ms, memory %.1f MB",
            fps, hz, dropped * 100, mean, p50, p95, most, memory / 1048576.0));
        last = body(true, fps, hz, dropped, mean, memory);
        for (long t : slots) VeinSystem.emit(t, 0, 0, last);
        VeinSystem.main.postDelayed(BEAT, 1000);
    }
    private static byte[] body(boolean readings, float fps, float hz, float dropped, float main, long memory) {
        return new VeinSystem.Out().u32(mode).bool(readings).f32(fps).f32(hz).f32(dropped).f32(main).f32(0).f32(0).u64(memory).bytes();
    }
}
