package io.github.atresnjo.vein;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.http.HttpResponseCache;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.ConnectException;
import java.net.CookieHandler;
import java.net.CookieManager;
import java.net.CookiePolicy;
import java.net.HttpURLConnection;
import java.net.MalformedURLException;
import java.net.NoRouteToHostException;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.net.UnknownHostException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;

/**
 * Requests to servers with the system's HttpURLConnection, its TLS and proxies, one cookie jar for the app while it
 * runs and a cache on the disk: `fetch` and `fetching` of system/http.blood, server-sent events (`events` of
 * system/socket.blood), and `load` for other parts, such as pictures from the web.
 */
public final class VeinSystemWeb {
    private VeinSystemWeb() {}

    static final int ON_HEAD = 3200, ON_SENT = 3201, ON_PART = 3202, ON_DONE = 3203, ON_LOST = 3204;
    static final int ON_STREAM = 3220, ON_EVENT = 3221, ON_STREAM_LOST = 3222;
    /** So much of a body may wait for the main thread before the network is held back. */
    private static final int FULL = 1 << 20;

    private static boolean ready;
    /** The cookie jar and the cache, once. Any thread. */
    static synchronized void ready() {
        if (ready) return;
        ready = true;
        if (CookieHandler.getDefault() == null) CookieHandler.setDefault(new CookieManager(null, CookiePolicy.ACCEPT_ORIGINAL_SERVER));
        Context c = VeinSystem.app();
        if (c != null && HttpResponseCache.getInstalled() == null) {
            try { HttpResponseCache.install(new File(c.getCacheDir(), "vein-http"), 128L << 20); } catch (IOException e) { /* no cache */ }
        }
    }

    /** How many requests may read or write the cache, and whether it goes once they are over. */
    private static int using;
    private static boolean forgets;
    /** A request starts: whether it may use the cache, which one of its `own` never does. One that may calls `ended`. */
    private static synchronized boolean starts(boolean own) {
        ready();
        boolean yes = !own && !forgets;
        if (yes) using++;
        return yes;
    }
    private static synchronized void ended() {
        if (--using == 0 && forgets) forget();
    }
    /** Forgets what the cache on the disk has. Emptied under a request that writes to it, the cache would fail that
     *  request: it goes when the last of them is over, and requests until then do without. Not for the main thread. */
    static synchronized void forget() {
        forgets = using > 0;
        if (forgets) return;
        HttpResponseCache h = HttpResponseCache.getInstalled();
        if (h == null) return;
        try { h.delete(); } catch (IOException e) { /* nothing was kept */ }
        ready = false;
        ready();
    }

    /** What a request asks for: system/http.blood's `Request` and headers. */
    static final class Ask {
        String url = "", verb = "", from = "", into = "";
        int patience = 60000;
        boolean follow = true;
        /** The headers are for this server alone: no redirect to another one takes them along, and nothing is kept on the disk. */
        boolean own;
        String[][] headers = new String[0][];
        byte[] body = new byte[0];

        static Ask read(VeinSystem.In a) {
            Ask q = new Ask();
            q.url = a.str(); q.verb = a.str(); q.from = a.str(); q.into = a.str();
            int p = a.u32();
            q.patience = p == 0 ? 60000 : p;
            q.follow = a.bool();
            q.headers = a.pairs();
            q.body = a.blob();
            return q;
        }
    }

    /** Thrown when a request was cancelled. */
    static final class Cancelled extends IOException { Cancelled() { super("cancelled"); } }
    /** Thrown for what is wrong with the request itself. */
    static final class Wrong extends IOException { Wrong(String words) { super(words); } }

    /** A web address of http or https, or why not. */
    static URL web(String url, String... schemes) throws Wrong {
        try {
            URL u = new URL(url);
            String s = u.getProtocol().toLowerCase(Locale.ROOT);
            boolean known = false;
            for (String k : schemes.length == 0 ? new String[] { "http", "https" } : schemes) known |= k.equals(s);
            if (!known || u.getHost() == null || u.getHost().isEmpty()) throw new Wrong("not a web address: " + url);
            return u;
        } catch (MalformedURLException e) {
            throw new Wrong("not a web address: " + url);
        }
    }

    /** Whether the system knows of no way out. */
    static boolean offline() {
        Context c = VeinSystem.app();
        if (c == null) return false;
        ConnectivityManager m = (ConnectivityManager) c.getSystemService(Context.CONNECTIVITY_SERVICE);
        try { return m != null && m.getActiveNetwork() == null; } catch (SecurityException e) { return false; }
    }
    /** system/reply.blood's outcome of what went wrong. */
    static int outcome(Throwable e) {
        if (e instanceof Cancelled) return VeinSystem.CANCELLED;
        if (e instanceof SocketTimeoutException) return VeinSystem.TIMED_OUT;
        if (e instanceof UnknownHostException || e instanceof ConnectException || e instanceof NoRouteToHostException) return offline() ? VeinSystem.OFFLINE : VeinSystem.FAILED;
        if (e instanceof SecurityException) return VeinSystem.DENIED;
        if (e instanceof FileNotFoundException) return VeinSystem.NOTHING;
        return VeinSystem.FAILED;
    }
    static String words(Throwable e) {
        if (e instanceof UnknownHostException) return "the name was not found: " + VeinSystem.why(e);
        return VeinSystem.why(e);
    }

    /** The head's lines, `Name: value`, without those Android adds itself. */
    static String head(HttpURLConnection c) {
        StringBuilder s = new StringBuilder();
        for (Map.Entry<String, List<String>> h : c.getHeaderFields().entrySet()) {
            String name = h.getKey();
            if (name == null || name.regionMatches(true, 0, "X-Android-", 0, 10)) continue;
            s.append(name).append(": ").append(String.join(", ", h.getValue())).append('\n');
        }
        return s.toString();
    }
    private static boolean sameOrigin(URL a, URL b) {
        return a.getProtocol().equalsIgnoreCase(b.getProtocol()) && a.getHost().equalsIgnoreCase(b.getHost())
            && (a.getPort() == -1 ? a.getDefaultPort() : a.getPort()) == (b.getPort() == -1 ? b.getDefaultPort() : b.getPort());
    }
    private static String[][] without(String[][] all, String... names) {
        ArrayList<String[]> out = new ArrayList<>();
        outer:
        for (String[] h : all) { for (String n : names) if (n.equalsIgnoreCase(h[0])) continue outer; out.add(h); }
        return out.toArray(new String[0][]);
    }

    /** One request: for `fetch` (a request), `fetching` (a source's ticket) or `load` (Java). */
    static final class Call implements Runnable, VeinSystem.Source {
        final Ask q;
        /** The body comes at the end, whole. */
        final boolean whole;
        int request;
        long ticket;
        String key = "";
        Loaded loaded;
        volatile boolean cancelled, dropped;
        private volatile HttpURLConnection conn;
        private boolean caches;
        private File into;
        // What waits for the main thread, under `lock`.
        private final Object lock = new Object();
        private final ByteArrayOutputStream pending = new ByteArrayOutputStream();
        private long got, all, sentDone, sentAll;
        private boolean newSent, newPart, due;
        // What came, for the answer.
        private int status;
        private String url = "", lines = "";
        private final ByteArrayOutputStream body = new ByteArrayOutputStream();

        Call(Ask q, boolean whole) { this.q = q; this.whole = whole; }

        void begin() { VeinSystem.net.execute(this); }
        /** Ends as cancelled. */
        void cancel() {
            cancelled = true;
            synchronized (lock) { lock.notifyAll(); }
            HttpURLConnection c = conn;
            if (c != null) VeinSystem.net.execute(c::disconnect);
        }
        /** Ends without another word. */
        @Override public void stop() { dropped = true; cancel(); }

        @Override public void run() {
            OutputStream file = null;
            File half = null;
            caches = starts(q.own);
            try {
                if (!q.into.isEmpty()) into = VeinSystemDisk.file(q.into);
                HttpURLConnection c = open();
                status = c.getResponseCode();
                url = c.getURL().toString();
                lines = head(c);
                all = Math.max(0, c.getContentLengthLong());
                InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream();
                if (!whole) VeinSystem.main.post(this::headed);
                if (into != null && status >= 200 && status < 300) {
                    File dir = into.getParentFile();
                    if (dir != null && !dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot make " + dir);
                    half = new File(dir, ".vein-" + UUID.randomUUID());
                    file = new FileOutputStream(half);
                }
                byte[] buf = new byte[65536];
                if (in != null) {
                    try (InputStream i = in) {
                        for (int n; (n = i.read(buf)) > 0; ) {
                            if (cancelled) throw new Cancelled();
                            took(buf, n, file);
                        }
                    }
                }
                if (cancelled) throw new Cancelled();
                if (file != null) {
                    file.close();
                    file = null;
                    if (into.exists() && !into.delete()) throw new IOException("cannot replace " + into);
                    if (!half.renameTo(into)) throw new IOException("cannot move the file to " + into);
                    half = null;
                }
                end(null);
            } catch (Throwable e) {
                end(cancelled && !(e instanceof Cancelled) ? new Cancelled() : e);
            } finally {
                if (file != null) try { file.close(); } catch (IOException e) { /* gone */ }
                if (half != null) half.delete();
                HttpURLConnection c = conn;
                if (c != null) c.disconnect();
                if (caches) ended();
            }
        }

        /** The connection, after the redirects it follows, with what it sends sent. */
        private HttpURLConnection open() throws IOException {
            URL u = web(q.url);
            byte[] sending = q.body;
            String from = q.from;
            String verb = !q.verb.isEmpty() ? q.verb.toUpperCase(Locale.ROOT) : sending.length > 0 || !from.isEmpty() ? "POST" : "GET";
            String[][] headers = q.headers;
            for (int hops = 0; ; hops++) {
                if (cancelled) throw new Cancelled();
                HttpURLConnection c = (HttpURLConnection) u.openConnection();
                conn = c;
                c.setInstanceFollowRedirects(false);
                c.setConnectTimeout(q.patience);
                c.setReadTimeout(q.patience);
                c.setRequestMethod(verb);
                for (String[] h : headers) c.addRequestProperty(h[0], h[1]);
                if (!caches) c.setUseCaches(false);
                if (sending.length > 0 || !from.isEmpty()) send(c, sending, from);
                int s = c.getResponseCode();
                if (!q.follow || !(s == 301 || s == 302 || s == 303 || s == 307 || s == 308) || hops >= 20) return c;
                String to = c.getHeaderField("Location");
                if (to == null) return c;
                URL next;
                try { next = web(new URL(u, to).toString()); } catch (IOException e) { return c; }
                c.disconnect();
                if (s == 303 || ((s == 301 || s == 302) && verb.equals("POST"))) {
                    verb = "GET"; sending = new byte[0]; from = "";
                    headers = without(headers, "Content-Type", "Content-Length");
                }
                // What a header says of the user stays with the server it was meant for.
                if (!sameOrigin(u, next)) headers = q.own ? new String[0][] : without(headers, "Authorization", "Cookie", "Proxy-Authorization");
                u = next;
            }
        }
        private void send(HttpURLConnection c, byte[] bytes, String from) throws IOException {
            long n = from.isEmpty() ? bytes.length : VeinSystemDisk.size(from);
            c.setDoOutput(true);
            if (n >= 0) c.setFixedLengthStreamingMode(n); else c.setChunkedStreamingMode(0);
            byte[] buf = new byte[65536];
            long done = 0;
            try (InputStream in = from.isEmpty() ? new ByteArrayInputStream(bytes) : VeinSystemDisk.in(from); OutputStream o = c.getOutputStream()) {
                for (int k; (k = in.read(buf)) > 0; ) {
                    if (cancelled) throw new Cancelled();
                    o.write(buf, 0, k);
                    done += k;
                    sent(done, Math.max(n, 0));
                }
            }
        }

        // ---- What comes, on the request's thread

        private void sent(long done, long of) {
            if (whole) return;
            synchronized (lock) { sentDone = done; sentAll = of; newSent = true; }
            soon();
        }
        private void took(byte[] b, int n, OutputStream file) throws IOException {
            if (file != null) file.write(b, 0, n);
            else if (whole) { body.write(b, 0, n); return; }
            synchronized (lock) {
                got += n;
                newPart = true;
                if (file == null) pending.write(b, 0, n);
                // A slow app holds the network back.
                while (file == null && pending.size() > FULL && !cancelled) {
                    try { lock.wait(100); } catch (InterruptedException e) { throw new Cancelled(); }
                }
            }
            soon();
        }
        /** Gathers what comes within a frame, and mere numbers within a tenth of a second. */
        private void soon() {
            long wait;
            synchronized (lock) {
                if (due) return;
                due = true;
                wait = into != null || !newPart ? 100 : 16;
            }
            VeinSystem.main.postDelayed(this::flush, wait);
        }

        // ---- On the main thread

        private void headed() {
            if (dropped || cancelled) return;
            VeinSystem.emit(ticket, ON_HEAD, 0, answer().u32(0).bytes());
        }
        private VeinSystem.Out answer() { return new VeinSystem.Out().u32(status).str(url).str(lines); }
        private void flush() {
            byte[] bytes = null;
            boolean s, p;
            long sd, sa, g, a;
            synchronized (lock) {
                due = false;
                s = newSent; p = newPart;
                newSent = false; newPart = false;
                sd = sentDone; sa = sentAll; g = got; a = all;
                if (p && into == null) { bytes = pending.toByteArray(); pending.reset(); }
                lock.notifyAll();
            }
            if (dropped) return;
            if (s) VeinSystem.emit(ticket, ON_SENT, 0, new VeinSystem.Out().u64(sd).u64(sa).bytes());
            if (p) VeinSystem.emit(ticket, ON_PART, 0, new VeinSystem.Out().u64(g).u64(a).blob(bytes).bytes());
        }
        /** It ended; `e` is null when it went well. On the request's thread. */
        private void end(Throwable e) {
            if (loaded != null) {
                int o = e == null ? VeinSystem.DONE : outcome(e);
                loaded.loaded(o, status, url, lines, e == null ? body.toByteArray() : null, e == null ? "" : words(e));
                return;
            }
            VeinSystem.main.post(() -> {
                if (whole) { fetched(this, e); return; }
                flush();
                if (dropped) return;
                if (e == null) VeinSystem.emit(ticket, ON_DONE, 0, null);
                else VeinSystem.emit(ticket, ON_LOST, 0, VeinSystem.lost(outcome(e), words(e)));
            });
        }
    }

    // ---- fetch: the whole answer in one reply

    private static final HashMap<String, Call> named = new HashMap<>();

    static void fetch(int request, VeinSystem.In a) {
        String key = a.str();
        Call was = named.remove(key);
        if (was != null) was.cancel();
        Call c = new Call(Ask.read(a), true);
        c.request = request;
        c.key = key;
        if (!key.isEmpty()) named.put(key, c);
        c.begin();
    }
    static void cancel(String key) { Call c = named.get(key); if (c != null) c.cancel(); }
    private static void fetched(Call c, Throwable e) {
        if (!c.key.isEmpty() && named.get(c.key) == c) named.remove(c.key);
        if (e != null) { VeinSystem.reply(c.request, outcome(e), words(e)); return; }
        VeinSystem.reply(c.request, VeinSystem.DONE, c.answer().blob(c.body.toByteArray()).bytes());
    }

    // ---- fetching: a source that tells how it goes

    static VeinSystem.Source fetching(long ticket, VeinSystem.In a) {
        Call c = new Call(Ask.read(a), false);
        c.ticket = ticket;
        c.begin();
        return c;
    }

    // ---- For other parts

    /**
     * What `load` brings, on the thread that loaded it, so that a picture can be decoded there: the outcome of
     * system/reply.blood (0 when a server answered, whatever its status), the status, the address after redirects, the
     * head's lines, the body (null when none came) and what went wrong in words.
     */
    public interface Loaded { void loaded(int outcome, int status, String url, String head, byte[] body, String words); }

    /** Loads `url` away from the main thread, with these headers (name, value, name, value…), and tells `then` once. */
    public static void load(String url, String[] headers, int patienceMs, Loaded then) { load(url, headers, patienceMs, false, then); }
    /** The same; with `own` the headers go to this server alone, and nothing it answers is kept on the disk. */
    static void load(String url, String[] headers, int patienceMs, boolean own, Loaded then) {
        Ask q = new Ask();
        q.url = url;
        q.own = own;
        if (patienceMs > 0) q.patience = patienceMs;
        int n = headers == null ? 0 : headers.length / 2;
        q.headers = new String[n][];
        for (int i = 0; i < n; i++) q.headers[i] = new String[] { headers[2 * i], headers[2 * i + 1] };
        Call c = new Call(q, true);
        c.loaded = then;
        c.begin();
    }
    /**
     * host/android/system/web.blood: `load` answered on the main thread through the ticket, with the body as the object
     * and the bytes: outcome, status, address, head and words.
     */
    static void load(int ticket, String url, String[] headers) {
        load(url, headers, 0, (outcome, status, u, head, body, words) -> {
            byte[] b = new VeinSystem.Out().u32(outcome).u32(status).str(u).str(head).str(words).bytes();
            VeinSystem.main.post(() -> VeinSystem.hand(ticket, b, body));
        });
    }

    // ---- events: a server's event stream

    static final class Stream implements Runnable, VeinSystem.Source {
        final long ticket;
        final String address;
        final String[][] headers;
        volatile boolean over;
        private volatile HttpURLConnection conn;
        private int retry = 3000;
        private String last = "";
        // The line being read and the event it belongs to.
        private final ByteArrayOutputStream line = new ByteArrayOutputStream(), data = new ByteArrayOutputStream();
        private String name = "";
        private boolean cr, begun;

        Stream(long ticket, String address, String[][] headers) { this.ticket = ticket; this.address = address; this.headers = headers; }

        @Override public void stop() {
            over = true;
            HttpURLConnection c = conn;
            if (c != null) VeinSystem.net.execute(c::disconnect);
        }

        @Override public void run() {
            URL u;
            try { u = web(address); } catch (Wrong e) { lost(VeinSystem.FAILED, VeinSystem.why(e), false); return; }
            while (!over) {
                boolean again = true;
                try {
                    HttpURLConnection c = (HttpURLConnection) u.openConnection();
                    conn = c;
                    c.setConnectTimeout(60000);
                    c.setReadTimeout(86400000); // a quiet stream is not a dead one
                    c.setUseCaches(false);
                    for (String[] h : headers) c.addRequestProperty(h[0], h[1]);
                    c.setRequestProperty("Accept", "text/event-stream");
                    c.setRequestProperty("Cache-Control", "no-cache");
                    if (!last.isEmpty()) c.setRequestProperty("Last-Event-ID", last);
                    int s = c.getResponseCode();
                    String type = c.getContentType() == null ? "" : c.getContentType().toLowerCase(Locale.ROOT);
                    if (s != 200 || !type.startsWith("text/event-stream")) { again = false; throw new Wrong("no event stream, but status " + s); }
                    line.reset(); data.reset(); name = ""; cr = false; begun = false;
                    VeinSystem.emit(ticket, ON_STREAM, 0, null);
                    byte[] buf = new byte[16384];
                    try (InputStream in = c.getInputStream()) {
                        for (int n; (n = in.read(buf)) > 0 && !over; ) read(buf, n);
                    }
                    if (over) return;
                    lost(VeinSystem.FAILED, "the server ended the stream", true);
                } catch (Throwable e) {
                    if (over) return;
                    lost(e instanceof Wrong ? VeinSystem.FAILED : outcome(e), words(e), again);
                    if (!again) return;
                } finally {
                    HttpURLConnection c = conn;
                    if (c != null) c.disconnect();
                }
                try { Thread.sleep(retry); } catch (InterruptedException e) { return; }
            }
        }
        private void lost(int why, String words, boolean again) {
            if (over) return;
            if (!again) over = true;
            VeinSystem.emit(ticket, ON_STREAM_LOST, 0, new VeinSystem.Out().u32(why).u32(again ? retry : 0).str(words).bytes());
        }
        private void read(byte[] b, int n) {
            int from = 0;
            for (int i = 0; i < n; i++) {
                if (b[i] != '\n' && b[i] != '\r') continue;
                line.write(b, from, i - from);
                from = i + 1;
                boolean half = b[i] == '\n' && cr && line.size() == 0; // the second half of "\r\n"
                cr = b[i] == '\r';
                if (!half) readLine();
            }
            line.write(b, from, n - from);
        }
        private void readLine() {
            byte[] l = line.toByteArray();
            line.reset();
            int at0 = 0;
            if (!begun && l.length >= 3 && (l[0] & 0xff) == 0xef && (l[1] & 0xff) == 0xbb && (l[2] & 0xff) == 0xbf) at0 = 3;
            begun = true;
            if (l.length - at0 == 0) { event(); return; }
            int n = at0;
            while (n < l.length && l[n] != ':') n++;
            int at = n < l.length ? n + 1 : n;
            if (at < l.length && l[at] == ' ') at++;
            String field = new String(l, at0, n - at0, StandardCharsets.UTF_8);
            if (field.equals("data")) { data.write(l, at, l.length - at); data.write('\n'); return; }
            String value = new String(l, at, l.length - at, StandardCharsets.UTF_8);
            if (field.equals("event")) name = value;
            else if (field.equals("id")) last = value;
            else if (field.equals("retry")) { try { int ms = Integer.parseInt(value.trim()); if (ms > 0) retry = ms; } catch (NumberFormatException e) { /* not a number */ } }
        }
        /** An empty line ends an event. */
        private void event() {
            byte[] d = data.toByteArray();
            data.reset();
            String was = name;
            name = "";
            if (d.length == 0) return;
            byte[] cut = new byte[d.length - 1]; // the last line's end
            System.arraycopy(d, 0, cut, 0, cut.length);
            VeinSystem.emit(ticket, ON_EVENT, 0, new VeinSystem.Out().str(was.isEmpty() ? "message" : was).str(last).blob(cut).bytes());
        }
    }

    /** The source `events`: the address, headers and `again`. */
    static VeinSystem.Source events(long ticket, VeinSystem.In a) {
        String address = a.str();
        Stream s = new Stream(ticket, address, a.pairs());
        VeinSystem.net.execute(s);
        return s;
    }
}
