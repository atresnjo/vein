package io.github.atresnjo.vein;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ImageDecoder;
import android.graphics.PorterDuff;
import android.webkit.MimeTypeMap;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * `picture`, a canvas drawing made into a picture without a view (system/picture.blood), and `picture.shrink` and
 * `picture.kind`, pictures made smaller and what a picture is (system/image.blood). One at a time on a thread of their
 * own: each may take 256 MB.
 */
final class VeinImagePicture {
    private VeinImagePicture() {}
    private static final int SIDE = 16384, PIXELS = 67108864, SCALED = 268435456, BYTES = 134217728;
    private static final int PNG = 0, JPEG = 1, HEIC = 2, JPEG_OR_PNG = 3;
    private static final ExecutorService bench = Executors.newSingleThreadExecutor(r -> { Thread t = new Thread(r, "vein.pictures"); t.setDaemon(true); return t; });
    private static int drawing, waiting;

    /** Why there is no picture, and as what the answer says it. */
    private static final class No extends IOException { final int status; No(int status, String why) { super(why); this.status = status; } }

    static void call(String name, int request, byte[] args) {
        VeinSystem.In a = new VeinSystem.In(args);
        switch (name) {
            case "picture": draw(request, a, args); return;
            case "picture.shrink": case "picture.kind": work(request, name.equals("picture.shrink"), a); return;
            default: VeinSystem.reply(request, 127, "no service named " + name + " on Android");
        }
    }

    // ---- A drawing

    private static void draw(int request, VeinSystem.In a, byte[] args) {
        float w = a.f32(), h = a.f32(), asked = a.f32();
        boolean dark = a.bool(), jpeg = a.bool();
        float quality = a.f32();
        float scale = asked == 0 ? VeinDraw.density() : asked;
        double across = Math.ceil((double) w * scale), down = Math.ceil((double) h * scale);
        if (!(w > 0 && h > 0 && scale > 0) || Double.isInfinite(across) || Double.isInfinite(down)) {
            VeinSystem.reply(request, VeinSystem.FAILED, "a picture of " + w + " × " + h + " points at " + scale + " pixels a point has no size");
            return;
        }
        if (across > SIDE || down > SIDE || across * down > PIXELS) {
            VeinSystem.reply(request, VeinSystem.FAILED, (long) across + " × " + (long) down + " pixels are more than a picture may have: " + SIDE + " a side, " + PIXELS + " in all");
            return;
        }
        if (drawing >= 16) { VeinSystem.reply(request, VeinSystem.FAILED, "16 pictures are being drawn already"); return; }
        drawing++;
        int head = 24;
        byte[] ops = args.length > head ? java.util.Arrays.copyOfRange(args, head, args.length) : new byte[0];
        // The host knows the app's colors on the main thread only.
        byte[] ready = VeinDraw.inked(ops, dark);
        bench.execute(() -> {
            byte[] made = null;
            String why = "the picture could not be encoded";
            try {
                Bitmap b = Bitmap.createBitmap((int) across, (int) down, Bitmap.Config.ARGB_8888);
                Canvas c = new Canvas(b);
                c.save();
                c.scale(scale, scale);
                VeinDraw.paint(c, VeinDraw.wrap(ready), dark, scale);
                c.restore();
                if (jpeg) c.drawColor(0xFFFFFFFF, PorterDuff.Mode.DST_OVER);
                made = encoded(b, jpeg, quality);
                b.recycle();
            } catch (OutOfMemoryError e) { why = "no memory for " + (long) across + " × " + (long) down + " pixels"; }
            catch (Throwable e) { why = VeinSystem.why(e); }
            byte[] out = made;
            String no = why;
            Vein.main.post(() -> {
                drawing--;
                if (out == null) VeinSystem.reply(request, VeinSystem.FAILED, no); else VeinSystem.reply(request, VeinSystem.DONE, out);
            });
        });
    }
    private static byte[] encoded(Bitmap b, boolean jpeg, float quality) {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        int q = Math.round(100 * Math.max(0, Math.min(1, quality)));
        return b.compress(jpeg ? Bitmap.CompressFormat.JPEG : Bitmap.CompressFormat.PNG, jpeg ? q : 100, o) ? o.toByteArray() : null;
    }

    // ---- A picture made smaller, or looked at

    private static void work(int request, boolean shrinks, VeinSystem.In a) {
        boolean isFile = a.bool();
        byte[] given = a.blob();
        String path = isFile ? new String(given, java.nio.charset.StandardCharsets.UTF_8) : null;
        int mostW = shrinks ? a.u32() : 0, mostH = shrinks ? a.u32() : 0, format = shrinks ? a.u32() : 0;
        float quality = shrinks ? a.f32() : 0;
        String to = shrinks ? a.str() : "";
        if (waiting >= 32) { VeinSystem.reply(request, VeinSystem.FAILED, "32 pictures are waiting already"); return; }
        waiting++;
        // A file is read after what was asked of files before.
        (isFile ? VeinSystem.disk : bench).execute(() -> {
            byte[] bytes;
            try {
                if (isFile && VeinSystemDisk.size(path) > BYTES) throw large(VeinSystemDisk.size(path));
                bytes = isFile ? VeinSystemDisk.bytes(VeinSystemDisk.in(path)) : given;
                if (bytes.length > BYTES) throw large(bytes.length);
            } catch (Throwable e) { answer(request, null, e); return; }
            Runnable then = () -> {
                try {
                    if (!shrinks) { answer(request, told(bytes), null); return; }
                    smaller(request, bytes, mostW, mostH, format, quality, to);
                } catch (Throwable e) { answer(request, null, e); }
            };
            if (isFile) bench.execute(then); else then.run();
        });
    }
    private static No large(long n) { return new No(VeinSystem.FAILED, n + " bytes are more than a picture may have: " + BYTES); }
    /** Any thread. */
    private static void answer(int request, byte[] body, Throwable e) {
        VeinSystem.post(() -> {
            waiting--;
            if (e == null) { VeinSystem.reply(request, VeinSystem.DONE, body); return; }
            int status = e instanceof No ? ((No) e).status : e instanceof OutOfMemoryError ? VeinSystem.FAILED : VeinSystemDisk.outcome(e);
            String why = e instanceof OutOfMemoryError ? "there is no memory for it" : e instanceof FileNotFoundException ? "the file cannot be read" : VeinSystem.why(e);
            VeinSystem.reply(request, status, why);
        });
    }
    /** What a picture's head says. */
    private static final class Seen { int w, h; String mime = ""; boolean moves; }
    private static final class Enough extends RuntimeException { Enough() { super("", null, false, false); } }
    private static Seen see(byte[] b) throws No {
        if (b.length == 0) throw new No(VeinSystem.FAILED, "there are no bytes");
        Seen s = new Seen();
        try {
            ImageDecoder.decodeBitmap(ImageDecoder.createSource(ByteBuffer.wrap(b)), (d, info, src) -> {
                s.w = info.getSize().getWidth(); s.h = info.getSize().getHeight();
                s.mime = info.getMimeType();
                s.moves = info.isAnimated();
                throw new Enough(); // the head is all that is asked for
            });
        } catch (Enough e) { /* seen */ } catch (IOException | RuntimeException e) { s.w = 0; }
        if (s.w <= 0 || s.h <= 0) throw new No(VeinSystem.FAILED, "this is not a picture the system can read");
        return s;
    }
    private static byte[] told(byte[] b) throws No {
        Seen s = see(b);
        int frames = VeinImageDecode.frames(b);
        if (s.moves) frames = Math.max(2, frames);
        String ending = MimeTypeMap.getSingleton().getExtensionFromMimeType(s.mime);
        if (ending == null) ending = s.mime.equals("image/heif") ? "heic" : s.mime.startsWith("image/") ? s.mime.substring(6) : "";
        if (ending.equals("jpg")) ending = "jpeg"; // as on Apple's systems
        return new VeinSystem.Out().u32(s.w).u32(s.h).u32(frames).bool(frames > 1).str(s.mime).str(ending).bytes();
    }
    private static boolean clear(Bitmap b) {
        if (!b.hasAlpha()) return false;
        int[] row = new int[b.getWidth()];
        for (int y = 0; y < b.getHeight(); y++) { b.getPixels(row, 0, row.length, 0, y, row.length, 1); for (int p : row) if (p >>> 24 < 255) return true; }
        return false;
    }
    private static void smaller(int request, byte[] bytes, int mostW, int mostH, int format, float quality, String to) throws IOException {
        if (format == HEIC) throw new No(VeinSystem.UNSUPPORTED, "this system cannot write HEIC");
        Seen s = see(bytes);
        boolean scaled = s.mime.equals("image/jpeg") || s.mime.startsWith("image/hei");
        long most = scaled ? SCALED : PIXELS;
        if ((long) s.w * s.h > most) throw new No(VeinSystem.FAILED, s.w + " × " + s.h + " pixels are more than such a picture may have: " + most);
        double part = Math.min(1, Math.min(mostW > 0 ? (double) mostW / s.w : 1, mostH > 0 ? (double) mostH / s.h : 1));
        // Rounded down, so that the shorter side stays inside its own limit, too.
        int w = Math.max(1, (int) Math.floor(s.w * part + 0.000001)), h = Math.max(1, (int) Math.floor(s.h * part + 0.000001));
        Bitmap b;
        try {
            b = ImageDecoder.decodeBitmap(ImageDecoder.createSource(ByteBuffer.wrap(bytes)), (d, info, src) -> {
                if (part < 1) d.setTargetSize(w, h);
                d.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
            });
        } catch (IOException e) { throw new No(VeinSystem.FAILED, "the picture is damaged or cut short"); }
        boolean jpeg = format == JPEG || (format == JPEG_OR_PNG && !clear(b));
        if (jpeg && b.hasAlpha()) {
            Bitmap flat = Bitmap.createBitmap(b.getWidth(), b.getHeight(), Bitmap.Config.ARGB_8888);
            Canvas c = new Canvas(flat);
            c.drawColor(0xFFFFFFFF);
            c.drawBitmap(b, 0, 0, null);
            b = flat;
        }
        // The pixels alone: what the camera wrote stays behind.
        byte[] made = encoded(b, jpeg, quality);
        if (made == null) throw new No(VeinSystem.FAILED, "the picture could not be encoded");
        VeinSystem.Out about = new VeinSystem.Out().u32(b.getWidth()).u32(b.getHeight()).u64(made.length).str(jpeg ? "image/jpeg" : "image/png");
        if (to.isEmpty()) { answer(request, about.blob(made).bytes(), null); return; }
        about.blob(null);
        VeinSystem.disk.execute(() -> {
            try { keep(made, VeinSystemDisk.file(to)); answer(request, about.bytes(), null); } catch (Throwable e) { answer(request, null, e); }
        });
    }
    private static void keep(byte[] made, File f) throws IOException {
        File dir = f.getParentFile();
        if (dir != null && !dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot make the folder " + dir);
        File half = new File(dir, "." + f.getName() + "." + UUID.randomUUID());
        try (FileOutputStream o = new FileOutputStream(half)) { o.write(made); }
        if (!half.renameTo(f)) { if (!half.delete()) half.deleteOnExit(); throw new IOException("the file cannot be written"); }
    }
}
