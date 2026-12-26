package io.github.atresnjo.vein;

import java.util.ArrayDeque;
import java.util.HashMap;

/**
 * Whose turn it is for the app's work off the main thread (vein/work.blood): one thread does the jobs in the order they
 * were asked for. It starts with the first job and ends when none came for ten seconds, so an app without work has
 * none. The jobs and what comes of them stay in Blood's boxes; host/android/system/work.blood opens them.
 */
final class VeinSystemWork {
    private VeinSystemWork() {}

    private static final int DO = 0, DROP_JOB = 1, DROP_MADE = 2;
    private static final long REFUSED = -1L;

    private static final class Job { String key; long box; }

    /** By key, the only job whose message is wanted. Main thread. */
    private static final HashMap<String, Job> newest = new HashMap<>();
    /** The jobs that wait, and whether the thread is there: under their own lock. */
    private static final ArrayDeque<Job> waiting = new ArrayDeque<>();
    private static boolean there;

    /** `work`: a key and a box; a box of 0 drops the work of that key. */
    static void asked(VeinSystem.In a) {
        Job j = new Job();
        j.key = a.str();
        j.box = a.u64();
        boolean keyed = !j.key.isEmpty();
        if (keyed) { Job was = newest.remove(j.key); if (was != null) forget(was); }
        if (j.box == 0) return;
        if (keyed) newest.put(j.key, j);
        boolean start;
        synchronized (waiting) {
            waiting.addLast(j);
            start = !there;
            there = true;
            waiting.notifyAll();
        }
        if (start) {
            Thread t = new Thread(null, VeinSystemWork::work, "vein.work", 8L << 20); // the main thread's stack, as the same code runs on both
            t.setDaemon(true);
            t.start();
        }
    }

    /** Nothing comes of `was` any more: a job that waits is dropped; one being done lets go of its message in `made`. */
    private static void forget(Job was) {
        boolean found;
        synchronized (waiting) { found = waiting.remove(was); }
        if (found) VeinSystem.labor(DROP_JOB, was.box);
    }

    /** The thread's loop. */
    private static void work() {
        while (true) {
            Job j;
            synchronized (waiting) {
                long until = System.currentTimeMillis() + 10000;
                while (waiting.isEmpty()) {
                    long wait = until - System.currentTimeMillis();
                    if (wait <= 0) break;
                    try { waiting.wait(wait); } catch (InterruptedException e) { break; }
                }
                j = waiting.pollFirst();
                if (j == null) there = false;
            }
            if (j == null) break;
            long box = VeinSystem.labor(DO, j.box);
            Job done = j;
            VeinSystem.main.post(() -> made(done, box));
        }
        VeinSystem.leave();
    }

    /** On the main thread, with the box of the message. */
    private static void made(Job j, long box) {
        boolean keyed = !j.key.isEmpty();
        boolean wanted = !keyed || newest.get(j.key) == j;
        if (wanted && keyed) newest.remove(j.key);
        if (box == REFUSED) return;
        if (wanted) Vein.app(VeinSystem.EV_WORK, new VeinSystem.Out().u64(box).bytes());
        else VeinSystem.labor(DROP_MADE, box);
    }
}
