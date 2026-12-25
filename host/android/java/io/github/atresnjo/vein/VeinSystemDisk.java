package io.github.atresnjo.vein;

import android.content.ContentResolver;
import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.os.FileObserver;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.system.ErrnoException;
import android.system.Os;
import android.system.StructStat;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.UUID;

/**
 * Files of system/files.blood. A path is in the app's own folder (Context.getFilesDir, beside what `Cmds.save` writes), or
 * in another place by a name before it: `cache:` (Context.getCacheDir), `temp:` (a folder in it), `documents:` (the app's
 * folder of documents on the shared storage, which the Files app and a computer see), `app:` (the assets the app ships,
 * which are only read). A whole path, or a `content:` address the user picked (system/pick.blood), is taken as it is;
 * within a folder the user picked, `content://…/tree/…/name/name` names what lies in it. A path never leads out of its
 * place.
 *
 * Reads and writes run on one thread, in the order they are asked for.
 */
final class VeinSystemDisk {
    private VeinSystemDisk() {}

    static Context context() {
        Context c = VeinSystem.app();
        if (c == null) throw new IllegalStateException("the app has not begun");
        return c;
    }

    // ---- Places

    /** What a path names: a file, an asset, or a document of another app. */
    static final class Place {
        File file;
        String asset;
        Uri uri;
        /** The name of the last part, for lists and for shares. */
        String name() {
            if (file != null) return file.getName();
            if (asset != null) return asset.substring(asset.lastIndexOf('/') + 1);
            String n = display(uri);
            return n != null ? n : uri.getLastPathSegment();
        }
        /** The whole path, for answers. */
        String whole() { return file != null ? file.getPath() : asset != null ? "app:" + asset : uri.toString(); }
    }

    /** Thrown for a path outside the app's places. */
    static final class Outside extends IOException { Outside(String path) { super("outside the app's folders: " + path); } }

    /** The parts of `rest`, which may not climb out of where they start. */
    private static String clean(String path, String rest) throws Outside {
        int deep = 0;
        StringBuilder s = new StringBuilder();
        for (String p : rest.split("/")) {
            if (p.isEmpty() || p.equals(".")) continue;
            if (p.equals("..")) { if (--deep < 0) throw new Outside(path); int cut = s.lastIndexOf("/"); s.setLength(Math.max(cut, 0)); continue; }
            deep++;
            if (s.length() > 0) s.append('/');
            s.append(p);
        }
        return s.toString();
    }

    static Place place(String path) throws IOException {
        Context c = context();
        Place p = new Place();
        if (path.startsWith("content:")) { p.uri = tree(Uri.parse(path)); return p; }
        if (path.startsWith("/")) { p.file = new File(path); return p; }
        File base = c.getFilesDir();
        String rest = path;
        int colon = path.indexOf(':');
        int slash = path.indexOf('/');
        if (colon > 0 && (slash < 0 || colon < slash)) {
            String name = path.substring(0, colon);
            rest = path.substring(colon + 1);
            switch (name) {
                case "cache": base = c.getCacheDir(); break;
                case "temp": base = new File(c.getCacheDir(), "temp"); break;
                case "documents": {
                    File d = c.getExternalFilesDir(Environment.DIRECTORY_DOCUMENTS);
                    base = d != null ? d : new File(c.getFilesDir(), "documents");
                    break;
                }
                case "app": p.asset = clean(path, rest); return p;
                default: rest = path; // a name with a colon, in the app's folder
            }
        }
        String inside = clean(path, rest);
        p.file = inside.isEmpty() ? base : new File(base, inside);
        return p;
    }
    /** The file a path names; an asset or another app's document is none. */
    static File file(String path) throws IOException {
        Place p = place(path);
        if (p.file == null) throw new IOException("not a file of the app's: " + path);
        return p.file;
    }

    /** A document in a folder the user picked: the folder's address and the names after it. */
    private static Uri tree(Uri u) throws IOException {
        List<String> parts = u.getPathSegments();
        if (parts.size() < 3 || !parts.get(0).equals("tree") || parts.get(2).equals("document")) return u;
        String id = DocumentsContract.getTreeDocumentId(u);
        Uri root = DocumentsContract.buildTreeDocumentUri(u.getAuthority(), id);
        Uri at = DocumentsContract.buildDocumentUriUsingTree(root, id);
        for (String name : parts.subList(2, parts.size())) {
            if (name.equals("..")) throw new Outside(u.toString());
            Uri next = child(root, at, name);
            if (next == null) throw new FileNotFoundException("no such file: " + u);
            at = next;
        }
        return at;
    }
    private static Uri child(Uri root, Uri folder, String name) {
        Uri kids = DocumentsContract.buildChildDocumentsUriUsingTree(root, DocumentsContract.getDocumentId(folder));
        try (Cursor c = context().getContentResolver().query(kids, new String[] { DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME }, null, null, null)) {
            while (c != null && c.moveToNext()) if (name.equals(c.getString(1))) return DocumentsContract.buildDocumentUriUsingTree(root, c.getString(0));
        } catch (RuntimeException e) { /* none */ }
        return null;
    }
    private static String display(Uri u) {
        try (Cursor c = context().getContentResolver().query(u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) return c.getString(0);
        } catch (RuntimeException e) { /* none */ }
        return null;
    }

    /** What a path holds, to read. */
    static InputStream in(String path) throws IOException { return in(place(path)); }
    static InputStream in(Place p) throws IOException {
        if (p.file != null) return new FileInputStream(p.file);
        if (p.asset != null) return context().getAssets().open(p.asset);
        InputStream s = context().getContentResolver().openInputStream(p.uri);
        if (s == null) throw new FileNotFoundException("no such file: " + p.uri);
        return s;
    }
    /** The size of what a path holds, or -1 when it is not known. */
    static long size(String path) throws IOException {
        Place p = place(path);
        if (p.file != null) { if (!p.file.isFile()) throw new FileNotFoundException("no such file: " + path); return p.file.length(); }
        if (p.asset != null) { try (AssetFileDescriptor d = context().getAssets().openFd(p.asset)) { return d.getLength(); } catch (IOException e) { return -1; } }
        try (Cursor c = context().getContentResolver().query(p.uri, new String[] { OpenableColumns.SIZE }, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) return c.getLong(0);
        } catch (RuntimeException e) { /* not known */ }
        return -1;
    }
    static byte[] bytes(InputStream in) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] buf = new byte[65536];
        try (InputStream i = in) { for (int n; (n = i.read(buf)) > 0; ) o.write(buf, 0, n); }
        return o.toByteArray();
    }
    static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] buf = new byte[65536];
        try (InputStream i = in; OutputStream o = out) { for (int n; (n = i.read(buf)) > 0; ) o.write(buf, 0, n); }
    }

    // ---- The service

    interface Job { byte[] run() throws IOException; }
    /** Runs on the disk's thread and answers: DONE with what it made, or what went wrong. */
    private static void work(int request, Job job) {
        VeinSystem.disk.execute(() -> {
            try { VeinSystem.reply(request, VeinSystem.DONE, job.run()); }
            catch (Throwable e) { VeinSystem.reply(request, outcome(e), VeinSystem.why(e)); }
        });
    }
    static int outcome(Throwable e) {
        if (e instanceof Outside || e instanceof SecurityException) return VeinSystem.DENIED;
        if (e instanceof FileNotFoundException) return VeinSystem.NOTHING;
        return VeinSystem.FAILED;
    }

    static void read(int request, VeinSystem.In a) {
        String path = a.str();
        work(request, () -> bytes(in(path)));
    }

    static void write(int request, VeinSystem.In a) {
        String path = a.str();
        boolean append = a.bool();
        byte[] body = a.blob();
        work(request, () -> {
            Place p = place(path);
            if (p.asset != null) throw new Outside(path);
            if (p.uri != null) {
                OutputStream o = context().getContentResolver().openOutputStream(p.uri, append ? "wa" : "wt");
                if (o == null) throw new FileNotFoundException("no such file: " + path);
                try (OutputStream s = o) { s.write(body); }
                return VeinSystem.utf8(p.whole());
            }
            File f = p.file;
            File dir = f.getParentFile();
            if (dir != null && !dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot make the folder " + dir);
            if (append && f.exists()) {
                try (FileOutputStream o = new FileOutputStream(f, true)) { o.write(body); }
                return VeinSystem.utf8(f.getPath());
            }
            // Others see the old file or the new one, never half.
            File half = new File(dir, "." + f.getName() + "." + UUID.randomUUID());
            try (FileOutputStream o = new FileOutputStream(half)) { o.write(body); o.getFD().sync(); }
            if (!half.renameTo(f)) { half.delete(); throw new IOException("cannot write " + f); }
            return VeinSystem.utf8(f.getPath());
        });
    }

    static void delete(int request, VeinSystem.In a) {
        String path = a.str();
        work(request, () -> {
            Place p = place(path);
            if (p.asset != null) throw new Outside(path);
            if (p.uri != null) {
                if (!DocumentsContract.deleteDocument(context().getContentResolver(), p.uri)) throw new IOException("cannot delete " + path);
                return null;
            }
            if (!p.file.exists() && !isLink(p.file)) throw new FileNotFoundException("no such file: " + path);
            remove(p.file);
            return null;
        });
    }
    private static void remove(File f) throws IOException {
        if (f.isDirectory() && !isLink(f)) { File[] all = f.listFiles(); if (all != null) for (File k : all) remove(k); }
        if (!f.delete() && f.exists()) throw new IOException("cannot delete " + f);
    }
    private static boolean isLink(File f) {
        try { return android.system.OsConstants.S_ISLNK(Os.lstat(f.getPath()).st_mode); } catch (ErrnoException e) { return false; }
    }

    static void folder(int request, VeinSystem.In a) {
        String path = a.str();
        work(request, () -> {
            Place p = place(path);
            if (p.file == null) throw new IOException("folders are made in the app's own places: " + path);
            if (!p.file.isDirectory() && !p.file.mkdirs()) throw new IOException("cannot make the folder " + path);
            return null;
        });
    }

    static void move(int request, VeinSystem.In a) {
        String path = a.str(), to = a.str();
        boolean copies = a.bool();
        work(request, () -> {
            Place from = place(path), into = place(to);
            if (into.asset != null || (!copies && from.asset != null)) throw new Outside(copies ? to : path);
            if (into.uri != null || from.uri != null || from.asset != null) {
                if (into.uri != null) copy(in(from), context().getContentResolver().openOutputStream(into.uri, "wt"));
                else { File dir = into.file.getParentFile(); if (dir != null) dir.mkdirs(); copy(in(from), new FileOutputStream(into.file)); }
                if (!copies && from.uri != null) DocumentsContract.deleteDocument(context().getContentResolver(), from.uri);
                return null;
            }
            File f = from.file, t = into.file;
            if (!f.exists()) throw new FileNotFoundException("no such file: " + path);
            File dir = t.getParentFile();
            if (dir != null && !dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot make the folder " + dir);
            if (!copies && f.renameTo(t)) return null;
            if (f.getCanonicalPath().equals(t.getCanonicalPath())) return null;
            // Beside its place first, so that a copy that fails leaves what was there.
            File beside = new File(dir, ".vein-" + UUID.randomUUID());
            duplicate(f, beside);
            if (t.exists()) remove(t);
            if (!beside.renameTo(t)) { remove(beside); throw new IOException("cannot move to " + to); }
            if (!copies) remove(f);
            return null;
        });
    }
    private static void duplicate(File f, File to) throws IOException {
        if (f.isDirectory()) {
            if (!to.mkdirs()) throw new IOException("cannot make the folder " + to);
            File[] all = f.listFiles();
            if (all != null) for (File k : all) duplicate(k, new File(to, k.getName()));
            return;
        }
        copy(new FileInputStream(f), new FileOutputStream(to));
        to.setLastModified(f.lastModified());
    }

    static void list(int request, VeinSystem.In a) {
        String path = a.str();
        boolean inside = a.bool();
        work(request, () -> {
            Place p = place(path);
            VeinSystem.Out o = new VeinSystem.Out();
            if (p.asset != null) { assets(o, p.asset, inside, path); return o.bytes(); }
            if (p.uri != null) { documents(o, p.uri, inside, path); return o.bytes(); }
            if (!inside) {
                if (!p.file.exists() && !isLink(p.file)) throw new FileNotFoundException("no such file: " + path);
                entry(o, p.file);
                return o.bytes();
            }
            String[] names = p.file.list();
            if (names == null) throw new FileNotFoundException(p.file.exists() ? "not a folder: " + path : "no such file: " + path);
            Arrays.sort(names, VeinSystemDisk::natural);
            for (String n : names) entry(o, new File(p.file, n));
            return o.bytes();
        });
    }
    /** One of `entries`: its kind (0 file, 1 folder, 2 link), size, when it changed, and name. */
    private static void entry(VeinSystem.Out o, File f) {
        try {
            StructStat s = Os.lstat(f.getPath());
            int kind = android.system.OsConstants.S_ISDIR(s.st_mode) ? 1 : android.system.OsConstants.S_ISLNK(s.st_mode) ? 2 : 0;
            o.u32(kind).u64(s.st_size).u64(Math.max(0, s.st_mtime * 1000)).str(f.getName());
        } catch (ErrnoException e) { /* gone meanwhile */ }
    }
    private static void assets(VeinSystem.Out o, String asset, boolean inside, String path) throws IOException {
        String[] kids = context().getAssets().list(asset);
        if (!inside) {
            boolean folder = kids != null && kids.length > 0;
            long size = folder ? 0 : size(path);
            if (!folder && size < 0) { try (InputStream i = in(path)) { size = bytes(i).length; } }
            o.u32(folder ? 1 : 0).u64(Math.max(size, 0)).u64(0).str(asset.substring(asset.lastIndexOf('/') + 1));
            return;
        }
        if (kids == null) throw new FileNotFoundException("no such folder: " + path);
        Arrays.sort(kids, VeinSystemDisk::natural);
        for (String k : kids) {
            String at = asset.isEmpty() ? k : asset + "/" + k;
            String[] more = context().getAssets().list(at);
            boolean folder = more != null && more.length > 0;
            long size = 0;
            if (!folder) { try (AssetFileDescriptor d = context().getAssets().openFd(at)) { size = d.getLength(); } catch (IOException e) { size = 0; } }
            o.u32(folder ? 1 : 0).u64(size).u64(0).str(k);
        }
    }
    private static final String[] COLUMNS = { DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE,
        DocumentsContract.Document.COLUMN_SIZE, DocumentsContract.Document.COLUMN_LAST_MODIFIED };
    private static void documents(VeinSystem.Out o, Uri u, boolean inside, String path) throws IOException {
        ContentResolver r = context().getContentResolver();
        Uri q = u;
        if (inside) {
            if (!DocumentsContract.isTreeUri(u)) throw new IOException("not a folder: " + path);
            q = DocumentsContract.buildChildDocumentsUriUsingTree(u, DocumentsContract.getDocumentId(u));
        }
        ArrayList<Object[]> rows = new ArrayList<>();
        try (Cursor c = r.query(q, COLUMNS, null, null, null)) {
            if (c == null) throw new FileNotFoundException("no such file: " + path);
            while (c.moveToNext()) {
                rows.add(new Object[] { c.getString(0), DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(1)), c.isNull(2) ? 0L : c.getLong(2), c.isNull(3) ? 0L : c.getLong(3) });
                if (!inside) break;
            }
        } catch (SecurityException e) {
            throw e;
        } catch (RuntimeException e) {
            throw new FileNotFoundException("no such file: " + path);
        }
        if (!inside && rows.isEmpty()) throw new FileNotFoundException("no such file: " + path);
        rows.sort((x, y) -> natural((String) x[0], (String) y[0]));
        for (Object[] row : rows) o.u32((Boolean) row[1] ? 1 : 0).u64((Long) row[2]).u64((Long) row[3]).str(row[0] == null ? "" : (String) row[0]);
    }
    /** Names as people sort them: case aside, and numbers by their value. */
    static int natural(String a, String b) {
        int i = 0, j = 0;
        while (i < a.length() && j < b.length()) {
            char x = a.charAt(i), y = b.charAt(j);
            if (Character.isDigit(x) && Character.isDigit(y)) {
                int si = i, sj = j;
                while (i < a.length() && Character.isDigit(a.charAt(i))) i++;
                while (j < b.length() && Character.isDigit(b.charAt(j))) j++;
                String n = a.substring(si, i).replaceFirst("^0+(?=.)", ""), m = b.substring(sj, j).replaceFirst("^0+(?=.)", "");
                if (n.length() != m.length()) return n.length() - m.length();
                int k = n.compareTo(m);
                if (k != 0) return k;
                continue;
            }
            int k = Character.compare(Character.toLowerCase(x), Character.toLowerCase(y));
            if (k != 0) return k;
            i++; j++;
        }
        int k = (a.length() - i) - (b.length() - j);
        return k != 0 ? k : a.compareTo(b);
    }

    // ---- Watching: the file and the folder it lies in, since most programs replace a file instead of writing in it

    static final class Watch implements VeinSystem.Source {
        private final long ticket;
        private final File file;
        private final ArrayList<FileObserver> observers = new ArrayList<>();
        private long[] was;
        private boolean due, over;

        Watch(long ticket, File file) { this.ticket = ticket; this.file = file; start(); }

        private static long[] look(File f) {
            try { StructStat s = Os.stat(f.getPath()); return new long[] { s.st_ino, s.st_size, s.st_mtime, s.st_ctime }; }
            catch (ErrnoException e) { return new long[4]; }
        }
        @SuppressWarnings("deprecation")
        private void hear(File f) {
            FileObserver o = new FileObserver(f.getPath(), FileObserver.MODIFY | FileObserver.CLOSE_WRITE | FileObserver.CREATE | FileObserver.DELETE
                    | FileObserver.DELETE_SELF | FileObserver.MOVED_FROM | FileObserver.MOVED_TO | FileObserver.MOVE_SELF | FileObserver.ATTRIB) {
                @Override public void onEvent(int event, String path) { VeinSystem.main.post(Watch.this::soon); }
            };
            o.startWatching();
            observers.add(o);
        }
        private void start() {
            was = look(file);
            hear(file);
            // The nearest folder that is there, to hear when what is missing comes.
            File near = file.getParentFile();
            while (near != null && !near.exists()) near = near.getParentFile();
            if (near != null) hear(near);
        }
        private void end() { for (FileObserver o : observers) o.stopWatching(); observers.clear(); }
        private void soon() {
            if (due || over) return;
            due = true;
            VeinSystem.main.postDelayed(this::again, 100);
        }
        private void again() {
            due = false;
            if (over) return;
            long[] before = was;
            end();
            start(); // what was watched may be gone, and another in its place
            if (!Arrays.equals(before, was)) VeinSystem.emit(ticket, 0, 0, null);
        }
        @Override public void stop() { over = true; end(); }
    }

    static VeinSystem.Source watch(long ticket, VeinSystem.In a) {
        String path = a.str();
        try { return new Watch(ticket, file(path)); } catch (IOException e) { return null; }
    }
}
