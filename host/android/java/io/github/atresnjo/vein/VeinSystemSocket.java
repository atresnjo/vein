package io.github.atresnjo.vein;

import android.util.Base64;
import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.ConnectException;
import java.net.InetSocketAddress;
import java.net.NoRouteToHostException;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.net.URI;
import java.net.UnknownHostException;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.ArrayDeque;
import java.util.HashMap;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

/**
 * Connections that stay open while a view describes them: WebSockets of system/socket.blood, which Android has no class
 * for without a library, written here on the system's sockets and TLS (RFC 6455), and plain TCP of system/tcp.blood.
 * Each reads on a thread of its own and writes on another, in order.
 */
final class VeinSystemSocket {
    private VeinSystemSocket() {}

    static final int ON_OPEN = 3210, ON_WORDS = 3211, ON_BYTES = 3212, ON_CLOSED = 3213, ON_BROKEN = 3214;
    private static final int MOST = 8 << 20; // the longest message
    private static final String GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

    private static ExecutorService writer(String name) {
        return Executors.newSingleThreadExecutor(r -> { Thread t = new Thread(r, name); t.setDaemon(true); return t; });
    }

    /** Opens a socket to the host, with TLS when it asks for it, and checks that the certificate is the host's. */
    static Socket connect(String host, int port, boolean tls, int patience) throws IOException {
        Socket s = new Socket();
        s.connect(new InetSocketAddress(host, port), patience);
        if (!tls) return s;
        SSLSocket t = (SSLSocket) ((SSLSocketFactory) SSLSocketFactory.getDefault()).createSocket(s, host, port, true);
        t.startHandshake();
        if (!HttpsURLConnection.getDefaultHostnameVerifier().verify(host, t.getSession())) { t.close(); throw new IOException("the certificate is not " + host + "'s"); }
        return t;
    }
    static int outcome(Throwable e) {
        if (e instanceof SocketTimeoutException) return VeinSystem.TIMED_OUT;
        if (e instanceof SecurityException) return VeinSystem.DENIED;
        if (e instanceof UnknownHostException || e instanceof NoRouteToHostException) return VeinSystemWeb.offline() ? VeinSystem.OFFLINE : VeinSystem.FAILED;
        if (e instanceof ConnectException) return VeinSystemWeb.offline() ? VeinSystem.OFFLINE : VeinSystem.FAILED;
        return VeinSystem.FAILED;
    }

    // ---- WebSocket

    private static final HashMap<String, Ws> sockets = new HashMap<>();

    static final class Ws implements Runnable, VeinSystem.Source {
        final long ticket;
        final String key, address;
        final String[][] headers;
        final int every, answer;
        private volatile Socket socket;
        private volatile OutputStream out;
        private final ExecutorService writes = writer("vein.socket.write");
        private final ArrayDeque<Object[]> waiting = new ArrayDeque<>(); // what was sent before it opened
        private final SecureRandom random = new SecureRandom();
        /** Main thread: open, over, and how much was heard, for the pings. */
        private boolean open, over;
        private long heard;
        private volatile boolean closing;

        Ws(long ticket, String key, String address, String[][] headers, int every, int answer) {
            this.ticket = ticket; this.key = key; this.address = address; this.headers = headers; this.every = every; this.answer = answer == 0 ? 10000 : answer;
        }

        void begin() {
            VeinSystem.net.execute(this);
            VeinSystem.main.postDelayed(() -> { if (!open && !over) lost(VeinSystem.TIMED_OUT, "the server did not answer"); }, 30000);
        }

        @Override public void run() {
            try {
                URI u = new URI(address);
                String scheme = u.getScheme() == null ? "" : u.getScheme().toLowerCase(Locale.ROOT);
                boolean tls = scheme.equals("wss");
                if (!(tls || scheme.equals("ws")) || u.getHost() == null) throw new VeinSystemWeb.Wrong("not a socket's address: " + address);
                int port = u.getPort() > 0 ? u.getPort() : tls ? 443 : 80;
                Socket s = connect(u.getHost(), port, tls, 30000);
                socket = s;
                if (over) { s.close(); return; }
                OutputStream o = s.getOutputStream();
                InputStream in = new BufferedInputStream(s.getInputStream());
                byte[] nonce = new byte[16];
                random.nextBytes(nonce);
                String sent = Base64.encodeToString(nonce, Base64.NO_WRAP);
                String path = (u.getRawPath() == null || u.getRawPath().isEmpty() ? "/" : u.getRawPath()) + (u.getRawQuery() == null ? "" : "?" + u.getRawQuery());
                StringBuilder q = new StringBuilder("GET ").append(path).append(" HTTP/1.1\r\nHost: ").append(u.getHost());
                if (u.getPort() > 0) q.append(':').append(u.getPort());
                q.append("\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ").append(sent).append("\r\nSec-WebSocket-Version: 13\r\n");
                for (String[] h : headers) q.append(h[0]).append(": ").append(h[1]).append("\r\n");
                q.append("\r\n");
                o.write(q.toString().getBytes(StandardCharsets.UTF_8));
                o.flush();
                String status = line(in);
                String accept = null;
                for (String h; !(h = line(in)).isEmpty(); ) {
                    int colon = h.indexOf(':');
                    if (colon > 0 && h.substring(0, colon).trim().equalsIgnoreCase("Sec-WebSocket-Accept")) accept = h.substring(colon + 1).trim();
                }
                String[] parts = status.split(" ");
                if (parts.length < 2 || !parts[1].equals("101")) throw new IOException("the server did not take the socket: " + status);
                byte[] want = MessageDigest.getInstance("SHA-1").digest((sent + GUID).getBytes(StandardCharsets.US_ASCII));
                if (accept == null || !accept.equals(Base64.encodeToString(want, Base64.NO_WRAP))) throw new IOException("the server answered for another socket");
                out = o;
                s.setSoTimeout(0);
                VeinSystem.main.post(this::opened);
                read(in);
            } catch (Throwable e) {
                if (closing) return;
                VeinSystem.main.post(() -> lost(e instanceof VeinSystemWeb.Wrong ? VeinSystem.FAILED : outcome(e), VeinSystem.why(e)));
            }
        }
        private static String line(InputStream in) throws IOException {
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            for (int c; (c = in.read()) != '\n'; ) { if (c < 0) throw new EOFException("the server closed the connection"); if (c != '\r') b.write(c); if (b.size() > 16384) throw new IOException("a header too long"); }
            return b.toString("UTF-8");
        }
        private static void full(InputStream in, byte[] b) throws IOException {
            for (int at = 0; at < b.length; ) { int n = in.read(b, at, b.length - at); if (n < 0) throw new EOFException("the connection ended"); at += n; }
        }

        /** Frames until it closes: a message may come in parts; pings are answered, pongs counted. */
        private void read(InputStream in) throws IOException {
            ByteArrayOutputStream message = new ByteArrayOutputStream();
            int kind = 0;
            byte[] head = new byte[2];
            while (true) {
                full(in, head);
                boolean fin = (head[0] & 0x80) != 0;
                int op = head[0] & 0x0f;
                long n = head[1] & 0x7f;
                if (n == 126) { byte[] l = new byte[2]; full(in, l); n = ((l[0] & 0xff) << 8) | (l[1] & 0xff); }
                else if (n == 127) { byte[] l = new byte[8]; full(in, l); n = 0; for (byte x : l) n = (n << 8) | (x & 0xff); }
                byte[] mask = null;
                if ((head[1] & 0x80) != 0) { mask = new byte[4]; full(in, mask); }
                if (n < 0 || n > MOST || message.size() + n > MOST) throw new IOException("a message longer than 8 MB");
                byte[] data = new byte[(int) n];
                full(in, data);
                if (mask != null) for (int i = 0; i < data.length; i++) data[i] ^= mask[i & 3];
                switch (op) {
                    case 0x0: case 0x1: case 0x2: {
                        if (op != 0) { kind = op; message.reset(); }
                        message.write(data, 0, data.length);
                        if (!fin) break;
                        byte[] whole = message.toByteArray();
                        message.reset();
                        int code = kind == 1 ? ON_WORDS : ON_BYTES;
                        VeinSystem.main.post(() -> { if (!over) { heard++; VeinSystem.emit(ticket, code, 0, whole); } });
                        break;
                    }
                    case 0x8: {
                        int code = data.length >= 2 ? ((data[0] & 0xff) << 8) | (data[1] & 0xff) : 1005;
                        byte[] reason = data.length > 2 ? java.util.Arrays.copyOfRange(data, 2, data.length) : new byte[0];
                        if (!closing) frame(0x8, data.length >= 2 ? java.util.Arrays.copyOf(data, 2) : new byte[0]);
                        VeinSystem.main.post(() -> closed(code, reason));
                        return;
                    }
                    case 0x9: frame(0xA, data); break;
                    case 0xA: VeinSystem.main.post(() -> heard++); break;
                    default: throw new IOException("a frame of an unknown kind");
                }
            }
        }
        /** Sends one frame, masked as a client's must be. On the writer's thread. */
        private void frame(int op, byte[] data) {
            if (writes.isShutdown()) return;
            try { writes.execute(() -> write(op, data)); } catch (java.util.concurrent.RejectedExecutionException e) { /* it ended */ }
        }
        private void write(int op, byte[] data) {
            OutputStream o = out;
            if (o == null) return;
            try {
                ByteArrayOutputStream f = new ByteArrayOutputStream(data.length + 14);
                f.write(0x80 | op);
                if (data.length < 126) f.write(0x80 | data.length);
                else if (data.length < 65536) { f.write(0x80 | 126); f.write(data.length >>> 8); f.write(data.length); }
                else { f.write(0x80 | 127); for (int i = 7; i >= 0; i--) f.write(i >= 4 ? 0 : data.length >>> (8 * i)); }
                byte[] mask = new byte[4];
                random.nextBytes(mask);
                f.write(mask);
                for (int i = 0; i < data.length; i++) f.write(data[i] ^ mask[i & 3]);
                o.write(f.toByteArray());
                o.flush();
            } catch (IOException e) {
                if (!closing) VeinSystem.main.post(() -> lost(outcome(e), VeinSystem.why(e)));
            }
        }

        // ---- On the main thread

        private void opened() {
            if (over) return;
            open = true;
            VeinSystem.emit(ticket, ON_OPEN, 0, null);
            while (!waiting.isEmpty()) { Object[] w = waiting.poll(); frame((Integer) w[0], (byte[]) w[1]); }
            pingLater();
        }
        void send(boolean binary, byte[] data) {
            if (over) return;
            if (!open) { waiting.add(new Object[] { binary ? 0x2 : 0x1, data }); return; }
            frame(binary ? 0x2 : 0x1, data);
        }
        void close(int code, String reason) {
            if (over) return;
            byte[] r = VeinSystem.utf8(reason);
            byte[] b = new byte[2 + Math.min(r.length, 123)];
            b[0] = (byte) (code >>> 8); b[1] = (byte) code;
            System.arraycopy(r, 0, b, 2, b.length - 2);
            closing = true;
            frame(0x8, b);
            // The other side answers with its own close; one that does not is closed after a while.
            VeinSystem.main.postDelayed(() -> { if (!over) closed(code, r); }, 5000);
        }
        private void pingLater() { if (every > 0 && !over) VeinSystem.main.postDelayed(this::ping, every); }
        private void ping() {
            if (over) return;
            long before = heard;
            long due = android.os.SystemClock.elapsedRealtime() + answer;
            frame(0x9, new byte[0]);
            VeinSystem.main.postDelayed(() -> {
                if (over) return;
                if (heard != before) { pingLater(); return; }
                // The device slept meanwhile: the answer may wait to be read.
                if (android.os.SystemClock.elapsedRealtime() > due + 1000) { ping(); return; }
                lost(VeinSystem.TIMED_OUT, "the other side does not answer");
            }, answer);
        }
        private void end() {
            over = true;
            closing = true;
            if (sockets.get(key) == this) sockets.remove(key);
            Socket s = socket;
            writes.execute(() -> { try { if (s != null) s.close(); } catch (IOException e) { /* gone */ } });
            writes.shutdown();
        }
        private void closed(int code, byte[] reason) {
            if (over) return;
            end();
            VeinSystem.emit(ticket, ON_CLOSED, 0, new VeinSystem.Out().u32(code).blob(reason).bytes());
        }
        private void lost(int why, String words) {
            if (over) return;
            end();
            VeinSystem.emit(ticket, ON_BROKEN, 0, VeinSystem.lost(why, words.isEmpty() ? "the connection ended" : words));
        }
        @Override public void stop() {
            if (over) return;
            if (open) { closing = true; frame(0x8, new byte[] { 0x03, (byte) 0xe8 }); }
            over = true;
            end();
        }
    }

    /** The source `socket`: key, address, headers, `again`, and the pings of `socket_with`. */
    static VeinSystem.Source socket(long ticket, VeinSystem.In a) {
        String key = a.str(), address = a.str();
        String[][] headers = a.pairs();
        a.u32();
        int every = a.u32(), answer = a.u32();
        Ws s = new Ws(ticket, key, address, headers, every, answer);
        sockets.put(key, s);
        s.begin();
        return s;
    }
    static void send(VeinSystem.In a) {
        Ws s = sockets.get(a.str());
        boolean binary = a.bool();
        byte[] data = a.blob();
        if (s != null) s.send(binary, data);
    }
    static void close(VeinSystem.In a) {
        Ws s = sockets.get(a.str());
        int code = a.u32();
        String reason = a.str();
        if (s != null) s.close(code, reason);
    }

    // ---- TCP

    static final int ON_TCP_OPEN = 6900, ON_DATA = 6901, ON_END = 6902, ON_TCP_CLOSED = 6903, ON_TCP_LOST = 6904;
    private static final int ONCE = 1 << 20, WAIT = 4 << 20, CONNECTIONS = 32, PATIENCE = 30000;
    private static final HashMap<String, Tcp> named = new HashMap<>();
    private static int connections;

    static final class Tcp implements Runnable, VeinSystem.Source {
        final long ticket;
        final String key, host;
        final int port;
        private volatile Socket socket;
        private final ExecutorService writes = writer("vein.tcp.write");
        private final java.util.ArrayList<Object[]> early = new java.util.ArrayList<>(); // what was sent before it opened
        // Main thread.
        private boolean open, over, heardEnd, saidEnd, finished, counted;
        private long waiting;
        // The reader waits for the app, under `turn`: until what it read was told, and while it is held.
        private final Object turn = new Object();
        private boolean told = true, held;

        Tcp(long ticket, String key, String host, int port) { this.ticket = ticket; this.key = key; this.host = host; this.port = port; }

        void begin() {
            String name = host.startsWith("[") && host.endsWith("]") ? host.substring(1, host.length() - 1) : host;
            connections++;
            counted = true;
            if (name.isEmpty() || port <= 0 || port > 65535) { lost(VeinSystem.FAILED, "not an address: " + name + ":" + port); return; }
            if (connections > CONNECTIONS) { lost(VeinSystem.FAILED, CONNECTIONS + " connections are open already"); return; }
            VeinSystem.net.execute(this);
        }
        @Override public void run() {
            String name = host.startsWith("[") && host.endsWith("]") ? host.substring(1, host.length() - 1) : host;
            try {
                Socket s = connect(name, port, false, PATIENCE);
                socket = s;
                s.setTcpNoDelay(true);
                VeinSystem.main.post(this::opened);
                InputStream in = s.getInputStream();
                byte[] buf = new byte[ONCE];
                while (true) {
                    synchronized (turn) { while ((!told || held) && !s.isClosed()) turn.wait(); }
                    int n = in.read(buf);
                    if (n < 0) { VeinSystem.main.post(this::ended); return; }
                    byte[] data = java.util.Arrays.copyOf(buf, n);
                    synchronized (turn) { told = false; }
                    VeinSystem.main.post(() -> data(data));
                }
            } catch (Throwable e) {
                VeinSystem.main.post(() -> lost(e instanceof UnknownHostException ? VeinSystem.FAILED : outcome(e),
                    e instanceof UnknownHostException ? "the name was not found: " + name : VeinSystem.why(e)));
            }
        }
        private void go() { synchronized (turn) { told = true; turn.notifyAll(); } }

        // ---- On the main thread

        private void opened() {
            if (over) return;
            open = true;
            VeinSystem.emit(ticket, ON_TCP_OPEN, 0, null);
            for (Object[] e : early) write((Integer) e[0], (byte[]) e[1]);
            early.clear();
            if (saidEnd) shut();
        }
        private void data(byte[] d) {
            if (over) return;
            // The next bytes are read once the app has heard these.
            VeinSystem.emit(ticket, ON_DATA, 0, d);
            go();
        }
        private void ended() {
            if (over) return;
            heardEnd = true;
            VeinSystem.emit(ticket, ON_END, 0, null);
            done();
        }
        void hold(boolean on) { synchronized (turn) { held = on; turn.notifyAll(); } }
        void send(int request, byte[] d) {
            String no = over ? "the connection is closed" : saidEnd ? "nothing can be sent after the end" : d.length > ONCE ? "more than 1 MB at once" : waiting + d.length > WAIT ? "more than 4 MB wait to be sent" : "";
            if (!no.isEmpty()) { VeinSystem.reply(request, VeinSystem.FAILED, no); return; }
            if (d.length == 0) { VeinSystem.done(request); return; }
            waiting += d.length;
            if (!open) { early.add(new Object[] { request, d }); return; }
            write(request, d);
        }
        private void write(int request, byte[] d) {
            if (writes.isShutdown()) { waiting -= d.length; VeinSystem.reply(request, VeinSystem.CANCELLED, "the connection is closed"); return; }
            writes.execute(() -> {
                Socket s = socket;
                try {
                    if (s == null) throw new IOException("the connection is closed");
                    OutputStream o = s.getOutputStream();
                    o.write(d);
                    o.flush();
                    VeinSystem.main.post(() -> { waiting -= d.length; VeinSystem.done(request); });
                } catch (IOException e) {
                    VeinSystem.main.post(() -> {
                        waiting -= d.length;
                        VeinSystem.reply(request, over ? VeinSystem.CANCELLED : outcome(e), VeinSystem.why(e));
                        if (!over) lost(outcome(e), VeinSystem.why(e));
                    });
                }
            });
        }
        void finish() {
            if (over || saidEnd) return;
            saidEnd = true;
            if (open) shut();
        }
        /** Says that nothing more comes, after what waits to be written. */
        private void shut() {
            if (writes.isShutdown()) return;
            writes.execute(() -> {
                try { Socket s = socket; if (s != null) s.shutdownOutput(); VeinSystem.main.post(() -> { if (!over) { finished = true; done(); } }); }
                catch (IOException e) { VeinSystem.main.post(() -> lost(outcome(e), VeinSystem.why(e))); }
            });
        }
        /** Closes once both sides said all they had. */
        private void done() { if (heardEnd && finished) close(); }
        void close() {
            if (over) return;
            end();
            VeinSystem.emit(ticket, ON_TCP_CLOSED, 0, null);
        }
        private void lost(int why, String words) {
            if (over) return;
            end();
            VeinSystem.emit(ticket, ON_TCP_LOST, 0, VeinSystem.lost(why, words));
        }
        private void end() {
            over = true;
            if (counted) { connections--; counted = false; }
            if (named.get(key) == this) named.remove(key);
            Socket s = socket;
            synchronized (turn) { held = false; told = true; turn.notifyAll(); }
            VeinSystem.net.execute(() -> { try { if (s != null) s.close(); } catch (IOException e) { /* gone */ } });
            writes.shutdown();
        }
        @Override public void stop() { if (!over) end(); }
    }

    /** The source `tcp`: key, host, port and `again`. */
    static VeinSystem.Source tcp(long ticket, VeinSystem.In a) {
        String key = a.str(), host = a.str();
        int port = a.u32();
        Tcp t = new Tcp(ticket, key, host, port);
        named.put(key, t);
        t.begin();
        return t;
    }
    static void tcpSend(int request, VeinSystem.In a) {
        Tcp t = named.get(a.str());
        byte[] d = a.blob();
        if (t == null) { VeinSystem.reply(request, VeinSystem.FAILED, "there is no such connection"); return; }
        t.send(request, d);
    }
    static void tcpEnd(VeinSystem.In a) { Tcp t = named.get(a.str()); if (t != null) t.finish(); }
    static void tcpHold(VeinSystem.In a) { Tcp t = named.get(a.str()); boolean on = a.bool(); if (t != null) t.hold(on); }
    static void tcpClose(VeinSystem.In a) { Tcp t = named.get(a.str()); if (t != null) t.close(); }
}
