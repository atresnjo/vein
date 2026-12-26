package io.github.atresnjo.vein;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ImageDecoder;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.RectF;
import android.graphics.drawable.AnimatedImageDrawable;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.os.Build;
import android.os.SystemClock;
import android.util.LruCache;
import android.view.View;
import java.io.IOException;
import java.net.URL;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Locale;
import java.util.WeakHashMap;
import java.util.concurrent.PriorityBlockingQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Pictures: the component `image` of vein/image.blood, and `image.size`, `image.headers`, `image.prefetch` and
 * `image.clear`. The main thread only keeps the books; reading and decoding (VeinImageDecode) happen on threads of their
 * own, and downloads are VeinSystemWeb's. Every method is for the main thread, unless it says otherwise.
 */
final class VeinImage extends View implements VeinDraw.Relook {
    static final int ON_IMAGE = 2900;
    private static final int LOADED = 1, FAILED = 2;

    // ---- Where a picture comes from, as `put_src` wrote it

    static final int NONE = 0, WEB = 1, FILE = 2, BUNDLE = 3, BYTES = 4;
    static final class Src {
        int kind;
        String text = "";
        byte[] bytes;
        long key;
        static Src read(VeinSystem.In a) {
            Src s = new Src();
            s.kind = a.u32();
            if (s.kind == BYTES) s.bytes = a.blob(); else s.text = a.str();
            if (s.kind == FILE && s.text.startsWith("file:")) { String p = Uri.parse(s.text).getPath(); if (p != null) s.text = p; }
            s.key = a.u64();
            return s;
        }
        boolean same(Src o) { return o != null && kind == o.kind && key == o.key; }
        /** Its name in the caches, which changes with the headers its site is asked with. */
        String ident() {
            switch (kind) {
                case WEB: { Headed h = headed(text); return h == null ? "w" + text : "w" + h.number + " " + text; }
                case FILE: return "f" + text;
                case BUNDLE: return "b" + text;
                default: return "d" + key;
            }
        }
    }

    /** How a picture is wanted: `w`, `h` the pixels it fills (0: its own size), `fit` of vein's `Fit`, `blur` in pixels. */
    static final class Want {
        int w, h, fit, page;
        float blur, screen;
        /** Whether an animation may play; whether it is drawn into bitmaps, which one of the graphics card's cannot be. */
        boolean frames, soft;
        boolean sameWay(Want o) { return fit == o.fit && page == o.page && blur == o.blur && screen == o.screen && frames == o.frames; }
        boolean covers(Want o) { return w >= o.w && h >= o.h; }
        String name() { return w + "x" + h + "|" + fit + "|" + blur + "|" + page + "|" + frames; }
    }

    /** A decoded picture: its first frame, and the bytes of an animation, which every view plays by itself. */
    static final class Pic {
        Bitmap still;
        /** The source's own size, and its pixels a point. */
        float w, h, scale = 1;
        /** Decoded at its own size. */
        boolean whole;
        byte[] moving;
        int cost() { return (still == null ? 0 : still.getAllocationByteCount()) + (moving == null ? 0 : moving.length); }
    }

    // ---- Caches

    private static LruCache<String, Pic> pics;
    private static LruCache<String, byte[]> raw;
    private static final LruCache<String, Bitmap> hashes = new LruCache<>(200);
    private static final WeakHashMap<VeinImage, Boolean> views = new WeakHashMap<>();
    private static void prepare() {
        if (pics != null) return;
        long most = Runtime.getRuntime().maxMemory();
        pics = new LruCache<String, Pic>((int) Math.min(256L << 20, most / 2)) {
            @Override protected int sizeOf(String k, Pic p) { return Math.max(1, p.cost()); }
        };
        raw = new LruCache<String, byte[]>((int) Math.min(48L << 20, most / 8)) {
            @Override protected int sizeOf(String k, byte[] b) { return Math.max(1, b.length); }
        };
    }
    /** Forgets every decoded picture and download held in memory. */
    static void trim() {
        if (pics == null) return;
        pics.evictAll();
        raw.evictAll();
        hashes.evictAll();
        named.evictAll();
    }

    // ---- Threads that decode: what is on screen goes first

    private static final AtomicLong order = new AtomicLong();
    private static final class Work implements Runnable, Comparable<Work> {
        final Runnable run;
        volatile boolean urgent;
        final long at = order.incrementAndGet();
        Work(Runnable r, boolean urgent) { run = r; this.urgent = urgent; }
        @Override public void run() { run.run(); }
        @Override public int compareTo(Work o) { return urgent != o.urgent ? (urgent ? -1 : 1) : Long.compare(at, o.at); }
    }
    private static final ThreadPoolExecutor work;
    static {
        int n = Math.max(2, Math.min(4, Runtime.getRuntime().availableProcessors() - 1));
        work = new ThreadPoolExecutor(n, n, 10, TimeUnit.SECONDS, new PriorityBlockingQueue<>(), r -> {
            Thread t = new Thread(r, "vein.images");
            t.setDaemon(true);
            t.setPriority(Thread.NORM_PRIORITY - 1);
            return t;
        });
        work.allowCoreThreadTimeOut(true);
    }
    static void away(Runnable r) { work.execute(new Work(r, false)); }

    // ---- Headers for a site

    private static final class Headed { String[][] pairs; int number; }
    private static final HashMap<String, Headed> sites = new HashMap<>();
    private static int numbers;
    /** Scheme, host and port of a web address; null for any other. */
    private static String siteOf(String url) {
        try {
            URL u = new URL(url);
            String s = u.getProtocol().toLowerCase(Locale.ROOT);
            if (!(s.equals("http") || s.equals("https")) || u.getHost().isEmpty()) return null;
            return s + "://" + u.getHost().toLowerCase(Locale.ROOT) + ":" + (u.getPort() == -1 ? u.getDefaultPort() : u.getPort());
        } catch (IOException e) { return null; }
    }
    private static Headed headed(String url) {
        synchronized (sites) { if (sites.isEmpty()) return null; String s = siteOf(url); return s == null ? null : sites.get(s); }
    }
    private static void headers(VeinSystem.In a) {
        String site = siteOf(a.str());
        String[][] all = a.pairs();
        if (site == null) return;
        synchronized (sites) {
            Headed had = sites.get(site);
            if (Arrays.deepEquals(had == null ? new String[0][] : had.pairs, all)) return;
            numbers++;
            if (all.length == 0) sites.remove(site);
            else { Headed h = new Headed(); h.pairs = all; h.number = numbers; sites.put(site, h); }
        }
        for (VeinImage v : new ArrayList<>(views.keySet())) v.again(site);
    }

    // ---- Downloads, shared by everything that waits for the same address

    interface Fetched { void fetched(byte[] bytes, String error); }
    private static final HashMap<String, ArrayList<Fetched>> fetches = new HashMap<>();
    private static void fetch(Src src, Fetched got) {
        String key = src.ident();
        ArrayList<Fetched> waiting = fetches.get(key);
        if (waiting != null) { waiting.add(got); return; }
        waiting = new ArrayList<>();
        waiting.add(got);
        fetches.put(key, waiting);
        if (siteOf(src.text) == null) { Vein.main.post(() -> fetched(key, null, "This is not a URL.")); return; }
        Headed h = headed(src.text);
        ask(src.text, key, h, false);
    }
    /** `kept`: asks the cache on the disk alone, after the network failed. */
    private static void ask(String url, String key, Headed h, boolean kept) {
        String[] fields;
        if (h != null) {
            fields = new String[h.pairs.length * 2];
            for (int i = 0; i < h.pairs.length; i++) { fields[2 * i] = h.pairs[i][0]; fields[2 * i + 1] = h.pairs[i][1]; }
        } else fields = kept ? new String[] {"Cache-Control", "only-if-cached, max-stale=2147483647"} : new String[0];
        VeinSystemWeb.load(url, fields, 60000, h != null, (outcome, status, at, head, body, words) -> {
            if (h == null && !kept && (outcome != 0 || status >= 500)) { ask(url, key, null, true); return; }
            boolean ok = outcome == 0 && status < 400 && body != null && body.length > 0;
            String error = ok ? "" : outcome != 0 ? words : status >= 400 ? (kept ? "The server cannot be reached." : "HTTP " + status) : "The response was empty.";
            Vein.main.post(() -> fetched(key, ok ? body : null, error));
        });
    }
    private static void fetched(String key, byte[] body, String error) {
        ArrayList<Fetched> waiting = fetches.remove(key);
        if (body != null) raw.put(key, body);
        if (waiting != null) for (Fetched f : waiting) f.fetched(body, error);
    }

    // ---- Loads: one for all who want the same picture in the same way

    interface Got { void got(Pic pic, String error); }
    static final class Ticket { Job job; Got got; }
    private static final class Job { String key; Src src; Want want; Work work; boolean urgent, over; final ArrayList<Ticket> tickets = new ArrayList<>(); }
    private static final HashMap<String, Job> jobs = new HashMap<>();

    /** Loads a picture and answers once on the main thread, unless the ticket is cancelled. */
    static Ticket load(Src src, Want w, boolean urgent, Got got) {
        prepare();
        String key = src.ident() + "|" + w.name();
        Ticket t = new Ticket();
        t.got = got;
        Job j = jobs.get(key);
        if (j == null) {
            j = new Job();
            j.key = key; j.src = src; j.want = w; j.urgent = urgent;
            jobs.put(key, j);
            Job job = j;
            byte[] have = src.kind == WEB ? raw.get(src.ident()) : null;
            if (src.kind != WEB || have != null) decode(j, have);
            else fetch(src, (bytes, error) -> {
                if (job.over) return;
                if (bytes != null) decode(job, bytes); else finish(job, null, error);
            });
        } else if (urgent && !j.urgent) {
            j.urgent = true;
            if (j.work != null && work.getQueue().remove(j.work)) { j.work.urgent = true; work.execute(j.work); }
        }
        t.job = j;
        j.tickets.add(t);
        return t;
    }
    static void cancel(Ticket t) {
        if (t == null || t.job.over) return;
        Job j = t.job;
        j.tickets.remove(t);
        if (!j.tickets.isEmpty()) return;
        j.over = true;
        if (j.work != null) work.getQueue().remove(j.work);
        if (jobs.get(j.key) == j) jobs.remove(j.key);
    }
    private static void decode(Job j, byte[] bytes) {
        j.work = new Work(() -> {
            if (j.over) return;
            Pic pic = null;
            String error = "";
            try {
                float[] scale = {1};
                byte[] b = bytes != null ? bytes : VeinImageDecode.read(j.src, j.want.screen, scale);
                pic = VeinImageDecode.decode(b, j.want, scale[0]);
            } catch (Throwable e) { error = e instanceof OutOfMemoryError ? "There is no memory for the picture." : VeinSystem.why(e); }
            Pic p = pic;
            String why = error;
            Vein.main.post(() -> finish(j, p, why));
        }, j.urgent);
        work.execute(j.work);
    }
    private static void finish(Job j, Pic pic, String error) {
        if (pic != null) pics.put(j.key, pic);
        if (j.over) return;
        j.over = true;
        if (jobs.get(j.key) == j) jobs.remove(j.key);
        for (Ticket t : new ArrayList<>(j.tickets)) t.got.got(pic, error);
    }

    // ---- Pictures by name, for canvases and masks: a file's path or one of the app's resources

    private static final LruCache<String, Bitmap> named = new LruCache<String, Bitmap>(24 << 20) {
        @Override protected int sizeOf(String k, Bitmap b) { return b.getAllocationByteCount(); }
    };
    private static final Bitmap NOTHING = Bitmap.createBitmap(1, 1, Bitmap.Config.ALPHA_8);
    /** The picture with that name, read at once; null when there is none. Any thread. */
    static Bitmap named(String name) {
        Bitmap b = named.get(name);
        if (b == null) {
            Src s = new Src();
            s.kind = name.startsWith("/") ? FILE : BUNDLE;
            s.text = name;
            Want w = new Want();
            w.screen = VeinDraw.density();
            w.fit = 3;
            w.soft = true;
            try {
                float[] scale = {1};
                b = VeinImageDecode.decode(VeinImageDecode.read(s, w.screen, scale), w, scale[0]).still;
            } catch (Throwable e) { android.util.Log.i("vein", "the picture " + name + " cannot be read: " + VeinSystem.why(e)); }
            named.put(name, b == null ? NOTHING : b);
        }
        return b == NOTHING ? null : b;
    }

    // ---- Services

    static void call(String name, int request, byte[] args) {
        prepare();
        VeinSystem.In a = new VeinSystem.In(args);
        switch (name) {
            case "image.headers": headers(a); return;
            case "image.prefetch": bytesOf(Src.read(a), (b, scale, error) -> { if (b != null) VeinSystem.done(request); else VeinSystem.reply(request, 1, error); }); return;
            case "image.size": bytesOf(Src.read(a), (b, scale, error) -> {
                if (b == null) { VeinSystem.reply(request, 1, error); return; }
                away(() -> {
                    try {
                        float[] s = VeinImageDecode.size(b);
                        VeinSystem.reply(request, 0, new VeinSystem.Out().f32(s[0]).f32(s[1]).f32(scale).bytes());
                    } catch (Throwable e) { VeinSystem.reply(request, 1, "This is not a picture this system can read."); }
                });
            }); return;
            case "image.clear":
                trim();
                if (a.bool()) VeinSystem.disk.execute(VeinSystemWeb::forget);
                VeinSystem.done(request);
                return;
            default: VeinSystem.reply(request, 127, "no service named " + name + " on Android");
        }
    }
    private interface Read { void read(byte[] bytes, float scale, String error); }
    /** The bytes of any source, downloaded or read. */
    private static void bytesOf(Src src, Read got) {
        if (src.kind == WEB) {
            byte[] have = raw.get(src.ident());
            if (have != null) got.read(have, 1, ""); else fetch(src, (b, error) -> got.read(b, 1, error));
            return;
        }
        float screen = VeinDraw.density();
        away(() -> {
            float[] scale = {1};
            byte[] b = null;
            String error = "";
            try { b = VeinImageDecode.read(src, screen, scale); } catch (Throwable e) { error = VeinSystem.why(e); }
            byte[] bytes = b;
            String why = error;
            Vein.main.post(() -> got.read(bytes, scale[0], why));
        });
    }

    // ---- The view

    private Src src, fallback;
    private int fit, retries, attempt, page;
    private float fx = 0.5f, fy = 0.5f, blur, fade;
    private float[] corners = new float[4];
    private long tint, placeholder;
    private String thumb = "", blurhash = "", error = "";
    private boolean play = true, pixelated, tell;
    private Pic shown;
    private Src shownSrc, askedSrc;
    private Want shownWant, asked;
    private Ticket ticket;
    private Bitmap hash;
    private VeinImageMoving moving;
    private int tries, waits;
    private boolean failed, queued;
    private long fadeFrom;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF room = new RectF(), at = new RectF();

    private VeinImage(Context c) {
        super(c);
        setWillNotDraw(false);
        views.put(this, Boolean.TRUE);
        VeinDraw.looks(this);
        prepare();
    }
    static View make(int slot) { return new VeinImage(Vein.context); }
    static void set(View v, byte[] args) { if (v instanceof VeinImage) ((VeinImage) v).set(new VeinSystem.In(args)); }
    static void gone(View v) {
        if (!(v instanceof VeinImage)) return;
        VeinImage me = (VeinImage) v;
        cancel(me.ticket);
        me.ticket = null;
        me.waits++;
        me.stop();
        views.remove(me);
    }

    private static long pair(VeinSystem.In a) { int light = a.u32(), dark = a.u32(); return ((long) light << 32) | (dark & 0xffffffffL); }
    private void set(VeinSystem.In a) {
        Src src_ = Src.read(a), fallback_ = Src.read(a);
        int fit_ = a.u32();
        float fx_ = a.f32(), fy_ = a.f32();
        float[] corners_ = {a.f32(), a.f32(), a.f32(), a.f32()};
        long tint_ = pair(a);
        float blur_ = a.f32();
        fade = a.f32();
        long placeholder_ = pair(a);
        String thumb_ = a.str(), blurhash_ = a.str();
        retries = a.u32();
        int attempt_ = a.u32();
        boolean play_ = a.bool();
        int page_ = a.u32();
        boolean pixelated_ = a.bool();
        tell = a.bool();
        String label = a.str();
        boolean heard = a.f32() != 0;

        boolean newSrc = !src_.same(src), again = newSrc || attempt_ != attempt, newFallback = !fallback_.same(fallback);
        boolean redo = again || newFallback || fit_ != fit || blur_ != blur || page_ != page;
        boolean hashed = !thumb_.equals(thumb) || !blurhash_.equals(blurhash);
        if (newSrc) src = src_;
        if (newFallback) fallback = fallback_;
        fit = fit_; fx = fx_; fy = fy_; corners = corners_; tint = tint_; blur = blur_; placeholder = placeholder_;
        thumb = thumb_; blurhash = blurhash_; attempt = attempt_; play = play_; page = page_; pixelated = pixelated_;
        setContentDescription(label.isEmpty() ? null : label);
        setImportantForAccessibility(label.isEmpty() ? IMPORTANT_FOR_ACCESSIBILITY_NO : IMPORTANT_FOR_ACCESSIBILITY_YES);
        if (again) { tries = 0; failed = false; waits++; forget(); }
        if (hashed || again) loadHash();
        playState();
        invalidate();
        if (redo) wantSoon();
        if (!again && !heard && failed) emit(FAILED, null, error);
        if (!again && !heard && !failed && shown != null && src.same(shownSrc)) emit(LOADED, shown, "");
    }
    /** Shows nothing of the source before. */
    private void forget() {
        cancel(ticket);
        ticket = null;
        askedSrc = null; shown = null; shownSrc = null;
        stop();
    }
    /** A site has other headers: what it had of this picture was loaded, or refused, with those before. */
    private void again(String site) {
        boolean mine = false;
        for (Src s : new Src[] {src, fallback}) if (s != null && s.kind == WEB && site.equals(siteOf(s.text))) mine = true;
        if (!mine) return;
        tries = 0; failed = false; waits++;
        forget();
        loadHash();
        invalidate();
        wantSoon();
    }
    /** After the batch: the frame is known then. */
    private void wantSoon() {
        if (queued) return;
        queued = true;
        Vein.main.post(this::want);
    }
    private static int bucket(int px) { return (px + 31) / 32 * 32; }
    private void want() {
        queued = false;
        boolean other = fallback != null && fallback.kind != NONE;
        Src s = failed && other ? fallback : src;
        if (s == null || s.kind == NONE || (failed && !other)) return;
        Want w = new Want();
        boolean sized = getWidth() > 0 && getHeight() > 0;
        w.w = sized ? bucket(getWidth()) : 0;
        w.h = sized ? bucket(getHeight()) : 0;
        if (!sized && !tell) return; // its size comes from Blood: wait for it
        w.fit = fit; w.blur = blur * VeinDraw.density(); w.page = page; w.frames = true; w.screen = VeinDraw.density();
        if (ticket != null && s.same(askedSrc) && asked.sameWay(w) && asked.covers(w)) return;
        if (shown != null && s.same(shownSrc) && shownWant.sameWay(w) && (shown.whole || shownWant.covers(w))) return;
        cancel(ticket);
        ticket = null;
        Pic now = pics.get(s.ident() + "|" + w.name());
        if (now != null) { show(now, s, w, false); return; }
        asked = w;
        askedSrc = s;
        ticket = load(s, w, isShown(), (pic, why) -> got(pic, why, s, w));
    }
    private void got(Pic pic, String why, Src s, Want w) {
        ticket = null;
        if (pic != null) { show(pic, s, w, true); return; }
        if (!s.same(src)) return;
        if (s.kind == WEB && tries < retries) {
            int turn = ++waits;
            long wait = 1000L << Math.min(tries, 10);
            tries++;
            Vein.main.postDelayed(() -> { if (turn == waits && !failed) want(); }, wait);
            return;
        }
        failed = true;
        error = why;
        emit(FAILED, null, why);
        if (fallback != null && fallback.kind != NONE) want();
    }
    private void show(Pic pic, Src s, Want w, boolean fades) {
        boolean fresh = !s.same(shownSrc);
        shown = pic; shownSrc = s; shownWant = w;
        fadeFrom = fresh && fades && fade > 0 && !VeinDraw.still() ? SystemClock.uptimeMillis() : 0;
        stop();
        if (pic.moving != null) { moving = VeinImageMoving.of(pic, this); playState(); }
        invalidate();
        if (fresh && s.same(src)) emit(LOADED, pic, "");
    }
    private void emit(int what, Pic pic, String why) {
        if (!tell) return;
        VeinSystem.Out o = new VeinSystem.Out().u64(src == null ? 0 : src.key);
        o.f32(pic == null ? 0 : pic.w).f32(pic == null ? 0 : pic.h).f32(pic == null ? 0 : pic.scale).str(why);
        Vein.event(this, VeinSystem.EV_CUSTOM, ON_IMAGE, what, o.bytes());
    }

    // ---- Animations play only on screen, and not while the user asked for less motion

    private void playState() { if (moving != null) moving.play(play && isShown() && getWindowVisibility() == VISIBLE && !VeinDraw.still()); }
    private void stop() { if (moving != null) { moving.end(); moving = null; } }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); playState(); want(); }
    @Override protected void onDetachedFromWindow() { super.onDetachedFromWindow(); if (moving != null) moving.play(false); }
    @Override public void onVisibilityAggregated(boolean on) { super.onVisibilityAggregated(on); playState(); }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); if (src != null) wantSoon(); }
    @Override protected boolean verifyDrawable(Drawable d) { return super.verifyDrawable(d) || (moving != null && moving.is(d)); }
    @Override public void relook() { invalidate(); }

    // ---- Placeholders

    private void loadHash() {
        hash = null;
        String t = thumb, b = blurhash;
        if (shown != null || (t.isEmpty() && b.isEmpty())) return;
        String key = t.isEmpty() ? "b" + b : "t" + t;
        hash = hashes.get(key);
        if (hash != null) return;
        away(() -> {
            Bitmap made;
            try { made = t.isEmpty() ? VeinImageHash.blur(b) : VeinImageHash.thumb(t); } catch (RuntimeException e) { made = null; }
            if (made == null) return;
            Bitmap bm = made;
            Vein.main.post(() -> {
                hashes.put(key, bm);
                if (shown != null || !t.equals(thumb) || !b.equals(blurhash)) return;
                hash = bm;
                invalidate();
            });
        });
    }

    // ---- Drawing

    @Override protected void onDraw(Canvas c) {
        room.set(0, 0, getWidth(), getHeight());
        if (room.isEmpty()) return;
        c.save();
        float d = VeinDraw.density();
        if (corners[0] > 0 || corners[1] > 0 || corners[2] > 0 || corners[3] > 0) {
            float[] k = VeinDraw.fit(new float[] {corners[0] * d, corners[1] * d, corners[2] * d, corners[3] * d}, room.width(), room.height());
            Path p = VeinDraw.rounded(room, k);
            c.clipPath(p);
        } else c.clipRect(room);
        float t = 1;
        if (fadeFrom != 0) {
            t = Math.min(1f, (SystemClock.uptimeMillis() - fadeFrom) / (1000f * fade));
            if (t >= 1f) fadeFrom = 0; else postInvalidateOnAnimation();
        }
        paint.reset();
        paint.setAntiAlias(true);
        if (shown == null) {
            int color = VeinDraw.resolve(placeholder);
            if (color != 0) { paint.setColor(color); c.drawRect(room, paint); }
            if (hash != null) {
                float k = Math.max(room.width() / hash.getWidth(), room.height() / hash.getHeight());
                float w = hash.getWidth() * k, h = hash.getHeight() * k;
                at.set((room.width() - w) / 2, (room.height() - h) / 2, (room.width() + w) / 2, (room.height() + h) / 2);
                paint.setColor(0xFF000000);
                paint.setFilterBitmap(true);
                c.drawBitmap(hash, null, at, paint);
            }
        } else {
            place(d);
            int ink = VeinDraw.resolve(tint);
            paint.setFilterBitmap(!pixelated);
            paint.setAlpha(Math.round(255 * t));
            if (ink != 0) paint.setColorFilter(new PorterDuffColorFilter(ink, PorterDuff.Mode.SRC_IN));
            if (moving == null || !moving.draw(c, at, paint)) c.drawBitmap(shown.still, null, at, paint);
        }
        c.restore();
    }
    /** Where the picture goes: its size by `fit`, its place by the focus. */
    private void place(float d) {
        float bw = room.width(), bh = room.height(), w = bw, h = bh;
        float nw = shown.w / shown.scale * d, nh = shown.h / shown.scale * d;
        if (nw > 0 && nh > 0 && fit != 2) {
            float sx = bw / nw, sy = bh / nh;
            float k = fit == 0 ? Math.max(sx, sy) : fit == 1 ? Math.min(sx, sy) : fit == 3 ? 1 : Math.min(1, Math.min(sx, sy));
            w = nw * k;
            h = nh * k;
        }
        float x = (bw - w) * fx, y = (bh - h) * fy;
        at.set(x, y, x + w, y + h);
    }
}

/** An animation in one view: Android's own for GIF, WebP and HEIF, and `Movie` for a GIF before Android 11 */
abstract class VeinImageMoving {
    abstract void play(boolean on);
    abstract boolean draw(Canvas c, RectF to, Paint p);
    boolean is(Drawable d) { return false; }
    void end() { play(false); }

    static VeinImageMoving of(VeinImage.Pic pic, View v) {
        return Build.VERSION.SDK_INT < 30 && VeinImageDecode.isGif(pic.moving) ? new Film(pic, v) : new Animated(pic, v);
    }

    /** The system's animated drawable, decoded away from the main thread. */
    private static final class Animated extends VeinImageMoving {
        private AnimatedImageDrawable d;
        private boolean on, over;
        Animated(VeinImage.Pic pic, View v) {
            VeinImage.away(() -> {
                Drawable made = null;
                try {
                    made = ImageDecoder.decodeDrawable(ImageDecoder.createSource(ByteBuffer.wrap(pic.moving)), (dec, info, src) -> {
                        if (pic.still != null && (pic.still.getWidth() < info.getSize().getWidth())) dec.setTargetSize(pic.still.getWidth(), pic.still.getHeight());
                    });
                } catch (IOException | RuntimeException e) { /* the first frame stays */ }
                if (!(made instanceof AnimatedImageDrawable)) return;
                AnimatedImageDrawable a = (AnimatedImageDrawable) made;
                Vein.main.post(() -> {
                    if (over) return;
                    d = a;
                    a.setCallback(v);
                    if (on) a.start();
                    v.invalidate();
                });
            });
        }
        @Override void play(boolean on) {
            if (this.on == on) return;
            this.on = on;
            if (d != null) { if (on) d.start(); else d.stop(); }
        }
        @Override boolean draw(Canvas c, RectF to, Paint p) {
            if (d == null) return false;
            d.setBounds(Math.round(to.left), Math.round(to.top), Math.round(to.right), Math.round(to.bottom));
            d.setColorFilter(p.getColorFilter());
            d.setAlpha(p.getAlpha());
            d.draw(c);
            return true;
        }
        @Override boolean is(Drawable x) { return x == d; }
        @Override void end() { over = true; if (d != null) { d.stop(); d.setCallback(null); } }
    }

    /** Before Android 11 a GIF in an AnimatedImageDrawable can end the app; `Movie` draws it into a bitmap. */
    @SuppressWarnings("deprecation")
    private static final class Film extends VeinImageMoving {
        private final View v;
        private android.graphics.Movie film;
        private Bitmap frame;
        private Canvas onto;
        private final int loops;
        private boolean on, over;
        private long begun, held;
        Film(VeinImage.Pic pic, View v) {
            this.v = v;
            loops = VeinImageDecode.gifLoops(pic.moving);
            VeinImage.away(() -> {
                android.graphics.Movie m = android.graphics.Movie.decodeByteArray(pic.moving, 0, pic.moving.length);
                if (m == null || m.width() <= 0 || m.height() <= 0 || m.duration() <= 0) return;
                Bitmap b = Bitmap.createBitmap(m.width(), m.height(), Bitmap.Config.ARGB_8888);
                Vein.main.post(() -> { if (over) return; film = m; frame = b; onto = new Canvas(b); begun = SystemClock.uptimeMillis(); v.invalidate(); });
            });
        }
        @Override void play(boolean on) {
            if (this.on == on) return;
            long now = SystemClock.uptimeMillis();
            if (on) begun = now - held; else held = now - begun;
            this.on = on;
            if (on) v.invalidate();
        }
        @Override boolean draw(Canvas c, RectF to, Paint p) {
            if (film == null) return false;
            long gone = on ? SystemClock.uptimeMillis() - begun : held;
            int long_ = film.duration();
            boolean ended = loops > 0 && gone >= (long) long_ * loops;
            film.setTime(ended ? long_ - 1 : (int) (gone % long_));
            frame.eraseColor(0);
            film.draw(onto, 0, 0);
            c.drawBitmap(frame, null, to, p);
            if (on && !ended) v.postInvalidateOnAnimation();
            return true;
        }
        @Override void end() { over = true; on = false; }
    }
}
