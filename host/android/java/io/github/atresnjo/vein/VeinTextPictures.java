package io.github.atresnjo.vein;

import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.util.LruCache;
import java.util.HashMap;
import java.util.HashSet;

/**
 * Pictures among the words of a text (`Run.picture`): loaded by VeinImage, with its caches and headers, kept for all texts, and each text that wanted one hears `ON_ATTACHED` once it is there. One that
 * failed is asked for again after half a minute.
 */
final class VeinTextPictures {
    private VeinTextPictures() {}

    static final int ON_ATTACHED = 6301;

    /** Where a picture comes from: `put_src` of vein/image.blood, its kind (1 web, 2 file, 3 the app's, 4 bytes) and key. */
    static final class Src {
        /** `ticket`: the text's node's (`Vein.ticket`), taken when the text was set; 0 for text that is measured. */
        int kind; String path = ""; byte[] bytes; long key, ticket;
        static Src read(VeinTextSet.In r, int slot) {
            Src s = new Src();
            s.kind = r.u32();
            if (s.kind == 4) s.bytes = r.blob(); else s.path = r.str();
            long lo = r.u32() & 0xFFFFFFFFL, hi = r.u32() & 0xFFFFFFFFL;
            s.key = lo | hi << 32;
            s.ticket = Vein.ticket(slot);
            return s;
        }
        String id() { return kind + ":" + key + ":" + (kind == 4 ? "" : path); }
    }

    private static final LruCache<String, Bitmap> kept = new LruCache<String, Bitmap>(32 * 1024 * 1024) {
        @Override protected int sizeOf(String k, Bitmap b) { return b.getByteCount(); }
    };
    private static final HashMap<String, HashSet<Long>> waiting = new HashMap<>();
    private static final HashMap<String, Long> failed = new HashMap<>();

    /** The width of a picture `high` pixels tall that follows its own shape: square until it has loaded. */
    static int wideFor(Src s, int high) {
        if (s == null) return high;
        Bitmap b = kept.get(s.id());
        if (b == null) { want(s); return high; }
        return b.getHeight() > 0 ? Math.round(high * (float) b.getWidth() / b.getHeight()) : high;
    }
    /** The picture to draw, or null while it loads. */
    static Drawable drawable(Src s, int w, int h) {
        if (s == null || s.kind == 0) return null;
        Bitmap b = kept.get(s.id());
        if (b == null) { want(s); return null; }
        BitmapDrawable d = new BitmapDrawable(Vein.context == null ? null : Vein.context.getResources(), b);
        d.setFilterBitmap(true);
        return d;
    }

    private static void want(Src s) {
        if (s.kind == 0) return;
        String id = s.id();
        HashSet<Long> tickets = waiting.get(id);
        if (tickets != null) { if (s.ticket != 0) tickets.add(s.ticket); return; }
        Long when = failed.get(id);
        if (when != null && System.currentTimeMillis() - when < 30000) return;
        tickets = new HashSet<>();
        if (s.ticket != 0) tickets.add(s.ticket);
        waiting.put(id, tickets);
        VeinImage.Src src = new VeinImage.Src();
        src.kind = s.kind; src.text = s.path; src.bytes = s.bytes; src.key = s.key;
        // As VeinImage.Src.read has it: a file's address is its path.
        if (src.kind == VeinImage.FILE && src.text != null && src.text.startsWith("file:")) { String p = android.net.Uri.parse(src.text).getPath(); if (p != null) src.text = p; }
        VeinImage.Want w = new VeinImage.Want();
        w.screen = VeinDraw.density();
        VeinImage.load(src, w, true, (pic, error) -> loaded(id, pic == null ? null : pic.still));
    }
    private static void loaded(String id, Bitmap b) {
        HashSet<Long> tickets = waiting.remove(id);
        if (b == null) { failed.put(id, System.currentTimeMillis()); return; }
        failed.remove(id);
        kept.put(id, b);
        if (tickets == null) return;
        for (long t : tickets) Vein.later(t, 16, ON_ATTACHED, 0, null);
    }
}
