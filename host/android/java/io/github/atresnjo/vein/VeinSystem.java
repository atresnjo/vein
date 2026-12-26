package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.util.SparseArray;
import android.view.View;
import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;

/**
 * The system's services of part A4: files, settings, secrets, the network, notices, sharing, the clipboard and the rest
 * that docs/android.md gives A4. host/android/system registers each service, source and facet and hands its name, its
 * request or slot and its argument bytes here, as system/*.blood wrote them; the answers go back through Vein.event, as
 * EV_REPLY for a request and EV_CUSTOM for a source, in the bytes system/*.blood reads.
 *
 * Every method here is for the main thread, unless it says otherwise. Work that waits (the disk, the network, the
 * Keystore) runs on threads of its own, and its answer is posted back to the main thread.
 */
public final class VeinSystem {
    private VeinSystem() {}

    static final int EV_REPLY = 8, EV_CUSTOM = 16, EV_WORK = 17;
    /** The statuses of system/reply.blood. */
    static final int DONE = 0, NOTHING = 1, CANCELLED = 2, DENIED = 3, UNSUPPORTED = 4, OFFLINE = 5, TIMED_OUT = 6, FAILED = 7;

    static final String TAG = "vein";
    /** The host runs and its activity began: what VeinSystemAlarm hears can go to the app at once. */
    static volatile boolean live;
    static final Handler main = new Handler(Looper.getMainLooper());

    // ---- What host/android/system registers

    /** A part of the host's Blood gets its answer: `ticket` of host.android.system.ticket, the bytes and an object. */
    static native void hand(int ticket, byte[] bytes, Object extra);
    /** Has the app's Blood do what vein/work.blood names with a box, on the thread that calls it. */
    static native long labor(int what, long box);
    /** The calling thread needs none of Blood's memory any more. */
    static native void leave();

    // ---- The app

    /** The activity, once it began. */
    static Activity activity() { return Vein.activity; }
    /** The application's context: for what outlives an activity. */
    static Context app() { Activity a = Vein.activity; return a == null ? null : a.getApplicationContext(); }
    static boolean onMain() { return Looper.myLooper() == Looper.getMainLooper(); }
    static void post(Runnable r) { if (onMain()) r.run(); else main.post(r); }

    private static ThreadFactory named(String name) {
        return r -> { Thread t = new Thread(r, name); t.setDaemon(true); return t; };
    }
    /** For the network: as many threads as there are requests waiting. */
    static final ExecutorService net = Executors.newCachedThreadPool(named("vein.net"));
    /** For the disk, one after the other in the order they were asked for. */
    static final ExecutorService disk = Executors.newSingleThreadExecutor(named("vein.disk"));

    // ---- Answers

    /** The answer to a request of `Cmds.call`; none for request 0. Any thread. */
    static void reply(int request, int status, byte[] body) {
        if (request == 0) return;
        post(() -> Vein.reply(request, status, body == null ? new byte[0] : body));
    }
    static void reply(int request, int status, String words) { reply(request, status, utf8(words)); }
    static void done(int request) { reply(request, DONE, (byte[]) null); }
    /** What a source tells: `code` is its ON_* of system/*.blood, `ticket` the one `start` gave it. Nothing once it
     *  stopped. Any thread. */
    static void emit(long ticket, int code, float b, byte[] body) {
        post(() -> Vein.later(ticket, EV_CUSTOM, code, b, body == null ? new byte[0] : body));
    }
    /** An event of the node whose view `node` is, such as a drop on it; nothing once it is no node's. Any thread. */
    static void say(View node, int code, float b, byte[] body) {
        post(() -> Vein.event(node, EV_CUSTOM, code, b, body == null ? new byte[0] : body));
    }
    static byte[] utf8(String s) { return s == null ? new byte[0] : s.getBytes(StandardCharsets.UTF_8); }
    /** What went wrong, in words, for an answer. */
    static String why(Throwable e) {
        String m = e.getMessage();
        return m == null || m.isEmpty() ? e.getClass().getSimpleName() : m;
    }

    // ---- What Blood hands over

    /** A service of `Cmds.call` or `View.tell`. */
    static void call(String name, int request, byte[] args) {
        In a = new In(args);
        try {
            switch (name) {
                case "http": VeinSystemWeb.fetch(request, a); return;
                case "http.cancel": VeinSystemWeb.cancel(a.str()); return;
                case "socket.send": VeinSystemSocket.send(a); return;
                case "socket.close": VeinSystemSocket.close(a); return;
                case "tcp.send": VeinSystemSocket.tcpSend(request, a); return;
                case "tcp.end": VeinSystemSocket.tcpEnd(a); return;
                case "tcp.hold": VeinSystemSocket.tcpHold(a); return;
                case "tcp.close": VeinSystemSocket.tcpClose(a); return;
                case "network": VeinSystemState.network.call(request); return;
                case "file.read": VeinSystemDisk.read(request, a); return;
                case "file.write": VeinSystemDisk.write(request, a); return;
                case "file.delete": VeinSystemDisk.delete(request, a); return;
                case "file.folder": VeinSystemDisk.folder(request, a); return;
                case "file.move": VeinSystemDisk.move(request, a); return;
                case "file.list": VeinSystemDisk.list(request, a); return;
                case "setting.set": { String n = a.str(); VeinSystemSecret.set(n, a.str()); return; }
                case "setting.unset": VeinSystemSecret.unset(a.str()); return;
                case "setting.clear": VeinSystemSecret.clear(); return;
                case "setting.all": VeinSystemSecret.all(request); return;
                case "secret.keep": VeinSystemSecret.keep(request, a); return;
                case "secret.get": VeinSystemSecret.get(request, a); return;
                case "secret.forget": VeinSystemSecret.forget(request, a.str()); return;
                case "biometry": VeinSystemSecret.biometry(request); return;
                case "biometry.confirm": VeinSystemSecret.confirm(request, a); return;
                case "clipboard.read": VeinSystemShare.read(request, a); return;
                case "clipboard.write": VeinSystemShare.write(a); return;
                case "clipboard": VeinSystemShare.clipboard.call(request); return;
                case "pick": VeinSystemShare.pick(request, a); return;
                case "pick.save": VeinSystemShare.save(request, a); return;
                case "pick.reopen": VeinSystemShare.reopen(request, a.str()); return;
                case "pick.release": VeinSystemShare.release(a.str()); return;
                case "share": VeinSystemShare.share(request, a); return;
                case "notice.permission": VeinSystemNotice.permission(request, a.bool()); return;
                case "notice.show": VeinSystemNotice.show(request, args); return;
                case "notice.cancel": VeinSystemNotice.cancel(a.str()); return;
                case "notice.clear": VeinSystemNotice.clear(); return;
                case "about": VeinSystemApp.about(request); return;
                case "open": VeinSystemApp.open(request, a.str()); return;
                case "appear": { int how = a.u32(); VeinSystemApp.appear(how, a.u32() != 0); return; }
                case "haptic": VeinSystemApp.haptic(a.u32()); return;
                case "locale": VeinSystemState.locale.call(request); return;
                case "locale.dates": VeinSystemApp.dates(request, a.str()); return;
                case "i18n.language": VeinSystemState.language(a.str()); return;
                case "power": VeinSystemState.power.call(request); return;
                case "monitor": VeinSystemMonitor.set(a.u32()); return;
                case "work": VeinSystemWork.asked(a); return;
                case "host": return; // an app on its own has nobody to tell
                case "mobile.status_bar": { int how = a.u32(); VeinSystemApp.statusBar(how, a.bool()); return; }
                case "mobile.home_indicator": VeinSystemApp.homeIndicator(a.bool()); return;
                case "mobile.turn": VeinSystemApp.turn(a.u32()); return;
                case "mobile.awake": VeinSystemApp.awake(a.bool()); return;
                case "mobile.badge": VeinSystemNotice.badge = a.u32(); return;
                case "mobile.review": once("mobile.review", "Android asks for a review only through Google Play's library, which Vein leaves out"); return;
                case "mobile.settings": VeinSystemApp.settings(); return;
                case "mobile.browse": VeinSystemApp.browse(request, a.str()); return;
                case "mobile.push": case "mobile.push_close":
                    reply(request, UNSUPPORTED, "push needs Google's Firebase and an account, which Vein on Android leaves out");
                    return;
                case "mobile.push_show": case "mobile.push_show_thread": return;
                default: reply(request, UNSUPPORTED, "no service named " + name + " on Android");
            }
        } catch (RuntimeException e) {
            Log.w(TAG, name, e);
            reply(request, FAILED, why(e));
        }
    }
    private static final java.util.HashSet<String> said = new java.util.HashSet<>();
    /** Says once in the log what Android does not do. */
    static void once(String what, String why) { if (said.add(what)) Log.i(TAG, "not on Android: " + what + ": " + why); }

    /** What a source of `View.listen` does until its node goes: `stop` ends it. */
    interface Source { void stop(); }
    private static final SparseArray<Source> sources = new SparseArray<>();
    /** A source starts for a slot. What it tells goes with a ticket of its node (`Vein.ticket`), which ends with the
     *  node or when the source starts again with other arguments: nothing it tells after it stopped is heard. */
    static void start(String name, int slot, byte[] args) {
        In a = new In(args);
        long t = Vein.ticket(slot);
        Source s = null;
        try {
            switch (name) {
                case "http": s = VeinSystemWeb.fetching(t, a); break;
                case "events": s = VeinSystemWeb.events(t, a); break;
                case "socket": s = VeinSystemSocket.socket(t, a); break;
                case "tcp": s = VeinSystemSocket.tcp(t, a); break;
                case "file.watch": s = VeinSystemDisk.watch(t, a); break;
                case "network": s = VeinSystemState.network.source(t); break;
                case "power": s = VeinSystemState.power.source(t); break;
                case "locale": s = VeinSystemState.locale.source(t); break;
                case "clipboard": s = VeinSystemShare.clipboard.source(t); break;
                case "i18n": s = VeinSystemState.i18n(t); break;
                case "monitor": s = VeinSystemMonitor.listen(t); break;
                case "link": case "notice": case "mobile.pushed": s = mailbox(name, t); break;
                case "host": break; // nobody tells
                default: Log.i(TAG, "not on Android yet: source " + name);
            }
        } catch (RuntimeException e) {
            Log.w(TAG, name, e);
        }
        if (s != null) sources.put(slot, s);
    }
    /** The source's node went. */
    static void stop(int slot) {
        Source s = sources.get(slot);
        sources.remove(slot);
        if (s == null) return;
        try { s.stop(); } catch (RuntimeException e) { Log.w(TAG, "stop", e); }
    }

    /** A facet of A4's: 13 drop, 230 drag out, 220 share anchor. The bytes are empty when the node lost it. */
    static void facet(int id, int slot, View v, byte[] bytes) {
        switch (id) {
            case 13: VeinSystemDrop.dropping(slot, v, bytes); break;
            case 230: VeinSystemDrop.dragging(slot, v, bytes); break;
            default: // 220: a phone's share sheet comes up from the bottom
        }
    }

    /** host/android/system/colors.blood: the user's colors may be other ones; the host reads them and paints again. */
    static native void colors();
    static void recolor() { colors(); }

    // ---- Mail: what waits for a view to listen, at most 16 of a name, such as the link that launched the app

    private static final HashMap<String, ArrayDeque<byte[]>> waiting = new HashMap<>();
    /** The tickets of the sources of each name. */
    private static final HashMap<String, ArrayList<Long>> hearing = new HashMap<>();
    /** Tells those that listen to `name`, or keeps it for the first that will. */
    static void mail(String name, byte[] body) {
        post(() -> {
            ArrayList<Long> all = hearing.get(name);
            if (all != null && !all.isEmpty()) { for (long t : new ArrayList<>(all)) emit(t, 0, 0, body); return; }
            ArrayDeque<byte[]> q = waiting.get(name);
            if (q == null) waiting.put(name, q = new ArrayDeque<>());
            if (q.size() == 16) q.removeFirst();
            q.addLast(body);
        });
    }
    /** A source of mail. */
    static Source mailbox(String name, long ticket) {
        ArrayList<Long> tickets = hearing.get(name);
        if (tickets == null) hearing.put(name, tickets = new ArrayList<>());
        tickets.add(ticket);
        ArrayDeque<byte[]> q = waiting.remove(name);
        if (q != null) for (byte[] b : q) emit(ticket, 0, 0, b);
        ArrayList<Long> all = tickets;
        return () -> all.remove(Long.valueOf(ticket));
    }

    // ---- Fields, in the order Blood's put_* wrote them

    /** Reads what system/*.blood wrote: numbers of four bytes, little-endian, and texts and bytes as a length, the bytes and zeros to four. Reading past the end gives zeros. */
    static final class In {
        private final ByteBuffer b;
        In(byte[] bytes) { b = ByteBuffer.wrap(bytes == null ? new byte[0] : bytes).order(ByteOrder.LITTLE_ENDIAN); }
        int u32() { return b.remaining() >= 4 ? b.getInt() : 0; }
        boolean bool() { return u32() != 0; }
        float f32() { return Float.intBitsToFloat(u32()); }
        long u64() { long low = u32() & 0xFFFFFFFFL; return low | ((long) u32() << 32); }
        byte[] blob() {
            int n = u32();
            if (n <= 0 || n > b.remaining()) { if (n != 0) b.position(b.limit()); return new byte[0]; }
            byte[] out = new byte[n];
            b.get(out);
            b.position(Math.min(b.limit(), b.position() + (4 - n % 4) % 4));
            return out;
        }
        String str() { return new String(blob(), StandardCharsets.UTF_8); }
        String[] list() {
            int n = Math.max(0, Math.min(u32(), b.remaining() / 4));
            String[] out = new String[n];
            for (int i = 0; i < n; i++) out[i] = str();
            return out;
        }
        /** A count and then pairs of texts, as headers. */
        String[][] pairs() {
            int n = Math.max(0, Math.min(u32(), b.remaining() / 8));
            String[][] out = new String[n][];
            for (int i = 0; i < n; i++) out[i] = new String[] { str(), str() };
            return out;
        }
        boolean more() { return b.remaining() >= 4; }
    }

    /** Writes what system/*.blood reads. */
    static final class Out {
        private final ByteArrayOutputStream o = new ByteArrayOutputStream();
        Out u32(int n) { o.write(n); o.write(n >>> 8); o.write(n >>> 16); o.write(n >>> 24); return this; }
        Out bool(boolean v) { return u32(v ? 1 : 0); }
        Out f32(float f) { return u32(Float.floatToIntBits(f)); }
        Out u64(long n) { u32((int) n); return u32((int) (n >>> 32)); }
        Out blob(byte[] bytes) {
            int n = bytes == null ? 0 : bytes.length;
            u32(n);
            if (n > 0) o.write(bytes, 0, n);
            for (int i = n; i % 4 != 0; i++) o.write(0);
            return this;
        }
        Out str(String s) { return blob(utf8(s)); }
        Out list(String[] all) { u32(all.length); for (String s : all) str(s); return this; }
        Out raw(byte[] bytes) { o.write(bytes, 0, bytes.length); return this; }
        byte[] bytes() { return o.toByteArray(); }
    }

    /** What went wrong, as system/reply.blood's outcome and words: the body of a source's `Lost`. */
    static byte[] lost(int outcome, String words) { return new Out().u32(outcome).str(words).bytes(); }
}
