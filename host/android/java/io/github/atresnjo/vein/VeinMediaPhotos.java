package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.ContentObserver;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.ImageDecoder;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.ext.SdkExtensions;
import android.provider.MediaStore;
import android.util.Size;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.webkit.MimeTypeMap;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;

/**
 * mobile/photos.blood: the system's photo picker, which needs no permission, and the library, which MediaStore reads for
 * apps with `photos` in USES once the user allows it. A photo of the library is named by its number there, one of the
 * picker by its address.
 */
final class VeinMediaPhotos {
    private VeinMediaPhotos() {}

    private static final Uri LIBRARY = MediaStore.Images.Media.EXTERNAL_CONTENT_URI;
    private static final String GONE = "no such photo, or none the app may read";
    private static ContentResolver resolver() { return Vein.context.getContentResolver(); }

    static void call(String name, int request, VeinMedia.Args a) {
        switch (name) {
            case "mobile.pick": pick(request, a.u32(), a.bool(), a.u32()); return;
            case "mobile.recent": {
                int limit = (int) Math.min(a.u32() & 0xFFFFFFFFL, 1000);
                if (readable(request)) work(request, () -> rows(null, limit));
                return;
            }
            case "mobile.thumbnail": {
                String id = a.str();
                int longest = Math.min(Math.max(a.u32(), 1), 2048);
                if (readable(request)) work(request, () -> one(jpeg(ImageDecoder.createSource(resolver(), photo(id)), longest, 0.9f)));
                return;
            }
            case "mobile.load_photo": {
                String id = a.str();
                int longest = a.u32();
                float quality = a.f32();
                if (readable(request)) work(request, () -> one(loaded(photo(id), longest, quality)));
                return;
            }
            case "mobile.save_photo": save(request, a.str()); return;
            case "mobile.change_photos": change(request); return;
            default: VeinMedia.reply(request, VeinMedia.UNSUPPORTED, null);
        }
    }

    interface Job { byte[] run() throws IOException; }
    /** Runs away from the main thread and answers with what it made, or what went wrong. */
    static void work(int request, Job job) {
        VeinMedia.work.execute(() -> {
            try { VeinMedia.reply(request, VeinMedia.DONE, job.run()); }
            catch (IOException | RuntimeException | OutOfMemoryError e) { VeinMedia.replyText(request, VeinSystemDisk.outcome(e), VeinMedia.why(e)); }
        });
    }
    /** An answer of one file. */
    static byte[] one(File f) { return VeinMedia.list(Collections.singletonList(f.getPath())); }

    // ---- Pictures

    /** A picture upright and no larger than `longest` on its longest side (0: as large as it is). Android turns it as its file says. */
    static Bitmap decode(ImageDecoder.Source from, int longest) throws IOException {
        return ImageDecoder.decodeBitmap(from, (d, info, s) -> {
            d.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
            Size z = info.getSize();
            int most = Math.max(z.getWidth(), z.getHeight());
            if (longest <= 0 || most <= longest) return;
            float by = (float) longest / most;
            d.setTargetSize(Math.max(1, Math.round(z.getWidth() * by)), Math.max(1, Math.round(z.getHeight() * by)));
        });
    }
    /** The same as a new JPEG, without the camera's notes about it. */
    static File jpeg(ImageDecoder.Source from, int longest, float quality) throws IOException {
        Bitmap b = decode(from, longest);
        File f = VeinMedia.temp("jpg");
        try (OutputStream o = new FileOutputStream(f)) {
            if (!b.compress(Bitmap.CompressFormat.JPEG, Math.round(Math.max(0, Math.min(1, quality)) * 100), o)) throw new IOException("the photo could not be written");
        } finally { b.recycle(); }
        return f;
    }
    /** PNG, GIF and WebP stay as they are when they are not too large; the rest becomes a JPEG. */
    private static File loaded(Uri u, int longest, float quality) throws IOException {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        try (InputStream in = stream(u)) { BitmapFactory.decodeStream(in, null, o); }
        String kind = String.valueOf(o.outMimeType);
        boolean keeps = kind.equals("image/png") || kind.equals("image/gif") || kind.equals("image/webp");
        if (keeps && (longest <= 0 || Math.max(o.outWidth, o.outHeight) <= longest)) return copied(u, kind.substring(6));
        return jpeg(ImageDecoder.createSource(resolver(), u), longest, quality);
    }
    private static InputStream stream(Uri u) throws IOException {
        InputStream in = resolver().openInputStream(u);
        if (in == null) throw new FileNotFoundException(GONE);
        return in;
    }
    private static File copied(Uri u, String ending) throws IOException {
        File f = VeinMedia.temp(ending);
        VeinSystemDisk.copy(stream(u), new FileOutputStream(f));
        return f;
    }

    // ---- The system's picker

    /** The addresses an activity that picks answers with, in their order. */
    static ArrayList<Uri> chosen(int code, Intent data) {
        ArrayList<Uri> all = new ArrayList<>();
        if (code != Activity.RESULT_OK || data == null) return all;
        ClipData c = data.getClipData();
        if (c != null) for (int i = 0; i < c.getItemCount(); i++) { Uri u = c.getItemAt(i).getUri(); if (u != null && !all.contains(u)) all.add(u); }
        if (all.isEmpty() && data.getData() != null) all.add(data.getData());
        return all;
    }
    interface Chosen { void chosen(ArrayList<Uri> all, boolean failed); }
    /** Shows Android's photo picker, or before there was one its picker of documents; `limit` 0: as many as it allows. */
    private static void choose(int limit, boolean videos, Chosen then) {
        boolean picker = Build.VERSION.SDK_INT >= 33 || Build.VERSION.SDK_INT >= 30 && SdkExtensions.getExtensionVersion(Build.VERSION_CODES.R) >= 2;
        Intent i;
        if (picker) {
            i = new Intent(MediaStore.ACTION_PICK_IMAGES);
            if (!videos) i.setType("image/*");
            int most = MediaStore.getPickImagesMaxLimit(), n = limit == 0 ? most : Math.min(limit, most);
            if (n > 1) i.putExtra(MediaStore.EXTRA_PICK_IMAGES_MAX, n);
            if (n > 1 && Build.VERSION.SDK_INT >= 35) i.putExtra(MediaStore.EXTRA_PICK_IMAGES_IN_ORDER, true);
        } else {
            i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(videos ? "*/*" : "image/*");
            if (videos) i.putExtra(Intent.EXTRA_MIME_TYPES, new String[] { "image/*", "video/*" });
            i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, limit != 1);
        }
        VeinSystemAsk.start(i, (code, data, failed) -> {
            ArrayList<Uri> all = chosen(code, data);
            // The picker of documents knows no limit.
            while (limit > 0 && all.size() > limit) all.remove(all.size() - 1);
            then.chosen(all, failed);
        });
    }
    private static void pick(int request, int limit, boolean videos, int longest) {
        choose(limit, videos, (all, failed) -> {
            if (failed) { VeinMedia.replyText(request, VeinMedia.FAILED, "the photo picker could not be shown"); return; }
            work(request, () -> {
                ArrayList<String> out = new ArrayList<>();
                for (Uri u : all) {
                    // One that cannot be read is left out, as on iOS.
                    try { out.add(brought(u, longest).getPath()); } catch (IOException | RuntimeException | OutOfMemoryError e) { VeinMedia.complain("picked", e); }
                }
                return VeinMedia.list(out);
            });
        });
    }
    private static File brought(Uri u, int longest) throws IOException {
        String kind = resolver().getType(u);
        if (longest > 0 && (kind == null || kind.startsWith("image/"))) return jpeg(ImageDecoder.createSource(resolver(), u), longest, 0.85f);
        String ending = kind == null ? null : MimeTypeMap.getSingleton().getExtensionFromMimeType(kind);
        return copied(u, ending == null ? "dat" : ending);
    }

    // ---- The library

    private static boolean readable(int request) {
        int now = VeinMedia.standing("photos");
        if (now == VeinMedia.GRANTED || now == VeinMedia.LIMITED) return true;
        VeinMedia.replyText(request, VeinMedia.DENIED, now == VeinMedia.NOT_ASKED ? "the user was not asked for the photo library yet" : "the user does not allow reading the photo library");
        return false;
    }
    private static Uri photo(String id) throws IOException {
        try { return ContentUris.withAppendedId(LIBRARY, Long.parseLong(id)); } catch (NumberFormatException e) { throw new FileNotFoundException(GONE); }
    }

    /** The photos the app may read, the newest first, without those in `known`: `mobile.photos`' answer. */
    private static byte[] rows(Set<Long> known, int limit) throws IOException {
        String[] columns = { MediaStore.Images.Media._ID, MediaStore.Images.Media.DATE_TAKEN, MediaStore.Images.Media.DATE_ADDED,
            MediaStore.Images.Media.WIDTH, MediaStore.Images.Media.HEIGHT, MediaStore.Images.Media.ORIENTATION };
        ArrayList<long[]> all = new ArrayList<>();
        try (Cursor c = resolver().query(LIBRARY, columns, null, null, null)) {
            if (c == null) throw new IOException("the photo library does not answer");
            while (c.moveToNext()) {
                if (known != null && known.contains(c.getLong(0))) continue;
                // A picture that no camera took has only the time it came.
                long taken = c.getLong(1), at = taken > 0 ? taken : c.getLong(2) * 1000;
                boolean lies = c.getInt(5) % 180 != 0;
                all.add(new long[] { c.getLong(0), at, c.getLong(lies ? 4 : 3), c.getLong(lies ? 3 : 4) });
            }
        }
        all.sort((x, y) -> Long.compare(y[1], x[1]));
        int n = Math.min(all.size(), limit);
        VeinMedia.Out o = new VeinMedia.Out().u32(n);
        for (long[] r : all.subList(0, n)) {
            if (r[2] <= 0 || r[3] <= 0) measure(r);
            o.str(Long.toString(r[0])).u32((int) r[2]).u32((int) r[3]);
        }
        return o.done();
    }
    /** The size of one the library has none of. */
    private static void measure(long[] r) {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        try (InputStream in = stream(ContentUris.withAppendedId(LIBRARY, r[0]))) { BitmapFactory.decodeStream(in, null, o); } catch (IOException | RuntimeException e) { return; }
        r[2] = Math.max(0, o.outWidth);
        r[3] = Math.max(0, o.outHeight);
    }

    /** Lets the user choose again which photos the app may read, and answers with those that came. */
    private static void change(int request) {
        int now = VeinMedia.standing("photos");
        if (now != VeinMedia.LIMITED) {
            VeinMedia.replyText(request, VeinMedia.DENIED, now == VeinMedia.GRANTED ? "the app may read the whole library" : "the user does not allow reading the photo library");
            return;
        }
        VeinMedia.work.execute(() -> {
            HashSet<Long> had = new HashSet<>();
            try (Cursor c = resolver().query(LIBRARY, new String[] { MediaStore.Images.Media._ID }, null, null, null)) { while (c != null && c.moveToNext()) had.add(c.getLong(0)); }
            catch (RuntimeException e) { VeinMedia.complain("photos", e); }
            Vein.main.post(() -> VeinSystemAsk.again(VeinMedia.needs("photos"), states -> {
                changed();
                if (VeinMedia.may("photos")) work(request, () -> rows(had, 1000)); else VeinMedia.reply(request, VeinMedia.DONE, VeinMedia.list(Collections.emptyList()));
            }));
        });
    }

    /** Adds an image or a video to the library: from Android 10 on without asking. */
    private static void save(int request, String path) {
        VeinMedia.permit("photos_add", ok -> {
            if (!ok) { VeinMedia.replyText(request, VeinMedia.DENIED, "adding photos is not allowed"); return; }
            work(request, () -> { add(path); return null; });
        });
    }
    private static void add(String path) throws IOException {
        VeinSystemDisk.Place p = VeinSystemDisk.place(path);
        String name = p.name(), kind = p.uri != null ? resolver().getType(p.uri) : null;
        if (kind == null) kind = MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT));
        boolean movie = kind != null && kind.startsWith("video/");
        if (kind == null || !movie && !kind.startsWith("image/")) throw new IOException("neither an image nor a video: " + path);
        try (InputStream in = VeinSystemDisk.in(p)) {
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
            v.put(MediaStore.MediaColumns.MIME_TYPE, kind);
            boolean new10 = Build.VERSION.SDK_INT >= 29;
            if (new10) {
                String app = String.valueOf(Vein.context.getApplicationInfo().loadLabel(Vein.context.getPackageManager())).replaceAll("[/\\\\:*?\"<>|\\p{Cntrl}]", "_");
                v.put(MediaStore.MediaColumns.RELATIVE_PATH, (movie ? Environment.DIRECTORY_MOVIES : Environment.DIRECTORY_PICTURES) + "/" + app);
                v.put(MediaStore.MediaColumns.IS_PENDING, 1);
            }
            Uri to = resolver().insert(movie ? MediaStore.Video.Media.EXTERNAL_CONTENT_URI : LIBRARY, v);
            if (to == null) throw new IOException("the photo library does not take it");
            try {
                OutputStream out = resolver().openOutputStream(to);
                if (out == null) throw new IOException("the photo library does not take it");
                VeinSystemDisk.copy(in, out);
                if (new10) {
                    ContentValues done = new ContentValues();
                    done.put(MediaStore.MediaColumns.IS_PENDING, 0);
                    resolver().update(to, done, null, null);
                }
            } catch (IOException | RuntimeException e) { resolver().delete(to, null, null); throw e; }
        }
    }

    // ---- Hearing of changes

    private static final ArrayList<Runnable> watching = new ArrayList<>();
    /** The user chose other photos. */
    static void changed() { for (Runnable r : new ArrayList<>(watching)) r.run(); }
    static VeinMedia.Stop watch(long ticket) {
        VeinMedia.Stop[] me = new VeinMedia.Stop[1];
        VeinMedia.Alive alive = VeinMedia.source(ticket, me);
        Runnable tell = () -> { if (VeinMedia.may("photos")) VeinMedia.emit(alive, ticket, VeinMedia.ON_PHOTOS, 0, null); };
        // Changes close together are told once.
        Runnable soon = () -> { Vein.main.removeCallbacks(tell); Vein.main.postDelayed(tell, 100); };
        ContentObserver o = new ContentObserver(Vein.main) { @Override public void onChange(boolean self) { soon.run(); } };
        resolver().registerContentObserver(LIBRARY, true, o);
        watching.add(soon);
        me[0] = () -> { watching.remove(soon); Vein.main.removeCallbacks(tell); resolver().unregisterContentObserver(o); };
        return me[0];
    }

    // ---- The picker in a view

    /**
     * `photos_picker`: Android has no picker to put into an app's own layout, so this is a row of what is picked, each
     * unpicked by a tap, and a button that opens the system's picker for more. The app may read what is picked for as long
     * as it runs.
     */
    static final class Picker extends VeinMedia.Box {
        private final ArrayList<String> picked = new ArrayList<>();
        private final HorizontalScrollView scroll;
        private final LinearLayout row;
        private int limit, side;

        Picker(Context c, int slot) {
            super(c, slot);
            scroll = new HorizontalScrollView(c);
            scroll.setHorizontalScrollBarEnabled(false);
            row = new LinearLayout(c);
            scroll.addView(row, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT));
            addView(scroll);
            // The row is made again once this frame is drawn.
            VeinMedia.onDark(this, () -> post(() -> { if (!over) { side = 0; fill(); } }));
        }
        @Override public void set(VeinMedia.Args a) {
            VeinMedia.keep(a.str(), this);
            limit = a.u32();
            int show = a.u32();
            if (show == 1) VeinMedia.notYet("a photo picker of live photos only");
            if (show == 2) VeinMedia.notYet("a photo picker of screenshots only");
            fill();
        }
        @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); if (h != oh) post(() -> { if (!over) { side = 0; fill(); } }); }

        /** A cell for each photo, those that are there already kept, and the button at the end while more may be picked. */
        private void fill() {
            if (getHeight() <= 0) return;
            if (side != getHeight()) { side = getHeight(); row.removeAllViews(); }
            for (int i = row.getChildCount() - 1; i >= 0; i--) if (!picked.contains(String.valueOf(row.getChildAt(i).getTag()))) row.removeViewAt(i);
            for (int i = 0; i < picked.size(); i++) {
                String id = picked.get(i);
                View have = row.findViewWithTag(id);
                if (have != null && row.indexOfChild(have) == i) continue;
                if (have != null) row.removeView(have);
                row.addView(have != null ? have : cell(id), i);
            }
            if (limit != 0 && limit != 1 && picked.size() >= limit) return;
            View more = new View(getContext());
            more.setBackground(new Sign(true, VeinMedia.dark()));
            more.setContentDescription(VeinAccessWords.word(VeinAccessWords.PICK_PHOTOS));
            more.setOnClickListener(v -> more());
            row.addView(more, place());
        }
        private LinearLayout.LayoutParams place() {
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(side, side);
            p.setMarginEnd(Math.round(4 * VeinMedia.density()));
            return p;
        }
        private View cell(String id) {
            FrameLayout f = new FrameLayout(getContext());
            f.setTag(id);
            f.setLayoutParams(place());
            f.setOutlineProvider(new ViewOutlineProvider() { @Override public void getOutline(View v, Outline o) { o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), 8 * VeinMedia.density()); } });
            f.setClipToOutline(true);
            ImageView i = new ImageView(getContext());
            i.setScaleType(ImageView.ScaleType.CENTER_CROP);
            f.addView(i);
            View off = new View(getContext());
            off.setBackground(new Sign(false, true));
            int n = Math.round(24 * VeinMedia.density()), gap = Math.round(6 * VeinMedia.density());
            FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(n, n, Gravity.TOP | Gravity.END);
            p.setMargins(gap, gap, gap, gap);
            f.addView(off, p);
            f.setContentDescription(VeinAccessWords.word(VeinAccessWords.PICKED_PHOTO));
            f.setOnClickListener(v -> unpick(id));
            VeinAccess.pressSays(f, VeinAccessWords.word(VeinAccessWords.UNPICK));
            int longest = side * 2;
            VeinMedia.work.execute(() -> {
                Bitmap b = null;
                try { b = decode(ImageDecoder.createSource(resolver(), Uri.parse(id)), longest); } catch (IOException | RuntimeException | OutOfMemoryError e) { VeinMedia.complain("picked", e); }
                Bitmap got = b;
                Vein.main.post(() -> i.setImageBitmap(got));
            });
            return f;
        }
        private void more() {
            choose(limit <= 1 ? limit : limit - picked.size(), false, (all, failed) -> {
                if (over) return;
                if (failed) { say(VeinMedia.ON_PICK_FAIL, 0, "the photo picker could not be shown"); return; }
                if (all.isEmpty()) return;
                ArrayList<String> now = new ArrayList<>(picked);
                if (limit == 1) now.clear();
                for (Uri u : all) if (!now.contains(u.toString()) && (limit == 0 || now.size() < limit)) now.add(u.toString());
                now(now);
            });
        }
        private void unpick(String id) { ArrayList<String> now = new ArrayList<>(picked); now.remove(id); now(now); }
        private void now(ArrayList<String> all) {
            if (all.equals(picked)) return;
            picked.clear();
            picked.addAll(all);
            fill();
            emit(VeinMedia.ON_PICKED, 0, VeinMedia.list(picked));
        }
        @Override public void doing(int op, VeinMedia.Args a, int request) {
            String id = a.str();
            if (!picked.contains(id)) { VeinMedia.replyText(request, VeinMedia.NOTHING, "this photo is not picked"); return; }
            if (op == 14) {
                int longest = a.u32();
                float quality = a.f32();
                work(request, () -> one(loaded(Uri.parse(id), longest, quality)));
            } else if (op == 15) { unpick(id); VeinMedia.reply(request, VeinMedia.DONE, null); }
            else VeinMedia.reply(request, VeinMedia.UNSUPPORTED, null);
        }
        @Override public void gone() { row.removeAllViews(); picked.clear(); }
    }

    /** A plus on a tile, or a cross in a circle. */
    private static final class Sign extends Drawable {
        private final boolean plus, dark;
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        Sign(boolean plus, boolean dark) { this.plus = plus; this.dark = dark; p.setStrokeCap(Paint.Cap.ROUND); }
        @Override public void draw(Canvas c) {
            Rect b = getBounds();
            float d = VeinMedia.density(), x = b.exactCenterX(), y = b.exactCenterY(), n = plus ? 12 * d : b.width() * 0.2f;
            p.setStyle(Paint.Style.FILL);
            p.setColor(plus ? (dark ? 0xFF2B2930 : 0xFFECE6F0) : 0x99000000);
            if (plus) c.drawRoundRect(b.left, b.top, b.right, b.bottom, 8 * d, 8 * d, p); else c.drawCircle(x, y, b.width() / 2f, p);
            p.setColor(plus ? (dark ? 0xFFCAC4D0 : 0xFF49454F) : 0xFFFFFFFF);
            p.setStrokeWidth(2 * d);
            if (plus) { c.drawLine(x - n, y, x + n, y, p); c.drawLine(x, y - n, x, y + n, p); }
            else { c.drawLine(x - n, y - n, x + n, y + n, p); c.drawLine(x - n, y + n, x + n, y - n, p); }
        }
        @Override public void setAlpha(int a) {}
        @Override public void setColorFilter(ColorFilter f) {}
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }
}
