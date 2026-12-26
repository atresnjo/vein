package io.github.atresnjo.vein;

import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ImageDecoder;
import android.graphics.Matrix;
import android.graphics.pdf.PdfRenderer;
import android.os.ParcelFileDescriptor;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.zip.GZIPInputStream;

/**
 * Reading and decoding pictures, on any thread but the main one: what Android's ImageDecoder reads (JPEG, PNG, GIF, WebP,
 * HEIF, BMP, and AVIF from Android 12), pages of a PDF, and SVG (VeinImageSvg). A picture is decoded at the size it is
 * wanted, never above its own.
 */
final class VeinImageDecode {
    private VeinImageDecode() {}
    private static final float LONGEST = 4096;

    // ---- Reading

    /** Pixels a point a file's name says: `logo@2x.png` is 2. */
    static float suffix(String path) {
        String name = path.substring(path.lastIndexOf('/') + 1);
        int dot = name.lastIndexOf('.');
        if (dot > 0) name = name.substring(0, dot);
        int at = name.lastIndexOf('@');
        if (at < 0 || !name.endsWith("x")) return 1;
        try { float n = Float.parseFloat(name.substring(at + 1, name.length() - 1)); return n > 0 ? n : 1; } catch (NumberFormatException e) { return 1; }
    }
    /** The bytes of a picture that needs no download, and in `scale` its pixels a point. */
    static byte[] read(VeinImage.Src s, float screen, float[] scale) throws IOException {
        scale[0] = 1;
        if (s.kind == VeinImage.BYTES) return s.bytes;
        if (s.kind == VeinImage.FILE) { scale[0] = suffix(s.text); return VeinSystemDisk.bytes(VeinSystemDisk.in(s.text)); }
        return VeinSystemDisk.bytes(asset(s.text, screen, scale));
    }
    /** One of the app's resources: the smallest of its `@Nx` files at least as dense as the screen, else the densest. */
    private static InputStream asset(String name, float screen, float[] scale) throws IOException {
        AssetManager all = Vein.context.getAssets();
        scale[0] = suffix(name);
        if (scale[0] > 1) return all.open(name);
        int dot = name.lastIndexOf('.') > name.lastIndexOf('/') ? name.lastIndexOf('.') : name.length();
        String[] names = {"1", "1.5", "2", "3", "4"};
        float[] steps = {1, 1.5f, 2, 3, 4};
        InputStream best = null;
        for (int i = 0; i < steps.length; i++) {
            InputStream in;
            try { in = all.open(i == 0 ? name : name.substring(0, dot) + "@" + names[i] + "x" + name.substring(dot)); } catch (IOException e) { continue; }
            if (best != null) best.close();
            best = in;
            scale[0] = steps[i];
            if (steps[i] >= screen) break;
        }
        return best != null ? best : all.open(name);
    }

    // ---- What it is

    private static boolean begins(byte[] b, int at, String s) {
        if (b.length < at + s.length()) return false;
        for (int i = 0; i < s.length(); i++) if ((b[at + i] & 0xff) != s.charAt(i)) return false;
        return true;
    }
    static boolean isGif(byte[] b) { return b != null && begins(b, 0, "GIF8"); }
    private static boolean isPdf(byte[] b) { return begins(b, 0, "%PDF-"); }
    /** How often a GIF plays: 0 forever, 1 when it does not say. */
    static int gifLoops(byte[] b) {
        for (int i = 0; i + 18 < b.length; i++)
            if (b[i] == 0x21 && (b[i + 1] & 0xff) == 0xff && begins(b, i + 3, "NETSCAPE2.0")) {
                int n = (b[i + 16] & 0xff) | (b[i + 17] & 0xff) << 8;
                return n == 0 ? 0 : n + 1;
            }
        return 1;
    }
    /** How many frames its file has: GIF, animated PNG and WebP say it; 1 for the others. */
    static int frames(byte[] b) {
        int n = 0;
        if (isGif(b) && b.length > 13) {
            int at = 13 + ((b[10] & 0x80) != 0 ? 3 << ((b[10] & 7) + 1) : 0);
            while (at < b.length) {
                int c = b[at++] & 0xff;
                if (c == 0x21) at++;
                else if (c == 0x2C && at + 9 <= b.length) { n++; int f = b[at + 8]; at += 9 + ((f & 0x80) != 0 ? 3 << ((f & 7) + 1) : 0) + 1; }
                else break;
                while (at < b.length && b[at] != 0) at += (b[at] & 0xff) + 1;
                at++;
            }
        } else if (begins(b, 0, "\u0089PNG")) {
            for (int at = 8; at + 12 <= b.length; ) {
                int size = ByteBuffer.wrap(b, at, 4).getInt();
                if (begins(b, at + 4, "acTL")) { n = ByteBuffer.wrap(b, at + 8, 4).getInt(); break; }
                if (size < 0 || begins(b, at + 4, "IDAT")) break;
                at += 12 + size;
            }
        } else if (begins(b, 0, "RIFF") && begins(b, 8, "WEBP")) {
            for (int at = 12; at >= 0 && at + 8 <= b.length; ) {
                int size = ByteBuffer.wrap(b, at + 4, 4).order(java.nio.ByteOrder.LITTLE_ENDIAN).getInt();
                if (size < 0) break;
                if (begins(b, at, "ANMF")) n++;
                at += 8 + size + (size & 1);
            }
        }
        return Math.max(1, n);
    }
    /** The text of an SVG file, inflated when it is gzipped (`.svgz`); null for anything else. */
    private static byte[] svgOf(byte[] b) {
        if (b.length > 18 && b[0] == 0x1f && (b[1] & 0xff) == 0x8b) {
            try { b = VeinSystemDisk.bytes(new GZIPInputStream(new ByteArrayInputStream(b))); } catch (IOException e) { return null; }
        }
        int n = Math.min(b.length, 4096), i = 0;
        if (n >= 3 && (b[0] & 0xff) == 0xEF && (b[1] & 0xff) == 0xBB && (b[2] & 0xff) == 0xBF) i = 3;
        while (i < n && b[i] <= ' ' && b[i] >= 0) i++;
        if (i >= n || b[i] != '<') return null;
        return new String(b, i, n - i, StandardCharsets.ISO_8859_1).toLowerCase(Locale.ROOT).contains("<svg") ? b : null;
    }

    // ---- Decoding

    /** How much of its own size a picture is decoded at: `w`, `h` are pixels for bitmaps, points for drawings. */
    private static float factor(float w, float h, float scale, VeinImage.Want want) {
        if (w <= 0 || h <= 0) return 1;
        float natural = want.screen / scale;
        if (want.w <= 0 || want.h <= 0) return natural;
        float sx = want.w / w, sy = want.h / h;
        switch (want.fit) {
            case 1: return Math.min(sx, sy);
            case 3: return natural;
            case 4: return Math.min(natural, Math.min(sx, sy));
            default: return Math.max(sx, sy);
        }
    }
    static VeinImage.Pic decode(byte[] b, VeinImage.Want want, float scale) throws IOException {
        if (b == null || b.length == 0) throw new IOException("The picture is empty.");
        VeinImage.Pic p = new VeinImage.Pic();
        byte[] svg;
        if (isPdf(b)) pdf(b, want, p);
        else if ((svg = svgOf(b)) != null) {
            VeinImageSvg s = VeinImageSvg.read(svg);
            p.w = s.width; p.h = s.height;
            Bitmap to = blank(p.w, p.h, factor(p.w, p.h, 1, want));
            Canvas c = new Canvas(to);
            c.scale(to.getWidth() / p.w, to.getHeight() / p.h);
            s.draw(c, to.getWidth() / p.w);
            p.still = to;
        } else {
            boolean[] moves = {false};
            boolean soft = want.soft || want.blur > 0;
            try {
                p.still = ImageDecoder.decodeBitmap(ImageDecoder.createSource(ByteBuffer.wrap(b)), (d, info, src) -> {
                    int w = info.getSize().getWidth(), h = info.getSize().getHeight();
                    p.w = w; p.h = h;
                    float longest = Math.min(LONGEST, Math.max(w, h) * Math.min(1, factor(w, h, scale, want)));
                    p.whole = longest >= Math.max(w, h);
                    if (!p.whole) { float k = longest / Math.max(w, h); d.setTargetSize(Math.max(1, (int) Math.ceil(w * k)), Math.max(1, (int) Math.ceil(h * k))); }
                    if (soft) d.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
                    d.setOnPartialImageListener(e -> true);
                    moves[0] = info.isAnimated();
                });
            } catch (IOException e) { throw new IOException("This is not a picture this system can read."); }
            p.scale = scale;
            if (want.frames && want.blur <= 0) {
                if (moves[0]) p.moving = b;
                else if (begins(b, 0, "\u0089PNG") && frames(b) > 1) VeinDraw.notYet("animated PNG: its first frame shows");
            }
        }
        if (want.blur > 0) p.still = VeinImageBlur.blurred(p.still, Math.round(want.blur));
        return p;
    }
    /** Its own size in pixels, from its head. */
    static float[] size(byte[] b) throws IOException {
        VeinImage.Want tiny = new VeinImage.Want();
        tiny.w = 1; tiny.h = 1; tiny.fit = 1; tiny.screen = 1;
        if (isPdf(b) || svgOf(b) != null) { VeinImage.Pic p = decode(b, tiny, 1); return new float[] {p.w, p.h}; }
        float[] out = new float[2];
        ImageDecoder.decodeBitmap(ImageDecoder.createSource(ByteBuffer.wrap(b)), (d, info, src) -> {
            out[0] = info.getSize().getWidth(); out[1] = info.getSize().getHeight();
            float k = 16f / Math.max(16, Math.max(out[0], out[1]));
            d.setTargetSize(Math.max(1, (int) (out[0] * k)), Math.max(1, (int) (out[1] * k)));
            d.setOnPartialImageListener(e -> true);
        });
        return out;
    }
    private static Bitmap blank(float w, float h, float factor) {
        float f = Math.min(factor, LONGEST / Math.max(w, h));
        return Bitmap.createBitmap(Math.max(1, (int) Math.ceil(w * f)), Math.max(1, (int) Math.ceil(h * f)), Bitmap.Config.ARGB_8888);
    }
    private static final Object PDF = new Object();
    /** A page of a PDF on white. PdfRenderer reads files only, one document at a time. */
    private static void pdf(byte[] b, VeinImage.Want want, VeinImage.Pic p) throws IOException {
        synchronized (PDF) {
            File f = File.createTempFile("vein", ".pdf", Vein.context.getCacheDir());
            try {
                try (FileOutputStream o = new FileOutputStream(f)) { o.write(b); }
                try (ParcelFileDescriptor fd = ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY); PdfRenderer doc = new PdfRenderer(fd)) {
                    if (doc.getPageCount() == 0) throw new IOException("The PDF cannot be read.");
                    try (PdfRenderer.Page page = doc.openPage(Math.max(0, Math.min(want.page, doc.getPageCount() - 1)))) {
                        p.w = page.getWidth(); p.h = page.getHeight();
                        p.still = blank(p.w, p.h, factor(p.w, p.h, 1, want));
                        p.still.eraseColor(0xFFFFFFFF);
                        Matrix m = new Matrix();
                        m.setScale(p.still.getWidth() / p.w, p.still.getHeight() / p.h);
                        page.render(p.still, null, m, PdfRenderer.Page.RENDER_MODE_FOR_DISPLAY);
                    }
                }
            } catch (SecurityException e) { throw new IOException("The PDF is locked with a password."); }
            finally { if (!f.delete()) f.deleteOnExit(); }
        }
    }
}
