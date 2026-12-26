// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.webkit.MimeTypeMap;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.Locale;
import java.util.UUID;

/**
 * Hands the app's own files to other apps as `content:` addresses, which they may read while the app grants it: what
 * is shared, copied or dragged out. No `file:` address would let them, and Android has no such provider without a
 * library. The authority is the app's package and `.vein.files`, which tools/android/vein.sh writes into the manifest.
 * Only the app's own folders are served.
 *
 * Files in `output` are the one exception to reading only: another app writes its answer there, as a camera writes a
 * photo to `MediaStore.EXTRA_OUTPUT`. For other parts: `uriFor` and `output`.
 */
public final class VeinSystemFiles extends ContentProvider {
    /** The app's own folders. */
    private static File[] roots(Context c) {
        return new File[] { c.getFilesDir(), c.getCacheDir(), c.getNoBackupFilesDir(), c.getExternalFilesDir(null), c.getExternalCacheDir() };
    }
    /** Where other apps may write, and what the clipboard holds of the app's. */
    static File outputs(Context c) { return new File(c.getCacheDir(), "vein-output"); }
    static File clips(Context c) { return new File(c.getCacheDir(), "vein-clip"); }

    /** `file`, made whole, when it lies in one of the app's folders; null otherwise. */
    static File servable(Context c, File file) {
        if (c == null) return null;
        File whole;
        try { whole = file.getCanonicalFile(); } catch (IOException e) { return null; }
        String path = whole.getPath();
        for (File root : roots(c)) {
            if (root == null) continue;
            try { if (path.startsWith(root.getCanonicalPath() + File.separator)) return whole; } catch (IOException e) { /* next */ }
        }
        return null;
    }
    static String authority(Context c) { return c.getPackageName() + ".vein.files"; }

    /** The `content:` address other apps read the file at, or null when it is not one of the app's. */
    public static Uri uriFor(Context c, File file) {
        File served = servable(c, file);
        if (served == null) return null;
        return new Uri.Builder().scheme("content").authority(authority(c)).appendPath(served.getPath()).build();
    }
    /** A new, empty file another app may write, and its address: { File, Uri }; null when there is none. */
    public static Object[] output(Context c, String name) {
        File dir = outputs(c);
        if (!dir.isDirectory() && !dir.mkdirs()) return null;
        File f = new File(dir, UUID.randomUUID() + "-" + name.replace('/', '_'));
        try { if (!f.createNewFile()) return null; } catch (IOException e) { return null; }
        Uri u = uriFor(c, f);
        return u == null ? null : new Object[] { f, u };
    }
    /** The media type of a file by its extension, or of the kind the clipboard keeps it as. */
    static String typeOf(Context c, File f) {
        File parent = f.getParentFile();
        if (parent != null && parent.getParentFile() != null && parent.getParentFile().getPath().equals(clips(c).getPath())) return Uri.decode(parent.getName());
        String name = f.getName();
        int dot = name.lastIndexOf('.');
        String mime = dot < 0 ? null : MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substring(dot + 1).toLowerCase(Locale.ROOT));
        return mime != null ? mime : "application/octet-stream";
    }

    @Override public boolean onCreate() { return true; }

    private File fileFor(Uri uri) {
        String path = uri.getLastPathSegment();
        return path == null ? null : servable(getContext(), new File(path));
    }
    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] args, String order) {
        File f = fileFor(uri);
        if (f == null) throw new SecurityException("not one of the app's files: " + uri);
        String[] columns = projection != null ? projection : new String[] { OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE };
        MatrixCursor c = new MatrixCursor(columns);
        Object[] row = new Object[columns.length];
        for (int i = 0; i < columns.length; i++) {
            if (OpenableColumns.DISPLAY_NAME.equals(columns[i])) row[i] = f.getName();
            else if (OpenableColumns.SIZE.equals(columns[i])) row[i] = f.exists() ? f.length() : 0L;
        }
        c.addRow(row);
        return c;
    }
    @Override public String getType(Uri uri) {
        File f = fileFor(uri);
        return f == null ? "application/octet-stream" : typeOf(getContext(), f);
    }
    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        File f = fileFor(uri);
        if (f == null || !f.isFile()) throw new FileNotFoundException(uri.toString());
        if ("r".equals(mode)) return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
        // Only the folder of files for other apps to write; `f` is made whole, and the app's folder is a link to another.
        File parent = f.getParentFile(), outputs = servable(getContext(), new File(outputs(getContext()), "x"));
        if (parent == null || outputs == null || !parent.equals(outputs.getParentFile())) throw new FileNotFoundException(uri.toString());
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.parseMode(mode));
    }
    @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri, String selection, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] args) { throw new UnsupportedOperationException(); }
}
