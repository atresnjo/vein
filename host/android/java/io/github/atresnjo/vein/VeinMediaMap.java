package io.github.atresnjo.vein;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PointF;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.icu.util.LocaleData;
import android.icu.util.ULocale;
import android.location.Location;
import android.os.Build;
import android.os.Bundle;
import android.os.SystemClock;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.animation.PathInterpolator;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * native/media.blood's `map`. Android has no map without Google's services, so this one draws the square pictures map
 * servers have for each zoom, 256 points a side in Mercator's projection, and what lies on them. They come from
 * OpenStreetMap, whose rules for that are https://operations.osmfoundation.org/policies/tiles/: who made the map is told on
 * it, the app says who asks, what was loaded is kept, and nothing is loaded that nobody looks at. An app with a server of
 * its own names it in resources/maps.txt, a line each:
 *
 *     standard=https://tiles.example.com/{z}/{x}/{y}.png
 *     standard.by=© Example
 *     standard.link=https://example.com/about
 *     standard.most=18
 *
 * The kinds are standard, muted, satellite and hybrid, each also with `.dark` behind (`standard.dark=…`). Satellite pictures
 * are free nowhere: without a line of their own the standard map shows. North is always up, and nothing tilts.
 *
 * Everything is counted in points here; the canvas is scaled by the density.
 */
final class VeinMediaMap extends VeinMedia.Box implements VeinAccessParts.Parts, VeinLife.Life, VeinGestureEdges.Sideways {
    private static final int USER = 1, FOLLOW = 2, ZOOM = 4, SCROLL = 8, SCALE = 128;
    private static final double SIDE = 256, AROUND = 40075016.686; // points, and meters around the equator
    private static final double MOST = 20;

    // ---- Places: x and y are shares of the world, from the top left

    private static double yOf(double lat) {
        double s = Math.sin(Math.max(-85.05112878, Math.min(85.05112878, lat)) * Math.PI / 180);
        return 0.5 - Math.log((1 + s) / (1 - s)) / (4 * Math.PI);
    }
    private static double xOf(double lon) { return lon / 360 + 0.5; }
    private static double latOf(double y) { return Math.atan(Math.sinh(Math.PI * (1 - 2 * y))) * 180 / Math.PI; }
    private static double lonOf(double x) { return (x - Math.floor(x)) * 360 - 180; }
    private static double log2(double x) { return Math.log(x) / Math.log(2); }

    /** What is in the middle, and how near. */
    private static final class Spot {
        final double x, y, z;
        Spot(double x, double y, double z) { this.x = x; this.y = y; this.z = z; }
    }

    // ---- Where the pictures come from

    private static final class Server {
        String address, by = "", link = "";
        int most = 19;
        /** It is a dark map already; it is the app's own. */
        boolean dark, own;
    }
    private static HashMap<String, String> lines;
    private static String line(String key) {
        if (lines == null) {
            lines = new HashMap<>();
            try {
                for (String l : new String(VeinSystemDisk.bytes(VeinSystemDisk.in("app:maps.txt")), StandardCharsets.UTF_8).split("[\r\n]+")) {
                    int eq = l.indexOf('=');
                    if (eq > 0 && l.charAt(0) != '#') lines.put(l.substring(0, eq).trim(), l.substring(eq + 1).trim());
                }
            } catch (IOException e) { /* the app has none of its own */ }
        }
        String v = lines.get(key);
        return v == null ? "" : v;
    }
    private static Server server(int kind, boolean dark) {
        String name = new String[] { "standard", "muted", "satellite", "hybrid" }[kind];
        for (String key : dark ? new String[] { name + ".dark", name } : new String[] { name }) {
            if (line(key).isEmpty()) continue;
            Server s = new Server();
            s.address = line(key);
            s.by = line(key + ".by");
            s.link = line(key + ".link");
            try { s.most = Math.max(1, Math.min(22, Integer.parseInt(line(key + ".most")))); } catch (NumberFormatException e) { /* as many as most have */ }
            s.dark = key.endsWith(".dark") || kind >= 2; // a picture from above looks the same at night
            s.own = true;
            return s;
        }
        if (kind != 0) {
            if (kind >= 2) VeinMedia.notYet("satellite maps without a server for them in resources/maps.txt");
            Server s = server(0, dark);
            s.own = false;
            return s;
        }
        Server s = new Server();
        s.address = "https://tile.openstreetmap.org/{z}/{x}/{y}.png";
        s.by = "© OpenStreetMap contributors";
        s.link = "https://www.openstreetmap.org/copyright";
        return s;
    }

    /** Light for dark, with the hues as they were. */
    private static final ColorMatrix DARKER = new ColorMatrix(new float[] {
        0.4879f, -1.2155f, -0.1224f, 0, 234.75f,
        -0.3621f, -0.3655f, -0.1224f, 0, 234.75f,
        -0.3621f, -1.2155f, 0.7276f, 0, 236.75f,
        0, 0, 0, 1, 0 });
    private static ColorMatrixColorFilter filter(boolean darker, boolean paler) {
        if (!darker && !paler) return null;
        ColorMatrix m = new ColorMatrix();
        if (darker) m.set(DARKER);
        if (paler) {
            ColorMatrix gray = new ColorMatrix();
            gray.setSaturation(0.3f);
            m.postConcat(gray);
            if (!darker) m.postConcat(new ColorMatrix(new float[] { 0.8f, 0, 0, 0, 51, 0, 0.8f, 0, 0, 51, 0, 0, 0.8f, 0, 51, 0, 0, 0, 1, 0 }));
        }
        return new ColorMatrixColorFilter(m);
    }

    /** One picture: all maps share them. */
    private static final class Tile {
        Bitmap picture;
        boolean loading;
        long used, again;
        int failed;
    }
    private static final class Place {
        final String address;
        final int z, x, y;
        Place(String address, int z, int x, int y) { this.address = address; this.z = z; this.x = x; this.y = y; }
        @Override public boolean equals(Object o) { return o instanceof Place && ((Place) o).z == z && ((Place) o).x == x && ((Place) o).y == y && ((Place) o).address.equals(address); }
        @Override public int hashCode() { return ((address.hashCode() * 31 + z) * 31 + x) * 31 + y; }
    }

    /** The pictures in memory and on the disk. On the main thread, but for what reads and writes files. */
    private static final class Store {
        private static final HashMap<Place, Tile> tiles = new HashMap<>();
        static final ArrayList<VeinMediaMap> maps = new ArrayList<>();
        private static final long DAY = 86400000L;
        private static final Runnable later = Store::pump;
        private static int running;
        private static boolean cleaned;

        static Bitmap at(Place p) {
            Tile t = tiles.get(p);
            if (t == null || t.picture == null) return null;
            t.used = SystemClock.uptimeMillis();
            return t.picture;
        }

        /** Loads what the maps show, the middle first and a few at a time. */
        static void pump() {
            if (!cleaned) { cleaned = true; VeinMedia.work.execute(Store::clean); }
            HashSet<Place> needed = new HashSet<>();
            long now = SystemClock.uptimeMillis(), next = 0;
            for (VeinMediaMap m : maps) for (Place p : m.wanted()) {
                needed.add(p);
                Tile t = tiles.computeIfAbsent(p, k -> new Tile());
                if (t.loading || t.picture != null && t.again == 0) continue;
                if (t.again > now) { next = next == 0 ? t.again : Math.min(next, t.again); continue; }
                if (running < 4) load(p, t);
            }
            // A hundred that nobody shows are kept in memory.
            ArrayList<Place> idle = new ArrayList<>();
            for (Place p : tiles.keySet()) if (!needed.contains(p) && !tiles.get(p).loading) idle.add(p);
            idle.sort(Comparator.comparingLong(p -> tiles.get(p).used));
            for (int i = 0; i + 100 < idle.size(); i++) tiles.remove(idle.get(i));
            Vein.main.removeCallbacks(later);
            if (next != 0) Vein.main.postDelayed(later, next - now + 1);
        }

        private static File folder() { return new File(Vein.context.getCacheDir(), "maps"); }
        private static File file(Place p) { return new File(folder(), Integer.toHexString(p.address.hashCode()) + "/" + p.z + "/" + p.x + "/" + p.y); }

        /** From the disk, and from its server when it is not there or too old. A file's time says until when it is good. */
        private static void load(Place p, Tile t) {
            t.loading = true;
            running++;
            VeinMedia.work.execute(() -> {
                File f = file(p);
                Bitmap had = f.isFile() ? BitmapFactory.decodeFile(f.getPath()) : null;
                boolean good = had != null && f.lastModified() > System.currentTimeMillis();
                if (had != null && !good) Vein.main.post(() -> show(t, had));
                if (good) { Vein.main.post(() -> loaded(t, had)); return; }
                String url = p.address.replace("{z}", String.valueOf(p.z)).replace("{x}", String.valueOf(p.x)).replace("{y}", String.valueOf(p.y));
                VeinSystemWeb.load(url, new String[] { "User-Agent", agent() }, 20000, (outcome, status, at, head, body, words) -> {
                    Bitmap b = outcome == 0 && status == 200 && body != null ? BitmapFactory.decodeByteArray(body, 0, body.length) : null;
                    if (b != null) keep(f, body, head);
                    Vein.main.post(() -> loaded(t, b));
                });
            });
        }
        private static void show(Tile t, Bitmap b) {
            t.picture = b;
            t.used = SystemClock.uptimeMillis();
            for (VeinMediaMap m : maps) m.invalidate();
        }
        private static void loaded(Tile t, Bitmap b) {
            running--;
            t.loading = false;
            if (b != null) { t.failed = 0; t.again = 0; show(t, b); }
            else t.again = SystemClock.uptimeMillis() + (5000L << Math.min(t.failed++, 6));
            pump();
        }
        /** What asks: the app, its version, and Vein. */
        private static String agent;
        private static synchronized String agent() {
            if (agent != null) return agent;
            Context c = Vein.context;
            String name = String.valueOf(c.getApplicationInfo().loadLabel(c.getPackageManager())).replaceAll("[^A-Za-z0-9!#$%&'*+.^_`|~-]", ""), version = "";
            try { version = String.valueOf(c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName).replaceAll("[^A-Za-z0-9.+-]", ""); } catch (android.content.pm.PackageManager.NameNotFoundException e) { /* the app itself */ }
            return agent = (name.isEmpty() ? "App" : name) + "/" + (version.isEmpty() ? "1" : version) + " Vein (Android " + Build.VERSION.RELEASE.replaceAll("[^A-Za-z0-9.]", "") + "; map)";
        }

        private static final Pattern AGE = Pattern.compile("(?im)^cache-control:.*?max-age=(\\d{1,9})");
        /** For as long as the server says, and a week when it does not. */
        private static void keep(File f, byte[] body, String head) {
            long good = 7 * DAY;
            Matcher m = AGE.matcher(head == null ? "" : head);
            if (m.find()) good = Math.min(60 * DAY, Long.parseLong(m.group(1)) * 1000);
            File dir = f.getParentFile(), part = new File(dir, f.getName() + "." + Thread.currentThread().getId() + ".part");
            try {
                if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()) throw new IOException("cannot make " + dir);
                try (java.io.FileOutputStream o = new java.io.FileOutputStream(part)) { o.write(body); }
                if (!part.setLastModified(System.currentTimeMillis() + good) || !part.renameTo(f)) throw new IOException("cannot keep " + f);
            } catch (IOException e) { VeinMedia.complain("map", e); if (part.exists() && !part.delete()) VeinMedia.complain("map", new IOException("cannot delete " + part)); }
        }
        /** What is two months too old goes, and the oldest of more than 128 MB. */
        private static void clean() {
            ArrayList<File> all = new ArrayList<>();
            gather(folder(), all);
            long size = 0;
            for (File f : all) size += f.length();
            all.sort(Comparator.comparingLong(File::lastModified));
            for (File f : all) {
                if (size <= 128L << 20 && f.lastModified() + 60 * DAY > System.currentTimeMillis()) return;
                long n = f.length();
                if (f.delete()) size -= n;
            }
        }
        private static void gather(File at, ArrayList<File> all) {
            File[] in = at.listFiles();
            if (in != null) for (File f : in) if (f.isDirectory()) gather(f, all); else all.add(f);
        }
    }

    // ---- Words

    private static final class Words {
        final StaticLayout ink, rim;
        final float w, h;
        Words(String s, float size, boolean strong, float room, boolean middle, float letters) {
            TextPaint p = paint(size * letters, strong), q = paint(size * letters, strong);
            q.setStyle(Paint.Style.STROKE);
            q.setStrokeWidth(2.5f);
            q.setStrokeJoin(Paint.Join.ROUND);
            float wide = 0;
            for (String l : s.split("\n")) wide = Math.max(wide, Layout.getDesiredWidth(l, p));
            int most = (int) Math.ceil(Math.min(wide, room)) + 1;
            ink = lay(s, p, most, middle);
            rim = lay(s, q, most, middle);
            w = most;
            h = ink.getHeight();
        }
        private static TextPaint paint(float size, boolean strong) {
            TextPaint p = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG | Paint.LINEAR_TEXT_FLAG);
            p.setTextSize(size);
            p.setTypeface(Typeface.create(Typeface.DEFAULT, strong ? 600 : 400, false));
            return p;
        }
        private static StaticLayout lay(String s, TextPaint p, int w, boolean middle) {
            return StaticLayout.Builder.obtain(s, 0, s.length(), p, w).setAlignment(middle ? Layout.Alignment.ALIGN_CENTER : Layout.Alignment.ALIGN_NORMAL).setIncludePad(false).build();
        }
        void draw(Canvas c, float x, float y, int color) { c.save(); c.translate(x, y); ink.getPaint().setColor(color); ink.draw(c); c.restore(); }
        /** On a map, with a rim that lifts them off it. */
        void lifted(Canvas c, float x, float y, int color, int under) {
            c.save();
            c.translate(x, y);
            rim.getPaint().setColor(under & 0xFFFFFF | 0xBF000000);
            rim.draw(c);
            c.restore();
            draw(c, x, y, color);
        }
    }
    private Words words(String s, float size, boolean strong, float room, boolean middle) { return s.isEmpty() ? null : new Words(s, size, strong, room, middle, letters); }

    private static final class Pin {
        int id;
        double x, y;
        String title, detail;
        int[] tint;
        /** Under it, and in its callout. */
        Words name, head, more;
    }

    // ---- The view

    private final double[] region = new double[4];
    private int kind, flags = ZOOM | SCROLL, picked;
    private byte[] pinBytes = new byte[0];
    private final ArrayList<Pin> pins = new ArrayList<>(); // as they are drawn, the ones in front last
    private Server server;
    private Words by;
    private ColorMatrixColorFilter filter;
    private boolean night, looked, dirty = true, pending;
    private float letters, density = 1, w, h;

    private Spot at = new Spot(0.5, yOf(25), 0), from = at, to = at;
    private boolean flying, user, follows;
    private long flewAt;
    private static final PathInterpolator WAY = new PathInterpolator(0.3f, 0, 0.1f, 1);
    private static final float WAY_MS = 450;

    // The user's hand
    private boolean held, dragged, pinched;
    private float gripX, gripY, lastX, lastY, lastSpan;
    private int fingers;
    private long tappedAt;
    private float tappedX, tappedY;
    private VelocityTracker speed;
    private double vx, vy; // on its own, points a second
    private double goal = -1; // of a zoom on its way, about `grip`
    private boolean ticking;
    private long ticked;
    private final Runnable tick = this::tick, settling = this::settled;

    private VeinMediaLocation.Finder finder;
    private double[] me;
    private double unsure; // meters around it

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG), pictures = new Paint(Paint.FILTER_BITMAP_FLAG);

    VeinMediaMap(Context c, int slot) {
        super(c, slot);
        setWillNotDraw(false);
        setFocusable(true);
        Store.maps.add(this);
        VeinAccess.adopt(this);
        VeinLife.on(this);
        VeinGestureEdges.keep(this, VeinGestureEdges.OWN, true);
        VeinMedia.onDark(this, this::invalidate);
    }

    @Override public void set(VeinMedia.Args a) {
        VeinMedia.keep(a.str(), this);
        double[] r = { a.f64(), a.f64(), a.f64(), a.f64() };
        int k = Math.max(0, Math.min(3, a.u32()));
        flags = a.u32();
        int p = a.u32();
        if (k != kind) { kind = k; looked = false; }
        follows = (flags & FOLLOW) != 0;
        if ((flags & (USER | FOLLOW)) == 0) { lose(); me = null; }
        else {
            find();
            if (follows && me != null && !held && w > 0) go(new Spot(me[0], me[1], at.z), true);
        }
        boolean finite = true, had = false, any = false, other = false;
        for (int i = 0; i < 4; i++) { finite &= Double.isFinite(r[i]); had |= region[i] != 0; any |= r[i] != 0; other |= r[i] != region[i]; }
        if (finite && other) {
            System.arraycopy(r, 0, region, 0, 4);
            if (any) {
                user = false;
                if (w > 0 && h > 0) go(fit(r[0], r[1], r[2], r[3], at.z), had); else pending = true;
            }
        }
        byte[] rest = a.rest();
        if (!Arrays.equals(rest, pinBytes)) {
            pinBytes = rest;
            pins.clear();
            VeinMedia.Args b = new VeinMedia.Args(rest);
            for (int n = b.u32(); n > 0 && b.more(); n--) {
                Pin one = new Pin();
                one.id = b.u32();
                one.y = yOf(b.f64());
                one.x = xOf(b.f64());
                one.title = b.str();
                one.detail = b.str();
                one.tint = b.colors();
                pins.add(one);
            }
            // What is further south stands in front.
            pins.sort(Comparator.comparingDouble(one -> one.y));
            letters = 0;
        }
        picked = p;
        invalidate();
        changed();
    }

    @Override public boolean sideways() { return (flags & SCROLL) != 0; }

    // ---- Where the user is

    /** It asks nobody: before the app may know the place it looks now and then whether that changed. */
    private final Runnable find = this::find;
    private void find() {
        removeCallbacks(find);
        if (finder != null || over || !VeinLife.front || (flags & (USER | FOLLOW)) == 0) return;
        if (!VeinMedia.may("location")) { postDelayed(find, 3000); return; }
        finder = new VeinMediaLocation.Finder(0, 0, new VeinMediaLocation.Heard() {
            @Override public void at(Location l) {
                me = new double[] { xOf(l.getLongitude()), yOf(l.getLatitude()) };
                unsure = l.hasAccuracy() ? l.getAccuracy() : 0;
                if (follows && !held && w > 0) go(kept(new Spot(me[0], me[1], Math.max(at.z, 15))), true);
                invalidate();
            }
            @Override public void lost(String words, boolean denied) { lose(); postDelayed(find, 3000); }
        });
        finder.start();
    }
    /** In the background it does not look where the user is. */
    @Override public void life(boolean front) { if (front) find(); else lose(); }
    private void lose() { removeCallbacks(find); if (finder != null) finder.stop(); finder = null; }

    // ---- Where it is

    private static double world(double z) { return SIDE * Math.pow(2, z); }
    private double least() { return Math.max(0, log2(Math.max(h, 1) / SIDE)); }
    private Spot kept(Spot v) {
        double z = Math.max(least(), Math.min(Math.max(MOST, least()), v.z)), half = h / world(z) / 2;
        return new Spot(v.x - Math.floor(v.x), half >= 0.5 ? 0.5 : Math.max(half, Math.min(1 - half, v.y)), z);
    }
    /** The place with all of the region in sight. Without spans the zoom stays. */
    private Spot fit(double lat, double lon, double latSpan, double lonSpan, double z) {
        double y = yOf(lat);
        if (latSpan > 0 && lonSpan > 0) {
            double top = yOf(lat + latSpan / 2), bottom = yOf(lat - latSpan / 2);
            y = (top + bottom) / 2;
            z = log2(Math.min(w / (SIDE * Math.min(lonSpan, 360) / 360), h / (SIDE * Math.max(bottom - top, 1e-9))));
        }
        return kept(new Spot(xOf(lon), y, z));
    }
    private PointF toView(double x, double y) {
        double world = world(at.z), dx = x - at.x;
        dx -= Math.rint(dx); // the short way round
        return new PointF((float) (dx * world + w / 2), (float) ((y - at.y) * world + h / 2));
    }
    /** The map at zoom `z`, with what is under one point of the view now under another then. */
    private Spot about(float x, float y, float thenX, float thenY, double z) {
        double was = world(at.z), will = world(z);
        return new Spot(at.x + (x - w / 2) / was - (thenX - w / 2) / will, at.y + (y - h / 2) / was - (thenY - h / 2) / will, z);
    }
    private void move(Spot v) { at = kept(v); dirty = true; invalidate(); }
    private static boolean still() { return !ValueAnimator.areAnimatorsEnabled(); }

    private void go(Spot v, boolean animated) {
        v = kept(v);
        goal = -1;
        vx = vy = 0;
        // The short way round the world, too.
        v = new Spot(v.x + Math.rint(at.x - v.x), v.y, v.z);
        boolean away = Math.hypot(v.x - at.x, v.y - at.y) * world(Math.min(at.z, v.z)) > 4 * Math.max(w, h);
        if (!animated || away || still() || w <= 0) { flying = false; move(v); return; }
        from = at;
        to = v;
        flying = true;
        flewAt = SystemClock.uptimeMillis();
        dirty = true;
        run();
        invalidate();
    }
    private void zoomAt(float x, float y, double more, boolean smooth) {
        byUser();
        double was = goal >= 0 ? goal : at.z;
        double z = Math.max(least(), Math.min(Math.max(MOST, least()), was + more));
        gripX = x;
        gripY = y;
        if (!smooth || still()) { goal = -1; move(about(x, y, x, y, z)); settle(300); }
        else { goal = z; run(); }
    }
    private void byUser() { follows = false; user = true; flying = false; removeCallbacks(settling); }

    private void run() {
        if (ticking) return;
        ticking = true;
        ticked = SystemClock.uptimeMillis();
        postOnAnimation(tick);
    }
    private void tick() {
        ticking = false;
        if (over || !isAttachedToWindow()) return;
        long now = SystemClock.uptimeMillis();
        double secs = Math.max(0, Math.min(0.1, (now - ticked) / 1000.0));
        ticked = now;
        if (step(now, secs)) { ticking = true; postOnAnimation(tick); }
    }
    /** One frame of what moves by itself; false when it came to rest. */
    private boolean step(long now, double secs) {
        if (flying) {
            float gone = (now - flewAt) / WAY_MS;
            if (gone >= 1) { flying = false; move(to); if (user) settle(0); return false; }
            double t = WAY.getInterpolation(gone), dz = to.z - from.z;
            // So that the place that stays where it is does so all the way.
            double u = Math.abs(dz) < 0.01 ? t : (1 - Math.pow(2, -dz * t)) / (1 - Math.pow(2, -dz));
            at = new Spot(from.x + (to.x - from.x) * u, from.y + (to.y - from.y) * u, from.z + dz * t);
            invalidate();
            return true;
        }
        if (goal >= 0) {
            double rest = goal - at.z;
            boolean ends = Math.abs(rest) < 0.005;
            move(about(gripX, gripY, gripX, gripY, ends ? goal : at.z + rest * (1 - Math.exp(-secs * 14))));
            if (ends) { goal = -1; settle(150); }
            return !ends;
        }
        if (vx != 0 || vy != 0) {
            double world = world(at.z), slows = Math.exp(-secs * 4.5);
            Spot v = new Spot(at.x - vx * secs / world, at.y - vy * secs / world, at.z);
            vx *= slows;
            vy *= slows;
            boolean ends = Math.hypot(vx, vy) < 12;
            if (ends) vx = vy = 0;
            move(v);
            if (ends) settle(0);
            return !ends;
        }
        return false;
    }
    /** The user let go: once all is still the app hears where the map is. */
    private void settle(int wait) { removeCallbacks(settling); postDelayed(settling, wait); }
    private void settled() {
        if (!user || held || flying || goal >= 0 || vx != 0 || vy != 0) return;
        user = false;
        double world = world(at.z), half = h / world / 2;
        emit(VeinMedia.ON_MAP_MOVE, 0, new VeinMedia.Out().f64(latOf(at.y)).f64(lonOf(at.x)).f64(latOf(at.y - half) - latOf(at.y + half)).f64(Math.min(360, w / world * 360)).done());
        changed();
    }

    // ---- How it looks

    @Override protected void onSizeChanged(int nw, int nh, int ow, int oh) {
        super.onSizeChanged(nw, nh, ow, oh);
        room(nw, nh);
    }
    /** Another display size leaves the map as large in pixels, but not in points. */
    @Override protected void onConfigurationChanged(android.content.res.Configuration c) {
        super.onConfigurationChanged(c);
        if (density == VeinMedia.density()) return;
        letters = 0;
        room(getWidth(), getHeight());
        invalidate();
    }
    private void room(int nw, int nh) {
        density = VeinMedia.density();
        boolean first = w <= 0 || h <= 0;
        w = nw / density;
        h = nh / density;
        if (w <= 0 || h <= 0) return;
        if (first) {
            at = pending ? fit(region[0], region[1], region[2], region[3], 11) : kept(at);
            pending = false;
        } else at = kept(at);
        if (flying) to = kept(to);
        dirty = true;
    }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); dirty = true; invalidate(); }
    @Override protected void onDetachedFromWindow() { super.onDetachedFromWindow(); if (flying) { flying = false; at = kept(to); } goal = -1; vx = vy = 0; ticking = false; removeCallbacks(tick); }

    /** What depends on the kind, the light or dark look and the size of letters. */
    private void look() {
        boolean dark = VeinMedia.dark();
        if (!looked || night != dark) {
            night = dark;
            server = server(kind, night);
            filter = filter(night && !server.dark, kind == 1 && !server.own);
            looked = dirty = true;
            letters = 0;
        }
        float scale = getResources().getConfiguration().fontScale;
        if (letters == scale) return;
        letters = scale;
        by = words(server.by, 10, false, 400, false);
        for (Pin p : pins) {
            p.name = words(p.title, 11, true, 140, true);
            p.head = words(p.title, 13, true, 240, false);
            p.more = words(p.detail, 12, false, 240, false);
        }
    }
    private int ink() { return night ? 0xFFFFFFFF : 0xFF1A1A1F; }
    private int rim() { return night ? 0xFF1A1A1F : 0xFFFFFFFF; }
    private Paint fill(int color) { paint.setStyle(Paint.Style.FILL); paint.setColor(color); return paint; }

    @Override protected void onDraw(Canvas c) {
        if (w <= 0 || h <= 0) return;
        look();
        // Only what is drawn is loaded.
        if (dirty) { dirty = false; Vein.main.removeCallbacks(Store.later); Vein.main.post(Store.later); }
        c.save();
        c.scale(density, density);
        c.clipRect(0, 0, w, h);
        tiles(c);
        if (me != null && (flags & USER) != 0) {
            PointF p = toView(me[0], me[1]);
            float r = (float) (unsure / (AROUND * Math.cos(latOf(me[1]) * Math.PI / 180)) * world(at.z));
            if (r > 14) c.drawCircle(p.x, p.y, r, fill(0x260A84FF));
            c.drawCircle(p.x, p.y + 0.5f, 11.5f, fill(0x33000000));
            c.drawCircle(p.x, p.y, 11, fill(0xFFFFFFFF));
            c.drawCircle(p.x, p.y, 7.5f, fill(0xFF0A84FF));
        }
        Pin top = chosen();
        // Names that would lie on others stay away.
        ArrayList<RectF> taken = new ArrayList<>();
        for (int i = pins.size() - 1; i >= 0; i--) {
            Pin p = pins.get(i);
            if (p == top || p.name == null) continue;
            PointF q = toView(p.x, p.y);
            RectF r = new RectF(Math.round(q.x - p.name.w / 2), Math.round(q.y + 2), 0, 0);
            r.right = r.left + p.name.w;
            r.bottom = r.top + p.name.h;
            if (!r.intersects(0, 0, w, h)) continue;
            boolean free = true;
            for (RectF o : taken) free &= !RectF.intersects(o, r);
            if (!free) continue;
            taken.add(r);
            p.name.lifted(c, r.left, r.top, ink(), rim());
        }
        for (Pin p : pins) if (p != top) pin(c, p);
        if (top != null) { pin(c, top); callout(c, top); }
        if ((flags & SCALE) != 0) scale(c);
        if (by != null) {
            RectF r = byBox();
            c.drawRect(r, fill(night ? 0xB31A1A1F : 0xBFFFFFFF));
            by.draw(c, r.left + 5, r.top + 1, ink());
        }
        c.restore();
    }
    private int level(double z) { return Math.max(0, Math.min(server.most, (int) Math.floor(z + log2(density) * 0.5 + 0.3))); }
    private void tiles(Canvas c) {
        c.drawRect(0, 0, w, h, fill(night && !server.dark ? 0xFF1C1F24 : kind >= 2 && server.own ? 0xFF10141A : 0xFFE8EAED));
        pictures.setColorFilter(filter);
        double world = world(at.z);
        // On its way from far off there would be very many of the ones it goes to: coarser ones do until it is near.
        int z = level(flying ? to.z : at.z);
        while (z > 0 && w * h / Math.pow(world / (1 << z), 2) > 300) z--;
        int n = 1 << z;
        double left = at.x * world - w / 2, top = at.y * world - h / 2, side = world / n;
        for (int y = Math.max(0, (int) Math.floor(top / side)); y <= Math.min(n - 1, (int) Math.floor((top + h) / side)); y++)
            for (int x = (int) Math.floor(left / side); x <= (int) Math.floor((left + w) / side); x++) {
                RectF r = new RectF(even(x * side - left), even(y * side - top), even((x + 1) * side - left), even((y + 1) * side - top));
                int wx = Math.floorMod(x, n);
                Bitmap b = Store.at(new Place(server.address, z, wx, y));
                if (b != null) { c.drawBitmap(b, null, r, pictures); continue; }
                // Until it is there: a part of a coarser one, and finer ones on that.
                for (int up = 1; up <= Math.min(z, 6); up++) {
                    if ((b = Store.at(new Place(server.address, z - up, wx >> up, y >> up))) == null) continue;
                    int parts = 1 << up, pw = Math.max(1, b.getWidth() / parts), ph = Math.max(1, b.getHeight() / parts), px = (wx & (parts - 1)) * pw, py = (y & (parts - 1)) * ph;
                    c.drawBitmap(b, new Rect(px, py, px + pw, py + ph), r, pictures);
                    break;
                }
                for (int i = 0; i < 4; i++) {
                    if ((b = Store.at(new Place(server.address, z + 1, wx * 2 + (i & 1), y * 2 + (i >> 1)))) == null) continue;
                    float mx = even((x + 0.5) * side - left), my = even((y + 0.5) * side - top);
                    c.drawBitmap(b, null, new RectF((i & 1) != 0 ? mx : r.left, i >> 1 != 0 ? my : r.top, (i & 1) != 0 ? r.right : mx, i >> 1 != 0 ? r.bottom : my), pictures);
                }
            }
    }
    /** Edges lie on whole pixels, so that nothing shines through between two. */
    private float even(double v) { return (float) (Math.rint(v * density) / density); }

    /** What it needs to show where it is, or where it is going, the middle first. */
    private List<Place> wanted() {
        ArrayList<Place> all = new ArrayList<>();
        if (over || !looked || !isShown() || w <= 0 || h <= 0) return all;
        Spot v = flying ? to : at;
        int z = level(v.z), n = 1 << z;
        double world = world(v.z), mx = v.x * n, my = v.y * n, hw = w / world * n / 2, hh = h / world * n / 2;
        ArrayList<double[]> far = new ArrayList<>();
        for (int y = Math.max(0, (int) Math.floor(my - hh)); y <= Math.min(n - 1, (int) Math.floor(my + hh)); y++)
            for (int x = (int) Math.floor(mx - hw); x <= (int) Math.floor(mx + hw); x++) far.add(new double[] { Math.hypot(x + 0.5 - mx, y + 0.5 - my), Math.floorMod(x, n), y });
        far.sort(Comparator.comparingDouble(p -> p[0]));
        for (double[] p : far) all.add(new Place(server.address, z, (int) p[1], (int) p[2]));
        return all;
    }

    private Pin chosen() { if (picked != 0) for (Pin p : pins) if (p.id == picked) return p; return null; }
    /** A round head on a point, larger when it is chosen. */
    private RectF boxOf(Pin p) {
        PointF q = toView(p.x, p.y);
        float r = picked != 0 && p.id == picked ? 19 : 13;
        return new RectF(q.x - r, q.y - r * 2.45f, q.x + r, q.y);
    }
    private void pin(Canvas c, Pin p) {
        RectF b = boxOf(p);
        if (!b.intersects(0, 0, w, h)) return;
        float r = b.width() / 2, cx = b.centerX(), cy = b.top + r;
        int tint = p.tint[night ? 1 : 0];
        if (tint >>> 24 == 0) tint = night ? 0xFFFF453A : 0xFFFF3B30;
        Path shape = new Path();
        shape.moveTo(cx, b.bottom);
        // The head but for its lowest part, from which the sides run to the point.
        shape.arcTo(new RectF(cx - r, cy - r, cx + r, cy + r), 90 + 34.4f, 360 - 68.8f, false);
        shape.close();
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2);
        paint.setColor(0x2E000000);
        c.drawPath(shape, paint);
        c.drawPath(shape, fill(tint));
        c.drawCircle(cx, cy, r * 0.38f, fill(0xFFFFFFFF));
    }
    private void callout(Canvas c, Pin p) {
        if (p.head == null) return;
        RectF b = boxOf(p);
        float bw = Math.max(p.head.w, p.more == null ? 0 : p.more.w) + 24, bh = p.head.h + (p.more == null ? 0 : p.more.h) + 16;
        // Over it, and in sight as long as the pin is.
        float least = Math.min(4, b.left), most = Math.max(Math.max(w - 4 - bw, b.right - bw), least);
        float x = Math.round(Math.max(least, Math.min(most, b.centerX() - bw / 2)));
        float y = Math.round(b.top - bh - 6 < 4 && b.bottom + 6 + bh < h ? b.bottom + 6 : b.top - bh - 6);
        RectF r = new RectF(x, y, x + bw, y + bh);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2);
        paint.setColor(0x2E000000);
        c.drawRoundRect(r, 8, 8, paint);
        c.drawRoundRect(r, 8, 8, fill(night ? 0xFF2C2C2E : 0xFFFFFFFF));
        p.head.draw(c, x + 12, y + 8, ink());
        if (p.more != null) p.more.draw(c, x + 12, y + 8 + p.head.h, ink() & 0xFFFFFF | 0xA6000000);
    }
    private RectF byBox() { return new RectF(w - by.w - 10, h - by.h - 2, w, h); }
    private void scale(Canvas c) {
        boolean miles = !LocaleData.MeasurementSystem.SI.equals(LocaleData.getMeasurementSystem(ULocale.getDefault()));
        double meters = AROUND * Math.cos(latOf(at.y) * Math.PI / 180) / world(at.z); // in a point
        double unit = miles ? 0.3048 : 1;
        String name = miles ? "ft" : "m";
        if (meters * 100 >= (miles ? 1609.344 : 1000)) { unit = miles ? 1609.344 : 1000; name = miles ? "mi" : "km"; }
        // The longest of 1, 2, 5, 10, 20 … that fits in a hundred points
        double room = meters * 100 / unit, ten = Math.pow(10, Math.floor(Math.log10(Math.max(room, 1e-6))));
        double n = room / ten >= 5 ? 5 * ten : room / ten >= 2 ? 2 * ten : ten;
        float wide = (float) (n * unit / meters), y = h - 12;
        for (int i = 0; i < 2; i++) {
            float more = i == 0 ? 1.5f : 0;
            Paint p = fill(i == 0 ? rim() : ink());
            c.drawRect(12 - more, y - 1 - more, 12 + wide + more, y + 1 + more, p);
            c.drawRect(12 - more, y - 5 - more, 14 + more, y + 1 + more, p);
            c.drawRect(10 + wide - more, y - 5 - more, 12 + wide + more, y + 1 + more, p);
        }
        Words l = new Words((n >= 1 ? String.valueOf(Math.round(n)) : String.format(Locale.getDefault(), "%.2g", n)) + " " + name, 10, true, 200, false, letters);
        l.lifted(c, 17, y - 5 - l.h, ink(), rim());
    }

    // ---- What the user does

    private Pin pinAt(float x, float y) {
        Pin top = chosen();
        if (top != null && boxOf(top).contains(x, y)) return top;
        for (int i = pins.size() - 1; i >= 0; i--) {
            RectF r = boxOf(pins.get(i));
            r.inset(-6, -6); // a finger is not that exact
            if (r.contains(x, y)) return pins.get(i);
        }
        return null;
    }
    private void choose(int id) {
        if (id == picked) return;
        picked = id;
        invalidate();
        changed();
        emit(VeinMedia.ON_MAP_PICK, id, null);
    }
    private void openBy() { if (server != null && !server.link.isEmpty()) Vein.open(server.link); }

    @Override public boolean onInterceptTouchEvent(MotionEvent e) { return true; }
    @Override public boolean onTouchEvent(MotionEvent e) {
        int what = e.getActionMasked();
        if (what != MotionEvent.ACTION_DOWN && !held) return true;
        if (what == MotionEvent.ACTION_DOWN) {
            held = true;
            dragged = pinched = false;
            fingers = 0;
            gripX = e.getX() / density;
            gripY = e.getY() / density;
            // A hand on it stops it.
            if (vx != 0 || vy != 0 || goal >= 0 || flying && user) { vx = vy = 0; goal = -1; flying = false; dragged = true; dirty = true; }
            if ((flags & (SCROLL | ZOOM)) != 0 && getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
            speed = VelocityTracker.obtain();
        }
        speed.addMovement(e);
        // Where the fingers are together, and how far apart.
        int up = what == MotionEvent.ACTION_POINTER_UP ? e.getActionIndex() : -1, n = 0;
        float x = 0, y = 0, span = 0;
        for (int i = 0; i < e.getPointerCount(); i++) if (i != up) { x += e.getX(i) / density; y += e.getY(i) / density; n++; }
        x /= n;
        y /= n;
        for (int i = 0; i < e.getPointerCount(); i++) if (i != up) span += (float) Math.hypot(e.getX(i) / density - x, e.getY(i) / density - y) / n;
        if (n != fingers) { fingers = n; lastX = x; lastY = y; lastSpan = span; }
        switch (what) {
            case MotionEvent.ACTION_MOVE: hand(x, y, span); break;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_CANCEL: {
                held = false;
                speed.computeCurrentVelocity(1000);
                double sx = speed.getXVelocity() / density, sy = speed.getYVelocity() / density;
                speed.recycle();
                speed = null;
                if (dragged) {
                    if (what == MotionEvent.ACTION_UP && user && !pinched && (flags & SCROLL) != 0 && Math.hypot(sx, sy) > 80 && !still()) { vx = sx; vy = sy; run(); }
                    else settle(0);
                } else if (what == MotionEvent.ACTION_UP) tap(x, y, e.getEventTime());
                break;
            }
            default: break;
        }
        return true;
    }
    private void hand(float x, float y, float span) {
        boolean pinches = fingers > 1 && (flags & ZOOM) != 0 && span > 1 && lastSpan > 1, drags = (flags & SCROLL) != 0;
        if (!pinches && !drags) return;
        if (!dragged) {
            float slop = ViewConfiguration.get(getContext()).getScaledTouchSlop() / density;
            if (Math.hypot(x - lastX, y - lastY) < slop && Math.abs(span - lastSpan) < slop / 2) return;
            dragged = true;
            // It follows from here, without a jump over what it took to tell.
            lastX = x;
            lastY = y;
            lastSpan = span;
        }
        byUser();
        pinched |= pinches;
        double z = pinches ? kept(new Spot(at.x, at.y, at.z + log2(span / lastSpan))).z : at.z;
        // What was between the fingers stays there.
        move(about(drags ? lastX : x, drags ? lastY : y, x, y, z));
        lastX = x;
        lastY = y;
        lastSpan = span;
    }
    private void tap(float x, float y, long now) {
        if (by != null && byBox().contains(x, y)) { openBy(); return; }
        Pin on = pinAt(x, y);
        boolean twice = now - tappedAt < ViewConfiguration.getDoubleTapTimeout() && Math.hypot(x - tappedX, y - tappedY) < 40;
        tappedAt = twice ? 0 : now;
        tappedX = x;
        tappedY = y;
        if (twice && on == null && (flags & ZOOM) != 0) { zoomAt(x, y, 1, true); return; }
        choose(on == null ? 0 : on.id);
    }
    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        float n = e.getActionMasked() == MotionEvent.ACTION_SCROLL ? e.getAxisValue(MotionEvent.AXIS_VSCROLL) : 0;
        if (n == 0 || (flags & ZOOM) == 0) return super.onGenericMotionEvent(e);
        zoomAt(e.getX() / density, e.getY() / density, n / 2, Math.abs(n) >= 0.5);
        return true;
    }
    @Override public boolean onKeyDown(int key, KeyEvent e) {
        double dx = 0, dy = 0, step = e.isShiftPressed() ? 1 : 0.25;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_LEFT: dx = -step; break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: dx = step; break;
            case KeyEvent.KEYCODE_DPAD_UP: dy = -step; break;
            case KeyEvent.KEYCODE_DPAD_DOWN: dy = step; break;
            case KeyEvent.KEYCODE_PLUS: case KeyEvent.KEYCODE_EQUALS: case KeyEvent.KEYCODE_NUMPAD_ADD: if ((flags & ZOOM) == 0) return false; zoomAt(w / 2, h / 2, 1, true); return true;
            case KeyEvent.KEYCODE_MINUS: case KeyEvent.KEYCODE_NUMPAD_SUBTRACT: if ((flags & ZOOM) == 0) return false; zoomAt(w / 2, h / 2, -1, true); return true;
            case KeyEvent.KEYCODE_ESCAPE: if (picked == 0) return false; choose(0); return true;
            default: return super.onKeyDown(key, e);
        }
        if ((flags & SCROLL) == 0) return super.onKeyDown(key, e);
        Spot v = flying ? to : at;
        byUser();
        go(new Spot(v.x + dx * w / world(v.z), v.y + dy * h / world(v.z), v.z), true);
        if (!flying) settle(300);
        return true;
    }

    // ---- For who does not see it: a marker each, and who made the map

    private void changed() { VeinAccessParts.changed(this); }
    @Override protected boolean dispatchHoverEvent(MotionEvent e) { return VeinAccessParts.hover(this, e) || super.dispatchHoverEvent(e); }
    @Override public int parts() { return pins.size() + (by == null ? 0 : 1); }
    @Override public void part(int i, AccessibilityNodeInfo n, Rect bounds) {
        Pin p = i < pins.size() ? pins.get(i) : null;
        n.setClassName("android.widget.Button");
        n.setContentDescription(p == null ? server.by : p.title.isEmpty() ? (p.detail.isEmpty() ? VeinAccessWords.word(VeinAccessWords.MARKER) : p.detail) : p.detail.isEmpty() ? p.title : p.title + ", " + p.detail);
        n.setSelected(p != null && picked != 0 && p.id == picked);
        n.setClickable(true);
        n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
        RectF b = p == null ? byBox() : boxOf(p);
        bounds.set(Math.round(b.left * density), Math.round(b.top * density), Math.round(b.right * density), Math.round(b.bottom * density));
        if (!bounds.intersect(0, 0, getWidth(), getHeight())) bounds.setEmpty();
    }
    @Override public boolean act(int i, int action, Bundle args) {
        if (action != AccessibilityNodeInfo.ACTION_CLICK) return false;
        if (i < pins.size()) choose(pins.get(i).id); else openBy();
        return true;
    }

    @Override public void gone() {
        lose();
        removeCallbacks(settling);
        removeCallbacks(tick);
        Store.maps.remove(this);
    }
}
