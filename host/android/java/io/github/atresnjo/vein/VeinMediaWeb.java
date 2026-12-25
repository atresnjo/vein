package io.github.atresnjo.vein;

import android.annotation.SuppressLint;
import android.app.Dialog;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import android.view.MotionEvent;
import android.view.View;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.RenderProcessGoneDetail;
import android.webkit.URLUtil;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Locale;
import java.util.UUID;
import org.json.JSONArray;
import org.json.JSONObject;

/**
 * native/media.blood's `web`: Android's WebView. The page reaches the app through `window.vein.postMessage(text)`,
 * a Java object the WebView puts into every page before its own scripts run. Files a page brings are written by this
 * view itself, with the page's cookies, since Android's DownloadManager writes only where every app may read.
 */
final class VeinMediaWeb extends VeinMedia.Box implements VeinLife.Life {
    static final int W_SCRIPTS = 1, W_SCROLL = 2, W_ZOOM = 4, W_SWIPES = 8, W_INCOGNITO = 16, W_DECIDE = 32, W_SAVE = 64, W_ASK = 128;
    static final int DOWN_OFFERED = 0, DOWN_STARTED = 1, DOWN_FINISHED = 2, DOWN_FAILED = 3, DOWN_CANCELLED = 4, DOWN_LATE = 5, DOWN_OFF = 6;

    private WebView web;
    private String url = "", html = "", agent = "", before = "", after = "";
    private int flags;
    private boolean made, crashed;
    /** The navigation that waits for `web_allow`. */
    private String asking;
    private byte[] lastState;
    private int progress;
    private Dialog full;
    private final HashMap<String, Download> downloads = new HashMap<>();

    VeinMediaWeb(Context c, int slot) { super(c, slot); VeinLife.on(this); }

    /**
     * In the background the page rests: its pictures, sound and video by `onPause`, its timers by `pauseTimers`, which is
     * for all WebViews of the app at once, so a new one says what holds now.
     */
    @Override public void life(boolean front) {
        if (web == null) return;
        if (front) { web.onResume(); web.resumeTimers(); } else { web.onPause(); web.pauseTimers(); }
    }

    /** A WebView that keeps its place when scrolling is off: the page asks it to move, and it stays at the top left. */
    private final class Page extends WebView {
        Page(Context c) { super(c); }
        /** A page that scrolls by itself keeps the finger from a scroll view around it, as on iOS. */
        @Override public boolean onTouchEvent(MotionEvent e) {
            boolean moves = (flags & W_SCROLL) != 0 && (canScrollVertically(1) || canScrollVertically(-1) || canScrollHorizontally(1) || canScrollHorizontally(-1));
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN && moves && getParent() != null) getParent().requestDisallowInterceptTouchEvent(true);
            return super.onTouchEvent(e);
        }
        @Override protected void onScrollChanged(int l, int t, int ol, int ot) {
            if ((flags & W_SCROLL) == 0 && (l != 0 || t != 0)) { scrollTo(0, 0); return; }
            super.onScrollChanged(l, t, ol, ot);
        }
    }

    /** What the page calls as `window.vein`. Its methods run on a thread of the WebView's. */
    private final class Bridge {
        @JavascriptInterface public void postMessage(String text) { say(VeinMedia.ON_WEB_MESSAGE, 0, text == null ? "" : text); }
        @JavascriptInterface @Override public String toString() { return "[object Vein]"; }
    }

    // ---- Made with the first arguments

    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    private void make() {
        web = new Page(getContext());
        WebSettings s = web.getSettings();
        s.setDomStorageEnabled(true);
        s.setDatabaseEnabled(true);
        s.setMediaPlaybackRequiresUserGesture(true);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        s.setLoadWithOverviewMode(true);
        s.setUseWideViewPort(true);
        if ((flags & W_INCOGNITO) != 0) {
            // Android's WebView has one store of cookies and storage per app: apart from the others, this one keeps no
            // cache and no third party's cookies, and empties its cache when it goes.
            s.setCacheMode(WebSettings.LOAD_NO_CACHE);
            CookieManager.getInstance().setAcceptThirdPartyCookies(web, false);
        } else CookieManager.getInstance().setAcceptThirdPartyCookies(web, true);
        web.addJavascriptInterface(new Bridge(), "vein");
        web.setWebViewClient(new Client());
        web.setWebChromeClient(new Chrome());
        web.setDownloadListener((u, ua, disposition, mime, length) -> offered(u, ua, disposition, mime, length));
        addView(web);
        made = true;
        crashed = false;
        life(VeinLife.front);
    }

    @Override public void set(VeinMedia.Args a) {
        String key = a.str(), u = a.str(), h = a.str();
        int f = a.u32();
        String ag = a.str(), b = a.str(), af = a.str();
        VeinMedia.keep(key, this);
        int had = flags;
        flags = f;
        if (!made) make();
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled((f & W_SCRIPTS) != 0);
        s.setSupportZoom((f & W_ZOOM) != 0);
        s.setBuiltInZoomControls((f & W_ZOOM) != 0);
        s.setDisplayZoomControls(false);
        web.setVerticalScrollBarEnabled((f & W_SCROLL) != 0);
        web.setHorizontalScrollBarEnabled((f & W_SCROLL) != 0);
        if ((f & W_SCROLL) == 0) web.scrollTo(0, 0);
        if (!ag.equals(agent)) { agent = ag; s.setUserAgentString(ag.isEmpty() ? null : ag); }
        before = b;
        after = af;
        if ((had & (W_SAVE | W_ASK)) != 0 && (f & (W_SAVE | W_ASK)) == 0) for (Download d : new ArrayList<>(downloads.values())) d.cancel(DOWN_OFF);
        if (!u.equals(url) || !h.equals(html)) { url = u; html = h; load(); }
    }

    /** The app's page: its HTML with its address as the base, a file, or an address. */
    private void load() {
        String at = VeinMedia.url(url);
        boolean file = at != null && at.startsWith("file:") && !at.startsWith("file:///android_asset/");
        web.getSettings().setAllowFileAccess(file);
        if (!html.isEmpty()) web.loadDataWithBaseURL(at, html, "text/html", "utf-8", null);
        else if (at != null) web.loadUrl(at);
    }

    // ---- What the page does

    private final class Client extends WebViewClient {
        @Override public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) {
            if ((flags & W_DECIDE) == 0 || over) return false;
            // A frame inside the page cannot wait for an answer on Android: only the page itself is asked about.
            if (!r.isForMainFrame()) return false;
            asking = r.getUrl().toString();
            say(VeinMedia.ON_WEB_ASK, 1 | (r.hasGesture() ? 2 : 0), asking);
            return true;
        }
        @Override public void onPageStarted(WebView v, String u, Bitmap icon) {
            say(VeinMedia.ON_WEB_START, 0, u);
            if (!before.isEmpty() && (flags & W_SCRIPTS) != 0) v.evaluateJavascript(before, null);
            state();
        }
        @Override public void onPageFinished(WebView v, String u) {
            if (!after.isEmpty() && (flags & W_SCRIPTS) != 0) v.evaluateJavascript(after, null);
            say(VeinMedia.ON_WEB_LOAD, 0, u);
            state();
        }
        @Override public void doUpdateVisitedHistory(WebView v, String u, boolean reload) { state(); }
        @Override public void onReceivedError(WebView v, WebResourceRequest r, WebResourceError e) {
            if (!r.isForMainFrame() || e.getErrorCode() == ERROR_UNKNOWN && String.valueOf(e.getDescription()).contains("ABORTED")) return;
            say(VeinMedia.ON_MEDIA_FAIL, 0, String.valueOf(e.getDescription()));
        }
        @Override public boolean onRenderProcessGone(WebView v, RenderProcessGoneDetail d) {
            // The WebView cannot be used again: a new one comes with `web_reload`.
            if (v != web) return true;
            removeView(web);
            web.destroy();
            web = null;
            made = false;
            crashed = true;
            emit(VeinMedia.ON_WEB_GONE, 0, null);
            return true;
        }
    }

    private final class Chrome extends WebChromeClient {
        @Override public void onProgressChanged(WebView v, int p) { progress = p; state(); }
        @Override public void onReceivedTitle(WebView v, String title) { state(); }
        /** A page's player full screen. */
        @Override public void onShowCustomView(View view, CustomViewCallback back) {
            if (full != null) full.dismiss();
            full = VeinMedia.fullScreen(view, () -> { full = null; back.onCustomViewHidden(); });
            if (full == null) back.onCustomViewHidden();
        }
        @Override public void onHideCustomView() { if (full != null) { Dialog d = full; full = null; d.dismiss(); } }
        /** `<input type="file">`: the system's picker. */
        @Override public boolean onShowFileChooser(WebView v, ValueCallback<Uri[]> to, FileChooserParams p) {
            Intent i = p.createIntent();
            if (p.getMode() == FileChooserParams.MODE_OPEN_MULTIPLE) i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            VeinSystemAsk.start(i, (code, data, failed) -> {
                ArrayList<Uri> all = VeinMediaPhotos.chosen(code, data);
                to.onReceiveValue(all.isEmpty() ? null : all.toArray(new Uri[0]));
            });
            return true;
        }
    }

    /** The address, title, progress and history, when one of them changed. */
    private void state() {
        if (web == null || over) return;
        boolean loading = progress < 100;
        int f = (loading ? 1 : 0) | (web.canGoBack() ? 2 : 0) | (web.canGoForward() ? 4 : 0);
        String u = web.getUrl(), t = web.getTitle();
        byte[] body = new VeinMedia.Out().u32(f).str(u == null ? "" : u).str(t == null ? "" : t).done();
        byte[] key = Arrays.copyOf(body, body.length + 4);
        key[body.length] = (byte) progress;
        if (Arrays.equals(key, lastState)) return;
        lastState = key;
        emit(VeinMedia.ON_WEB_STATE, progress / 100f, body);
    }

    // ---- Commands

    @Override public void doing(int op, VeinMedia.Args a, int request) {
        if (web == null && op != 3) { VeinMedia.replyText(request, VeinMedia.NOTHING, "the page is gone: web_reload brings it back"); return; }
        switch (op) {
            case 3: if (crashed || web == null) { make(); load(); } else web.reload(); break;
            case 4: if (web.canGoBack()) web.goBack(); break;
            case 5: if (web.canGoForward()) web.goForward(); break;
            case 6: web.stopLoading(); break;
            case 7: run(a.str(), request); return;
            case 8: web.evaluateJavascript("window.dispatchEvent(new MessageEvent('message',{data:" + JSONObject.quote(a.str()) + "}))", null); break;
            case 9: {
                boolean yes = a.bool();
                String u = asking;
                asking = null;
                if (yes && u != null) web.loadUrl(u);
                break;
            }
            case 10: {
                String u = VeinMedia.url(a.str());
                HashMap<String, String> heads = new HashMap<>();
                for (String h : a.strs()) {
                    int colon = h.indexOf(':');
                    if (colon > 0) heads.put(h.substring(0, colon).trim(), h.substring(colon + 1).trim());
                }
                if (u != null) web.loadUrl(u, heads);
                break;
            }
            case 12: {
                Download d = downloads.get(a.str());
                String path = a.str();
                boolean replace = a.bool();
                if (d == null || !d.waits()) { VeinMedia.replyText(request, VeinMedia.NOTHING, "no download with this id waits"); return; }
                String why = d.save(path, replace);
                if (why != null) { d.wait60(); VeinMedia.replyText(request, VeinMedia.FAILED, why); return; }
                break;
            }
            case 13: { Download d = downloads.get(a.str()); if (d != null) d.cancel(DOWN_CANCELLED); break; }
            default: VeinMedia.reply(request, VeinMedia.UNSUPPORTED, null); return;
        }
        VeinMedia.reply(request, VeinMedia.DONE, null);
    }

    /** Runs a script in the page; its result as JSON, or what it threw with status 7. */
    private void run(String script, int request) {
        if ((flags & W_SCRIPTS) == 0) { VeinMedia.replyText(request, VeinMedia.FAILED, "scripts are off"); return; }
        String wrapped = "(function(){try{var r=(0,eval)(" + JSONObject.quote(script) + ");var j=JSON.stringify(r===undefined?null:r);"
            + "return '0'+(j===undefined?'null':j)}catch(e){return '1'+String(e)}})()";
        web.evaluateJavascript(wrapped, got -> {
            String s;
            try { s = new JSONArray("[" + got + "]").optString(0, ""); } catch (org.json.JSONException e) { s = ""; }
            if (s.isEmpty()) VeinMedia.replyText(request, VeinMedia.FAILED, "the result cannot be written as JSON");
            else if (s.charAt(0) == '1') VeinMedia.replyText(request, VeinMedia.FAILED, s.substring(1));
            else VeinMedia.reply(request, VeinMedia.DONE, VeinMedia.utf8(s.substring(1)));
        });
    }

    @Override public void gone() {
        asking = null;
        for (Download d : new ArrayList<>(downloads.values())) { d.quiet = true; d.cancel(DOWN_OFF); }
        if (full != null) full.dismiss();
        if (web == null) return;
        web.stopLoading();
        if ((flags & W_INCOGNITO) != 0) { web.clearCache(true); web.clearHistory(); web.clearFormData(); }
        web.setWebViewClient(new WebViewClient());
        web.setWebChromeClient(null);
        web.setDownloadListener(null);
        web.removeJavascriptInterface("vein");
        removeView(web);
        web.destroy();
        web = null;
    }

    // ---- Downloads

    /** A file the page brings. */
    private void offered(String u, String ua, String disposition, String mime, long length) {
        if ((flags & (W_SAVE | W_ASK)) == 0 || over) return;
        Download d = new Download();
        d.id = UUID.randomUUID().toString().toLowerCase(Locale.ROOT);
        d.url = u;
        d.agent = ua;
        d.name = fileName(URLUtil.guessFileName(u, disposition, mime));
        d.mime = mime == null ? "" : mime;
        d.bytes = Math.max(0, length);
        d.ask = (flags & W_ASK) != 0;
        downloads.put(d.id, d);
        if (d.ask) { d.wait60(); d.tell(DOWN_OFFERED, null); return; }
        String why = d.save("downloads/" + d.id + "/" + d.name, false);
        if (why != null) d.end(DOWN_FAILED, why);
    }

    /** The last part of a name a server gave, without what could lead elsewhere, hide it or turn its letters around. */
    static String fileName(String name) {
        String s = name == null ? "" : name;
        int cut = Math.max(s.lastIndexOf('/'), s.lastIndexOf('\\'));
        if (cut >= 0) s = s.substring(cut + 1);
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < s.length(); ) {
            int c = s.codePointAt(i);
            i += Character.charCount(c);
            int type = Character.getType(c);
            if (c == ':' || type == Character.CONTROL || type == Character.FORMAT) continue;
            b.appendCodePoint(c);
        }
        s = b.toString().trim();
        while (s.startsWith(".")) s = s.substring(1);
        if (utf8(s) > 200) {
            int dot = s.lastIndexOf('.');
            String end = dot > 0 && utf8(s.substring(dot)) < 100 ? s.substring(dot) : "";
            s = s.substring(0, s.length() - end.length());
            while (!s.isEmpty() && utf8(s) + utf8(end) > 200) s = s.substring(0, s.offsetByCodePoints(s.length(), -1));
            s += end;
        }
        return s.isEmpty() ? "download" : s;
    }
    private static int utf8(String s) { return VeinMedia.utf8(s).length; }

    /** One file on its way: written beside where it goes, and put there when it is whole. */
    private final class Download {
        String id, url, agent, name, mime, path = "";
        long bytes;
        boolean ask, quiet, started, ended;
        int asked;
        File to, part;
        boolean replace;
        volatile boolean stopped;
        volatile HttpURLConnection connection;

        boolean waits() { return !started && !ended; }

        void tell(int what, String words) {
            if (quiet) return;
            byte[] body = new VeinMedia.Out().str(id).str(url).str(name).str(path).str(mime).u64(bytes).str(words == null ? "" : words).done();
            emit(VeinMedia.ON_WEB_DOWNLOAD, what, body);
        }

        /** An offer nobody answers ends after a minute. */
        void wait60() {
            int n = ++asked;
            Vein.main.postDelayed(() -> { if (n == asked && waits()) cancel(DOWN_LATE); }, 60000);
        }

        /** Starts writing for `p`, or says why not; then it still waits. */
        String save(String p, boolean again) {
            File f = VeinMedia.file(p);
            if (f == null) return "outside the app's folders: " + p;
            if (f.exists() && (f.isDirectory() || !again)) return "there already: " + p;
            File dir = f.getParentFile();
            if (dir != null && !dir.isDirectory() && !dir.mkdirs()) return "the folder could not be made";
            to = f;
            part = new File(dir, "." + f.getName() + "." + id + ".part");
            path = p;
            replace = again;
            started = true;
            tell(DOWN_STARTED, null);
            VeinSystem.net.execute(this::fetch);
            return null;
        }

        /** On a thread of the network's. */
        private void fetch() {
            String why = null;
            long got = 0;
            try {
                HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
                connection = c;
                c.setUseCaches(false);
                String cookies = CookieManager.getInstance().getCookie(url);
                if (cookies != null) c.setRequestProperty("Cookie", cookies);
                if (agent != null && !agent.isEmpty()) c.setRequestProperty("User-Agent", agent);
                c.setConnectTimeout(30000);
                c.setReadTimeout(60000);
                int status = c.getResponseCode();
                if (status >= 400) throw new IOException("the server answered " + status);
                long promised = c.getHeaderField("Content-Encoding") == null ? c.getContentLengthLong() : -1;
                if (promised > 0) bytes = promised;
                try (InputStream in = c.getInputStream(); FileOutputStream out = new FileOutputStream(part)) {
                    byte[] b = new byte[65536];
                    for (int n; (n = in.read(b)) > 0; ) {
                        if (stopped) return;
                        out.write(b, 0, n);
                        got += n;
                    }
                    out.getFD().sync();
                }
                if (stopped) return;
                if (promised > 0 && got != promised) throw new IOException(got + " bytes came, not " + promised);
                if (replace) Files.move(part.toPath(), to.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
                else Files.move(part.toPath(), to.toPath());
            } catch (IOException | RuntimeException e) {
                why = e instanceof java.nio.file.FileAlreadyExistsException ? "there already: " + path : String.valueOf(e.getMessage());
            } finally {
                connection = null;
            }
            if (stopped) return;
            long size = got;
            String failed = why;
            Vein.main.post(() -> {
                if (failed == null) bytes = size;
                end(failed == null ? DOWN_FINISHED : DOWN_FAILED, failed);
            });
        }

        void cancel(int why) {
            if (ended) return;
            stopped = true;
            HttpURLConnection c = connection;
            if (c != null) VeinSystem.net.execute(c::disconnect);
            end(why, null);
        }

        void end(int how, String words) {
            if (ended) return;
            ended = true;
            if (part != null && part.exists() && !part.delete()) VeinMedia.complain("download", new IOException("cannot delete " + part));
            if (how != DOWN_FINISHED && !ask && to != null) { File dir = to.getParentFile(); if (dir != null) { String[] left = dir.list(); if (left != null && left.length == 0 && !dir.delete()) VeinMedia.complain("download", new IOException("cannot delete " + dir)); } }
            tell(how, words);
            downloads.remove(id);
        }
    }
}
