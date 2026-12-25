package io.github.atresnjo.vein;

import android.app.Activity;
import android.app.Dialog;
import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.content.res.Configuration;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Media and sensors: what host/android/media hands over, and what all VeinMedia* classes share. The host calls the
 * static methods `make`, `set`, `gone`, `call`, `start` and `stop` (their signatures are a contract with
 * host/android/media/media.blood); the arguments come as the bytes Blood's `put_*` wrote, which `Args` reads.
 * Everything here happens on the main thread; what another thread finds comes back to it by `Vein.main`, and to the
 * app as `Vein.event`.
 */
final class VeinMedia {
    private VeinMedia() {}

    static final int EV_REPLY = 8, EV_CUSTOM = 16;
    /** Statuses of a reply: host/shared/api.blood. */
    static final int DONE = 0, NOTHING = 1, CANCELLED = 2, DENIED = 3, UNSUPPORTED = 4, FAILED = 7;
    /** What media views report: native/media.blood. */
    static final int ON_PLAY_LOAD = 3400, ON_PLAY_TIME = 3401, ON_PLAY_END = 3402, ON_PLAY_WAIT = 3403, ON_PLAY_STATE = 3404, ON_PLAY_FLOAT = 3405;
    static final int ON_MEDIA_FAIL = 3406, ON_RECORD_LEVEL = 3410, ON_RECORD_DONE = 3411;
    static final int ON_WEB_START = 3420, ON_WEB_LOAD = 3421, ON_WEB_STATE = 3422, ON_WEB_MESSAGE = 3423, ON_WEB_ASK = 3424, ON_WEB_GONE = 3425, ON_WEB_DOWNLOAD = 5900;
    static final int ON_MAP_MOVE = 3430, ON_MAP_PICK = 3431, ON_CAMERA_CODE = 3440;
    /** What sources report: mobile/*.blood. */
    static final int ON_LOCATED = 3450, ON_LOCATE_FAIL = 3451, ON_MOTION = 3470, ON_MOTION_FAIL = 3471;
    static final int ON_HEARD_START = 3480, ON_HEARD = 3481, ON_HEARD_END = 3482;
    static final int ON_PHOTOS = 5901, ON_PHOTOS_FAIL = 5902, ON_PICKED = 5903, ON_PICK_FAIL = 5904;

    // ---- The bytes of the arguments, and of what goes back

    /** Reads fields as Blood's `put_u32`, `put_f32`, `put_bool`, `put_str`, `put_color` and native's `put_f64` wrote them. */
    static final class Args {
        private final ByteBuffer b;
        Args(byte[] a) { b = ByteBuffer.wrap(a == null ? new byte[0] : a).order(ByteOrder.LITTLE_ENDIAN); }
        int u32() { return b.remaining() >= 4 ? b.getInt() : 0; }
        boolean bool() { return u32() != 0; }
        float f32() { return Float.intBitsToFloat(u32()); }
        double f64() { long lo = u32() & 0xFFFFFFFFL, hi = u32() & 0xFFFFFFFFL; return Double.longBitsToDouble(lo | hi << 32); }
        /** A length, the UTF-8, zeros up to four. */
        String str() {
            int n = u32();
            if (n <= 0) return "";
            if (n > b.remaining()) { b.position(b.limit()); return ""; }
            String s = new String(b.array(), b.position(), n, StandardCharsets.UTF_8);
            b.position(Math.min(b.limit(), b.position() + ((n + 3) & ~3)));
            return s;
        }
        String[] strs() { int n = u32(); ArrayList<String> all = new ArrayList<>(); for (int i = 0; i < n && b.remaining() > 0; i++) all.add(str()); return all.toArray(new String[0]); }
        /** A color for the light look and one for the dark, as ARGB. */
        int[] colors() { int light = u32(); return new int[] { light, u32() }; }
        boolean more() { return b.remaining() > 0; }
        /** What is left, from here on. */
        byte[] rest() { byte[] r = new byte[b.remaining()]; b.get(r); return r; }
    }

    /** Writes fields as `vein.get_u32` and native's `str_at` read them. */
    static final class Out {
        private final ByteArrayOutputStream o = new ByteArrayOutputStream();
        Out u32(int n) { o.write(n); o.write(n >> 8); o.write(n >> 16); o.write(n >> 24); return this; }
        Out f32(float f) { return u32(Float.floatToRawIntBits(f)); }
        Out f64(double d) { long v = Double.doubleToRawLongBits(d); return u32((int) v).u32((int) (v >>> 32)); }
        Out u64(long v) { return u32((int) v).u32((int) (v >>> 32)); }
        Out str(String s) {
            byte[] t = (s == null ? "" : s).getBytes(StandardCharsets.UTF_8);
            u32(t.length);
            o.write(t, 0, t.length);
            for (int i = t.length; (i & 3) != 0; i++) o.write(0);
            return this;
        }
        byte[] done() { return o.toByteArray(); }
    }
    /** A count and the texts, as system's `paths` reads them. */
    static byte[] list(Iterable<String> all) {
        int n = 0;
        for (String s : all) n++;
        Out o = new Out().u32(n);
        for (String s : all) o.str(s);
        return o.done();
    }
    static byte[] utf8(String s) { return s == null ? new byte[0] : s.getBytes(StandardCharsets.UTF_8); }

    // ---- Telling the app

    static boolean onMain() { return Looper.myLooper() == Looper.getMainLooper(); }
    static void post(Runnable r) { if (onMain()) r.run(); else Vein.main.post(r); }

    /** The answer to a request; none for request 0. From any thread. */
    static void reply(int request, int status, byte[] body) {
        if (request == 0) return;
        post(() -> Vein.reply(request, status, body));
    }
    static void replyText(int request, int status, String text) { reply(request, status, utf8(text)); }
    /** `allow.*`'s answer. */
    static void allowed(int request, int answer) { reply(request, DONE, new Out().u32(answer).done()); }

    /**
     * An event of a source that still is what it was. `alive` is asked on the main thread, and the ticket (`Vein.ticket`,
     * which `start` gives each source) is of the node that started it: a slot that went, and was taken by another node
     * since, hears nothing of the one before.
     */
    interface Alive { boolean alive(); }
    static void emit(Alive who, long ticket, int code, float b, byte[] body) {
        post(() -> { if (who == null || who.alive()) Vein.later(ticket, EV_CUSTOM, code, b, body); });
    }

    // ---- Components

    /** A component's view: it hears its arguments, commands by its key, and that its node went. */
    interface Part extends Alive {
        void set(Args a);
        /** "media.do"'s `op`; answers `request` once. */
        default void doing(int op, Args a, int request) { reply(request, UNSUPPORTED, null); }
        void gone();
    }

    /** What a media view is made of: its slot, and whether its node is still there. */
    abstract static class Box extends FrameLayout implements Part {
        final int slot;
        boolean over;
        Box(Context c, int slot) { super(c); this.slot = slot; setClipChildren(true); }
        @Override public boolean alive() { return !over; }
        void emit(int code, float b, byte[] body) { post(() -> { if (!over) Vein.event(this, EV_CUSTOM, code, b, body); }); }
        void say(int code, float b, String words) { emit(code, b, utf8(words)); }
    }

    /** The media views by their keys, for "media.do". */
    private static final HashMap<String, WeakReference<Part>> keys = new HashMap<>();
    static void keep(String key, Part p) { if (key != null && !key.isEmpty()) keys.put(key, new WeakReference<>(p)); }

    static View make(String kind, int slot) {
        Context c = Vein.context;
        switch (kind) {
            case "web": return new VeinMediaWeb(c, slot);
            case "video": return new VeinMediaPlayer(c, slot, true);
            case "audio": return new VeinMediaPlayer(c, slot, false);
            case "recorder": return new VeinMediaRecorder(c, slot);
            case "camera": return new VeinMediaCamera(c, slot);
            case "map": return new VeinMediaMap(c, slot);
            case "photos_picker": return new VeinMediaPhotos.Picker(c, slot);
            default: return new FrameLayout(c);
        }
    }
    static void set(View v, byte[] args) {
        if (!(v instanceof Part)) return;
        try { ((Part) v).set(new Args(args)); } catch (RuntimeException e) { complain("set", e); }
    }
    static void gone(View v) {
        if (!(v instanceof Part)) return;
        Part p = (Part) v;
        if (v instanceof Box) ((Box) v).over = true;
        keys.values().removeIf(w -> w.get() == null || w.get() == p);
        try { p.gone(); } catch (RuntimeException e) { complain("gone", e); }
    }

    // ---- Services and sources

    static void call(String name, int request, byte[] bytes) {
        Args a = new Args(bytes);
        try {
            switch (name) {
                case "media.do": {
                    String key = a.str();
                    int op = a.u32();
                    WeakReference<Part> w = keys.get(key);
                    Part p = w == null ? null : w.get();
                    if (p == null || !p.alive()) replyText(request, NOTHING, "no media view with the key " + key);
                    else p.doing(op, a, request);
                    return;
                }
                case "sound.play": case "sound.load": case "sound.stop": VeinMediaSound.call(name, request, a); return;
                case "speech.say": case "speech.hush": case "speech.hold": case "speech.voices": VeinMediaSpeech.Voice.call(name, request, a); return;
                case "mobile.speech.stop": VeinMediaSpeech.stop(); reply(request, DONE, null); return;
                case "mobile.locate": VeinMediaLocation.locate(request, a); return;
                case "mobile.photo": VeinMediaCamera.shoot(request, a); return;
                case "mobile.scan": VeinMediaCamera.scan(request, a); return;
                case "mobile.pick": case "mobile.recent": case "mobile.thumbnail": case "mobile.load_photo": case "mobile.save_photo": case "mobile.change_photos":
                    VeinMediaPhotos.call(name, request, a);
                    return;
                default:
                    if (name.startsWith("allow.")) { allow(name.substring(6), a.bool(), request); return; }
                    replyText(request, UNSUPPORTED, "no service named " + name + " in the media of Android");
            }
        } catch (RuntimeException e) {
            complain(name, e);
            replyText(request, FAILED, String.valueOf(e.getMessage()));
        }
    }

    /** What a slot listens to: each knows how to stop. */
    interface Stop { void stop(); }
    private static final HashMap<Integer, Stop> sources = new HashMap<>();
    static void start(String name, int slot, byte[] bytes) {
        stop(slot);
        Args a = new Args(bytes);
        long t = Vein.ticket(slot);
        Stop s = null;
        try {
            switch (name) {
                case "mobile.location": s = VeinMediaLocation.follow(t, a); break;
                case "mobile.motion": s = VeinMediaMotion.start(t, a); break;
                case "mobile.speech": s = VeinMediaSpeech.listen(t, a); break;
                case "mobile.photos": s = VeinMediaPhotos.watch(t); break;
                default: break;
            }
        } catch (RuntimeException e) { complain(name, e); }
        if (s != null) sources.put(slot, s);
    }
    static void stop(int slot) {
        Stop s = sources.remove(slot);
        if (s != null) try { s.stop(); } catch (RuntimeException e) { complain("stop", e); }
    }
    /** A source, of the ticket's slot, that is still the one `s` began. */
    static Alive source(long ticket, Stop[] s) { int slot = (int) ticket; return () -> s[0] != null && sources.get(slot) == s[0]; }

    static void complain(String where, Throwable e) { Log.w("vein", "media: " + where, e); }
    private static final HashSet<String> missing = new HashSet<>();
    /** Says once that Android cannot do a part of something, as the host's Blood says it. */
    static void notYet(String what) { if (missing.add(what)) Log.i("vein", "not on Android yet: " + what); }

    // ---- Permissions

    static final int NOT_ASKED = VeinSystemAsk.NOT_ASKED, GRANTED = VeinSystemAsk.GRANTED, UNAVAILABLE = VeinSystemAsk.UNAVAILABLE;
    /** Only the photos the user picked. */
    static final int LIMITED = 4;
    private static final String IMAGES = "android.permission.READ_MEDIA_IMAGES", VIDEO = "android.permission.READ_MEDIA_VIDEO", CHOSEN = "android.permission.READ_MEDIA_VISUAL_USER_SELECTED";

    /** The permissions behind a name of `allow.*`, for this version of Android; none when none is needed. */
    static String[] needs(String what) {
        int v = Build.VERSION.SDK_INT;
        switch (what) {
            case "camera": return new String[] { "android.permission.CAMERA" };
            case "microphone": case "speech": return new String[] { "android.permission.RECORD_AUDIO" };
            case "location": return new String[] { "android.permission.ACCESS_FINE_LOCATION", "android.permission.ACCESS_COARSE_LOCATION" };
            case "location_always": return v >= 29 ? new String[] { "android.permission.ACCESS_BACKGROUND_LOCATION" } : needs("location");
            case "photos": return v >= 34 ? new String[] { IMAGES, VIDEO, CHOSEN } : v >= 33 ? new String[] { IMAGES, VIDEO } : new String[] { "android.permission.READ_EXTERNAL_STORAGE" };
            case "photos_add": return v >= 29 ? new String[0] : new String[] { "android.permission.WRITE_EXTERNAL_STORAGE" };
            default: return new String[0]; // motion: the sensors need nothing
        }
    }
    /** Where it stands, without asking: mobile/permission.blood's `Allowed`. */
    static int standing(String what) {
        String[] all = needs(what);
        if (all.length == 0) return GRANTED;
        int[] is = new int[all.length];
        for (int i = 0; i < is.length; i++) is[i] = VeinSystemAsk.allowed(all[i]);
        if (is[0] == GRANTED) return GRANTED;
        // The place to the block is enough, and so are the photos the user picked.
        if ("location".equals(what) && is[1] == GRANTED) return GRANTED;
        if (is.length == 3 && is[2] == GRANTED) return LIMITED;
        return is[0];
    }
    static boolean may(String what) { int s = standing(what); return s == GRANTED || s == LIMITED; }

    /** `allow.NAME`: where it stands, and with `ask` the system's question first when nobody answered it yet. */
    static void allow(String what, boolean ask, int request) {
        if ("speech".equals(what) && !android.speech.SpeechRecognizer.isRecognitionAvailable(Vein.context)) { replyText(request, UNSUPPORTED, "this device recognizes no speech"); return; }
        int now = standing(what);
        if (now == UNAVAILABLE) { replyText(request, UNSUPPORTED, "the app's manifest does not ask for " + needs(what)[0]); return; }
        // Android asks for the background only after the place itself is allowed.
        if (!ask || now != NOT_ASKED || "location_always".equals(what) && !may("location")) { allowed(request, now); return; }
        permit(what, ok -> { allowed(request, standing(what)); if ("photos".equals(what)) VeinMediaPhotos.changed(); });
    }

    /** What waits for a yes or a no. */
    interface Then { void then(boolean ok); }
    /** Asks for what `what` needs unless that is settled; `then` hears on the main thread whether it is allowed now. */
    static void permit(String what, Then then) {
        if (standing(what) != NOT_ASKED) { then.then(may(what)); return; }
        VeinSystemAsk.ask(needs(what), states -> then.then(may(what)));
    }

    // ---- Files: paths are those of system/files.blood, which VeinSystemDisk reads

    /** The temporary folder, which Android may empty when it is short of room. */
    static File temp() { File f = new File(Vein.context.getCacheDir(), "temp"); f.mkdirs(); return f; }
    /** A new file in the temporary folder with this extension. */
    static File temp(String extension) { return new File(temp(), UUID.randomUUID().toString() + "." + extension); }
    /** The file a path names, to write; null outside the app's folders, for `app:` and for another app's document. */
    static File file(String path) {
        if (path == null || path.isEmpty()) return null;
        try { return VeinSystemDisk.file(path); } catch (IOException e) { return null; }
    }
    /** A web address as it is, or what a path names as an address Android opens; `app:` as its own one for assets. */
    static String url(String s) {
        if (s == null || s.isEmpty()) return null;
        try {
            if (!local(s)) return s;
            VeinSystemDisk.Place p = VeinSystemDisk.place(s);
            return p.asset != null ? "file:///android_asset/" + Uri.encode(p.asset, "/") : p.uri != null ? p.uri.toString() : Uri.fromFile(p.file).toString();
        } catch (IOException e) { return null; }
    }
    /** Whether it is a path and no web address. */
    private static boolean local(String s) {
        int colon = s.indexOf(':');
        if (colon < 2 || s.startsWith("/")) return true;
        switch (s.substring(0, colon)) { case "app": case "temp": case "documents": case "cache": case "content": return true; default: return !s.substring(0, colon).matches("[a-zA-Z][a-zA-Z0-9+.-]*"); }
    }
    /** What a path holds, for Android's players; the caller closes it. An asset that is compressed is unpacked first. */
    static AssetFileDescriptor descriptor(String path) throws IOException {
        VeinSystemDisk.Place p = VeinSystemDisk.place(path);
        if (p.uri != null) {
            AssetFileDescriptor d = Vein.context.getContentResolver().openAssetFileDescriptor(p.uri, "r");
            if (d == null) throw new FileNotFoundException("no such file: " + path);
            return d;
        }
        File f = p.file;
        if (p.asset != null) {
            try { return Vein.context.getAssets().openFd(p.asset); } catch (FileNotFoundException e) {
                f = new File(new File(Vein.context.getCacheDir(), "assets"), p.asset);
                long now = new File(Vein.context.getPackageCodePath()).lastModified();
                if (!f.isFile() || f.lastModified() < now) {
                    File part = temp("part");
                    VeinSystemDisk.copy(VeinSystemDisk.in(p), new FileOutputStream(part));
                    f.getParentFile().mkdirs();
                    if (!part.renameTo(f)) throw new IOException("cannot unpack " + path);
                }
            }
        }
        return new AssetFileDescriptor(ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY), 0, f.length());
    }
    /** Reads what a path or an address names: a file, an asset, or the web. Not on the main thread. */
    static InputStream open(String s) throws IOException {
        if (local(s)) return VeinSystemDisk.in(s);
        java.net.URLConnection c = new java.net.URL(s).openConnection();
        c.setUseCaches(false);
        c.setConnectTimeout(15000);
        c.setReadTimeout(30000);
        return c.getInputStream();
    }
    static String why(Throwable e) { return VeinSystem.why(e); }

    /** Work away from the main thread: decoding, the disk, the web. */
    static final ExecutorService work = Executors.newFixedThreadPool(3, r -> { Thread t = new Thread(r, "vein-media"); t.setDaemon(true); return t; });

    // ---- The look

    /** Dark as the system is, unless the app chose a look of its own. */
    static boolean dark() {
        Context c = Vein.context;
        return c != null && VeinSystemApp.dark(c, (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES);
    }
    /**
     * Runs `turned` when the look turns light or dark while `v` is there. Android tells views of the system's look only,
     * not of the app's own; either has the window drawn again, and this looks before it is.
     */
    static void onDark(View v, Runnable turned) {
        boolean[] was = { dark() };
        ViewTreeObserver.OnPreDrawListener look = () -> {
            boolean now = dark();
            if (now != was[0]) { was[0] = now; turned.run(); }
            return true;
        };
        v.addOnAttachStateChangeListener(new View.OnAttachStateChangeListener() {
            @Override public void onViewAttachedToWindow(View x) { x.getViewTreeObserver().addOnPreDrawListener(look); }
            @Override public void onViewDetachedFromWindow(View x) { x.getViewTreeObserver().removeOnPreDrawListener(look); }
        });
    }
    static float density() { return Vein.density > 0 ? Vein.density : 1f; }

    /**
     * A window over everything, black, without the system's bars, for a video or a web page's player full screen.
     * `away` runs when it closes, by the back gesture or `close`.
     */
    static Dialog fullScreen(View content, Runnable away) {
        Activity a = Vein.activity;
        if (a == null) return null;
        Dialog d = new Dialog(a, android.R.style.Theme_Black_NoTitleBar_Fullscreen);
        FrameLayout box = new FrameLayout(a);
        box.setBackgroundColor(Color.BLACK);
        if (content.getParent() instanceof ViewGroup) ((ViewGroup) content.getParent()).removeView(content);
        box.addView(content, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        d.setContentView(box);
        d.setOnDismissListener(x -> { box.removeView(content); if (away != null) away.run(); });
        Window w = d.getWindow();
        if (w != null) {
            if (Build.VERSION.SDK_INT >= 30) {
                w.setDecorFitsSystemWindows(false);
                w.getDecorView().post(() -> {
                    WindowInsetsController c = w.getInsetsController();
                    if (c == null) return;
                    c.hide(WindowInsets.Type.systemBars());
                    c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                });
            } else {
                w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
            }
            android.view.WindowManager.LayoutParams p = w.getAttributes();
            p.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            w.setAttributes(p);
        }
        d.show();
        return d;
    }
}
