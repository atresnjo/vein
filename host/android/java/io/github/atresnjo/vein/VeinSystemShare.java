package io.github.atresnjo.vein;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.ComponentName;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.UriPermission;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Build;
import android.provider.DocumentsContract;
import android.webkit.MimeTypeMap;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.Locale;
import java.util.UUID;

/**
 * The system's dialogs of system/pick.blood, opening and saving files with the system's document picker, the share
 * sheet, and the clipboard of system/clipboard.blood. Files the user picks are `content:` addresses, which
 * system/files.blood reads and writes.
 */
final class VeinSystemShare {
    private VeinSystemShare() {}

    static Context app() { return VeinSystem.app(); }

    // ---- Types: extensions and Apple's type identifiers, as system/pick.blood takes them, and media types

    /** The media type of an extension or a type identifier; null when there is none. */
    static String mime(String type) {
        String t = type.toLowerCase(Locale.ROOT);
        if (t.startsWith(".")) t = t.substring(1);
        switch (t) {
            case "public.item": case "public.data": case "public.content": return "*/*";
            case "public.image": case "image": return "image/*";
            case "public.movie": case "public.video": case "movie": case "video": return "video/*";
            case "public.audio": case "audio": return "audio/*";
            case "public.text": case "public.plain-text": case "text": return "text/*";
            case "public.pdf": case "com.adobe.pdf": return "application/pdf";
            case "public.json": return "application/json";
            case "public.html": return "text/html";
            case "public.png": return "image/png";
            case "public.jpeg": return "image/jpeg";
            case "com.compuserve.gif": return "image/gif";
            case "public.zip-archive": return "application/zip";
            default:
        }
        if (t.contains("/")) return t;
        return MimeTypeMap.getSingleton().getMimeTypeFromExtension(t);
    }
    /** Apple's identifier of a picture's media type, as `pasted` names it. */
    static String uti(String mime) {
        if (mime == null) return "public.data";
        switch (mime) {
            case "image/png": return "public.png";
            case "image/jpeg": return "public.jpeg";
            case "image/gif": return "com.compuserve.gif";
            case "image/webp": return "org.webmproject.webp";
            case "image/heic": case "image/heif": return "public.heic";
            case "image/bmp": return "com.microsoft.bmp";
            default: return mime;
        }
    }

    /** Where a pick or a share answers from: one at a time. */
    private static int asking;

    // ---- pick

    static void pick(int request, VeinSystem.In a) {
        boolean files = a.bool(), folders = a.bool(), many = a.bool(), keep = a.bool();
        String start = a.str();
        a.str(); a.str(); // the message and the button's word: the picker has its own
        String[] types = a.list();
        Intent i;
        if (folders && !files) {
            i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        } else {
            i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE);
            LinkedHashSet<String> kinds = new LinkedHashSet<>();
            for (String t : types) { String m = mime(t); if (m != null) kinds.add(m); }
            if (kinds.isEmpty() || kinds.contains("*/*")) i.setType("*/*");
            else if (kinds.size() == 1) i.setType(kinds.iterator().next());
            else { i.setType("*/*"); i.putExtra(Intent.EXTRA_MIME_TYPES, kinds.toArray(new String[0])); }
            if (many) i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        }
        if (start.startsWith("content:")) i.putExtra(DocumentsContract.EXTRA_INITIAL_URI, Uri.parse(start));
        int flags = Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
        i.addFlags(flags | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        VeinSystemAsk.start(i, (code, data, failed) -> {
            if (failed) { VeinSystem.reply(request, VeinSystem.UNSUPPORTED, "there is no document picker"); return; }
            if (code != Activity.RESULT_OK || data == null) { VeinSystem.reply(request, VeinSystem.CANCELLED, (byte[]) null); return; }
            ArrayList<String> paths = new ArrayList<>();
            ClipData clip = data.getClipData();
            if (clip != null) for (int k = 0; k < clip.getItemCount(); k++) { Uri u = clip.getItemAt(k).getUri(); if (u != null) paths.add(u.toString()); }
            else if (data.getData() != null) paths.add(data.getData().toString());
            if (keep) for (String p : paths) hold(Uri.parse(p), data.getFlags() & flags);
            VeinSystem.reply(request, VeinSystem.DONE, new VeinSystem.Out().list(paths.toArray(new String[0])).bytes());
        });
    }
    /** Keeps the user's grant after a restart. */
    private static void hold(Uri u, int flags) {
        try { app().getContentResolver().takePersistableUriPermission(u, flags == 0 ? Intent.FLAG_GRANT_READ_URI_PERMISSION : flags); }
        catch (SecurityException e) {
            try { app().getContentResolver().takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION); } catch (SecurityException f) { /* not persistable */ }
        }
    }
    /** `pick.reopen`: what the user gave the app in an earlier run, while Android keeps the grant. */
    static void reopen(int request, String path) {
        for (UriPermission p : app().getContentResolver().getPersistedUriPermissions()) {
            if (p.getUri().toString().equals(path)) { VeinSystem.reply(request, VeinSystem.DONE, new VeinSystem.Out().list(new String[] { path }).bytes()); return; }
        }
        VeinSystem.reply(request, path.startsWith("content:") ? VeinSystem.DENIED : VeinSystem.NOTHING, "the app may not open " + path + " any more");
    }
    static void release(String path) {
        if (!path.startsWith("content:")) return;
        ContentResolver r = app().getContentResolver();
        for (UriPermission p : r.getPersistedUriPermissions()) {
            if (!p.getUri().toString().equals(path)) continue;
            int flags = (p.isReadPermission() ? Intent.FLAG_GRANT_READ_URI_PERMISSION : 0) | (p.isWritePermission() ? Intent.FLAG_GRANT_WRITE_URI_PERMISSION : 0);
            try { r.releasePersistableUriPermission(p.getUri(), flags); } catch (SecurityException e) { /* gone */ }
        }
    }

    // ---- pick.save

    static void save(int request, VeinSystem.In a) {
        String name = a.str(), start = a.str();
        a.str(); a.str();
        boolean keep = a.bool();
        String from = a.str();
        byte[] bytes = a.blob();
        if (name.isEmpty()) name = from.isEmpty() ? "Untitled" : from.substring(from.lastIndexOf('/') + 1);
        int dot = name.lastIndexOf('.');
        String type = dot < 0 ? null : mime(name.substring(dot + 1));
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
            .setType(type == null ? "application/octet-stream" : type).putExtra(Intent.EXTRA_TITLE, name);
        if (start.startsWith("content:")) i.putExtra(DocumentsContract.EXTRA_INITIAL_URI, Uri.parse(start));
        VeinSystemAsk.start(i, (code, data, failed) -> {
            if (failed) { VeinSystem.reply(request, VeinSystem.UNSUPPORTED, "there is no document picker"); return; }
            if (code != Activity.RESULT_OK || data == null || data.getData() == null) { VeinSystem.reply(request, VeinSystem.CANCELLED, (byte[]) null); return; }
            Uri u = data.getData();
            VeinSystem.disk.execute(() -> {
                try {
                    OutputStream o = app().getContentResolver().openOutputStream(u, "wt");
                    if (o == null) throw new IOException("cannot write " + u);
                    if (from.isEmpty()) { try (OutputStream s = o) { s.write(bytes); } }
                    else VeinSystemDisk.copy(VeinSystemDisk.in(from), o);
                    VeinSystem.post(() -> {
                        if (keep) hold(u, Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                        VeinSystem.reply(request, VeinSystem.DONE, new VeinSystem.Out().list(new String[] { u.toString() }).bytes());
                    });
                } catch (Throwable e) {
                    VeinSystem.reply(request, VeinSystemDisk.outcome(e), VeinSystem.why(e));
                }
            });
        });
    }

    // ---- share

    /** The share being asked, which a newer one ends as cancelled. */
    private static int sharing;
    private static String chosen;

    /** The address other apps read a path at: the app's own files through VeinSystemFiles, documents as they are. */
    static Uri address(String path) throws IOException {
        VeinSystemDisk.Place p = VeinSystemDisk.place(path);
        if (p.uri != null) return p.uri;
        File f = p.file;
        if (p.asset != null) {
            // An asset has no file: a copy in the cache.
            File dir = new File(app().getCacheDir(), "vein-share/" + UUID.randomUUID());
            if (!dir.mkdirs()) throw new IOException("cannot make " + dir);
            f = new File(dir, p.name());
            VeinSystemDisk.copy(VeinSystemDisk.in(p), new FileOutputStream(f));
        }
        if (!f.exists()) throw new java.io.FileNotFoundException("no such file: " + path);
        Uri u = VeinSystemFiles.uriFor(app(), f);
        if (u == null) throw new VeinSystemDisk.Outside(path);
        return u;
    }

    static void share(int request, VeinSystem.In a) {
        String text = a.str(), url = a.str(), title = a.str();
        a.str(); // the anchor: a phone shows the sheet at the bottom
        String[] files = a.list();
        if (sharing != 0) { VeinSystem.reply(sharing, VeinSystem.CANCELLED, (byte[]) null); sharing = 0; }
        String words = text.isEmpty() ? url : url.isEmpty() ? text : text + "\n" + url;
        ArrayList<Uri> uris = new ArrayList<>();
        try { for (String f : files) uris.add(address(f)); }
        catch (IOException e) { VeinSystem.reply(request, VeinSystemDisk.outcome(e), VeinSystem.why(e)); return; }
        if (words.isEmpty() && uris.isEmpty()) { VeinSystem.reply(request, VeinSystem.FAILED, "nothing to share"); return; }
        Intent send = new Intent(uris.size() > 1 ? Intent.ACTION_SEND_MULTIPLE : Intent.ACTION_SEND);
        if (!words.isEmpty()) send.putExtra(Intent.EXTRA_TEXT, words);
        if (!title.isEmpty()) send.putExtra(Intent.EXTRA_SUBJECT, title);
        String type = "text/plain";
        if (!uris.isEmpty()) {
            ContentResolver r = app().getContentResolver();
            String common = null;
            ClipData clip = null;
            for (Uri u : uris) {
                String t = r.getType(u);
                if (t == null) t = "application/octet-stream";
                common = common == null ? t : common.equals(t) ? common : common.split("/")[0].equals(t.split("/")[0]) ? common.split("/")[0] + "/*" : "*/*";
                if (clip == null) clip = new ClipData(title, new String[] { t }, new ClipData.Item(u)); else clip.addItem(new ClipData.Item(u));
            }
            type = common;
            if (uris.size() > 1) send.putParcelableArrayListExtra(Intent.EXTRA_STREAM, uris); else send.putExtra(Intent.EXTRA_STREAM, uris.get(0));
            send.setClipData(clip);
            send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        }
        send.setType(type);
        // Which app the user chose, the chooser tells VeinSystemAlarm.
        Context c = app();
        Intent told = new Intent(c, VeinSystemAlarm.class).setAction(c.getPackageName() + VeinSystemAlarm.CHOSEN);
        PendingIntent back = PendingIntent.getBroadcast(c, 0x5653, told, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE);
        Intent sheet = Intent.createChooser(send, title.isEmpty() ? null : title, back.getIntentSender());
        chosen = null;
        sharing = request;
        VeinSystemAsk.start(sheet, (code, data, failed) -> {
            if (sharing != request) return;
            sharing = 0;
            if (failed) { VeinSystem.reply(request, VeinSystem.FAILED, "there is no share sheet"); return; }
            // The broadcast may come just after the sheet closed.
            VeinSystem.main.postDelayed(() -> {
                if (chosen != null) VeinSystem.reply(request, VeinSystem.DONE, VeinSystem.utf8(chosen));
                else VeinSystem.reply(request, VeinSystem.CANCELLED, (byte[]) null);
            }, 300);
        });
    }
    /** VeinSystemAlarm: the app the user shared with. */
    static void chose(ComponentName n) { chosen = n == null ? "" : n.getPackageName(); }

    // ---- The clipboard

    static ClipboardManager board() { return (ClipboardManager) app().getSystemService(Context.CLIPBOARD_SERVICE); }

    /** Keeps bytes for the clipboard in the cache, under the kind they are, so that VeinSystemFiles tells it. */
    private static Uri kept(String kind, byte[] bytes, String extension) throws IOException {
        File dir = new File(VeinSystemFiles.clips(app()), Uri.encode(kind));
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot make " + dir);
        File[] old = dir.listFiles();
        if (old != null) for (File f : old) f.delete();
        File f = new File(dir, UUID.randomUUID() + extension);
        try (FileOutputStream o = new FileOutputStream(f)) { o.write(bytes); }
        return VeinSystemFiles.uriFor(app(), f);
    }
    private static String imageType(byte[] b) {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(b, 0, b.length, o);
        return o.outMimeType;
    }

    static void write(VeinSystem.In a) {
        String text = a.str(), html = a.str();
        byte[] image = a.blob();
        String kind = a.str();
        byte[] data = a.blob();
        String[] files = a.list();
        ClipboardManager b = board();
        if (b == null) return;
        try {
            ArrayList<String> types = new ArrayList<>();
            ArrayList<ClipData.Item> items = new ArrayList<>();
            if (files.length > 0) {
                ContentResolver r = app().getContentResolver();
                for (String f : files) { Uri u = address(f); items.add(new ClipData.Item(u)); String t = r.getType(u); if (t != null && !types.contains(t)) types.add(t); }
            } else {
                if (!html.isEmpty()) { items.add(new ClipData.Item(text.isEmpty() ? html : text, html)); types.add(ClipDescription.MIMETYPE_TEXT_PLAIN); types.add(ClipDescription.MIMETYPE_TEXT_HTML); }
                else if (!text.isEmpty()) { items.add(new ClipData.Item(text)); types.add(ClipDescription.MIMETYPE_TEXT_PLAIN); }
                if (image.length > 0) {
                    String t = imageType(image);
                    if (t != null) {
                        String ext = MimeTypeMap.getSingleton().getExtensionFromMimeType(t);
                        items.add(new ClipData.Item(kept(t, image, ext == null ? "" : "." + ext)));
                        types.add(t);
                    }
                }
                if (!kind.isEmpty()) { items.add(new ClipData.Item(kept(kind, data, ""))); types.add(kind); }
            }
            if (items.isEmpty()) {
                if (Build.VERSION.SDK_INT >= 28) b.clearPrimaryClip();
                return;
            }
            ClipData clip = new ClipData(new ClipDescription("", types.toArray(new String[0])), items.get(0));
            for (int i = 1; i < items.size(); i++) clip.addItem(items.get(i));
            b.setPrimaryClip(clip);
        } catch (IOException e) {
            android.util.Log.w(VeinSystem.TAG, "clipboard", e);
        }
    }

    static void read(int request, VeinSystem.In a) {
        int what = a.u32();
        String kind = a.str();
        ClipboardManager b = board();
        ClipData clip = b == null ? null : b.getPrimaryClip();
        if (clip == null || clip.getItemCount() == 0) { VeinSystem.reply(request, VeinSystem.NOTHING, (byte[]) null); return; }
        ContentResolver r = app().getContentResolver();
        VeinSystem.disk.execute(() -> {
            try {
                byte[] found = null;
                switch (what) {
                    case 0: {
                        for (int i = 0; i < clip.getItemCount() && found == null; i++) {
                            ClipData.Item it = clip.getItemAt(i);
                            if (it.getText() != null || it.getHtmlText() != null) found = VeinSystem.utf8(String.valueOf(it.coerceToText(app())));
                        }
                        break;
                    }
                    case 1: {
                        for (int i = 0; i < clip.getItemCount() && found == null; i++) { String h = clip.getItemAt(i).getHtmlText(); if (h != null) found = VeinSystem.utf8(h); }
                        break;
                    }
                    case 2: {
                        for (int i = 0; i < clip.getItemCount() && found == null; i++) {
                            Uri u = clip.getItemAt(i).getUri();
                            String t = u == null ? null : r.getType(u);
                            if (t == null || !t.startsWith("image/")) continue;
                            byte[] bytes;
                            try (InputStream in = r.openInputStream(u)) { if (in == null) continue; bytes = VeinSystemDisk.bytes(in); }
                            BitmapFactory.Options o = new BitmapFactory.Options();
                            o.inJustDecodeBounds = true;
                            BitmapFactory.decodeByteArray(bytes, 0, bytes.length, o);
                            if (o.outWidth <= 0) continue;
                            found = new VeinSystem.Out().u32(o.outWidth).u32(o.outHeight).str(uti(o.outMimeType != null ? o.outMimeType : t)).blob(bytes).bytes();
                        }
                        break;
                    }
                    case 3: {
                        ArrayList<String> paths = new ArrayList<>();
                        for (int i = 0; i < clip.getItemCount(); i++) { Uri u = clip.getItemAt(i).getUri(); if (u != null) paths.add(u.toString()); }
                        if (!paths.isEmpty()) found = new VeinSystem.Out().list(paths.toArray(new String[0])).bytes();
                        break;
                    }
                    default: {
                        for (int i = 0; i < clip.getItemCount() && found == null; i++) {
                            Uri u = clip.getItemAt(i).getUri();
                            if (u == null || !kind.equals(r.getType(u))) continue;
                            try (InputStream in = r.openInputStream(u)) { if (in != null) found = VeinSystemDisk.bytes(in); }
                        }
                    }
                }
                VeinSystem.reply(request, found == null ? VeinSystem.NOTHING : VeinSystem.DONE, found);
            } catch (Throwable e) {
                VeinSystem.reply(request, VeinSystem.FAILED, VeinSystem.why(e));
            }
        });
    }

    /** The state `clipboard`: what it holds, found without reading it, and a count of its changes. */
    static final VeinSystemState.State clipboard = new VeinSystemState.State() {
        private int changes;
        private ClipboardManager.OnPrimaryClipChangedListener heard;
        @Override byte[] now() {
            ClipboardManager b = board();
            ClipDescription d = b == null ? null : b.getPrimaryClipDescription();
            int f = 0;
            StringBuilder kinds = new StringBuilder();
            if (d != null) {
                for (int i = 0; i < d.getMimeTypeCount(); i++) {
                    String t = d.getMimeType(i);
                    if (kinds.length() > 0) kinds.append('\n');
                    kinds.append(t);
                    if (t.equals(ClipDescription.MIMETYPE_TEXT_PLAIN) || t.startsWith("text/")) f |= 1;
                    if (t.equals(ClipDescription.MIMETYPE_TEXT_HTML)) f |= 2;
                    if (t.startsWith("image/")) f |= 4;
                    else if (t.contains("/") && !t.startsWith("text/")) f |= 8; // a kind of the app's own is no media type
                }
            }
            return new VeinSystem.Out().u32(f).u32(changes).str(kinds.toString()).bytes();
        }
        @Override void follow(boolean on) {
            ClipboardManager b = board();
            if (b == null) return;
            if (on) { heard = () -> { changes++; changed(); }; b.addPrimaryClipChangedListener(heard); }
            else if (heard != null) { b.removePrimaryClipChangedListener(heard); heard = null; }
        }
    };
}
