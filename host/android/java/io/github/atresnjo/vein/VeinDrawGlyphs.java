package io.github.atresnjo.vein;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.fonts.Font;
import android.os.Build;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;

/**
 * Glyphs of a font of the app's own by their names, as a canvas asks for the pieces of a formula that grows (A3): the
 * name is found in the font's CFF charset, and the glyph drawn by its number, from Android 12. Only names of the font's
 * own are known, not the 391 standard ones of CFF: those glyphs have characters, and come by them.
 */
final class VeinDrawGlyphs {
    private VeinDrawGlyphs() {}

    private static final class Known { Font font; HashMap<String, Integer> ids; }
    private static final HashMap<String, Known> fonts = new HashMap<>();

    /** Draws the glyph `name` of `family` with its baseline's start at `x`, `y`; false when it cannot. */
    static boolean draw(Canvas c, String family, String name, float x, float y, float size, Paint p) {
        if (Build.VERSION.SDK_INT < 31) return false;
        Known k = known(family);
        Integer id = k == null ? null : k.ids.get(name);
        if (id == null) return false;
        p.setTextSize(size);
        c.drawGlyphs(new int[] {id}, 0, new float[] {x, y}, 0, 1, k.font, p);
        return true;
    }

    private static Known known(String family) {
        String key = family.toLowerCase(java.util.Locale.ROOT);
        if (fonts.containsKey(key)) return fonts.get(key);
        Known k = null;
        VeinTextFonts.Face f = VeinTextFonts.regular(family);
        if (f != null && Build.VERSION.SDK_INT >= 31) {
            try {
                byte[] b;
                Font font;
                if (f.asset != null) {
                    try (InputStream in = Vein.context.getAssets().open(f.asset)) { b = read(in); }
                    font = new Font.Builder(Vein.context.getAssets(), f.asset).build();
                } else {
                    try (InputStream in = new java.io.FileInputStream(f.file)) { b = read(in); }
                    font = new Font.Builder(new File(f.file)).build();
                }
                HashMap<String, Integer> ids = names(b);
                if (ids != null) { k = new Known(); k.font = font; k.ids = ids; }
            } catch (Exception e) {
                android.util.Log.w("vein", "the glyphs of " + family + " cannot be read", e);
            }
        }
        fonts.put(key, k);
        return k;
    }

    // ---- The CFF table: its strings and charset

    /** Of a font with a `CFF ` table: each glyph name beyond the standard strings, and its number. */
    static HashMap<String, Integer> names(byte[] b) {
        int cff = table(b, "CFF ");
        if (cff < 0) return null;
        int at = cff + u8(b, cff + 2);              // past the header
        at = skip(b, at);                            // the Name INDEX
        int[] top = first(b, at);                    // the Top DICT INDEX: its first DICT
        at = skip(b, at);
        int strings = at;                            // the String INDEX
        int charsetAt = 0, charStrings = 0;
        int[] ops = new int[48];
        int n = 0;
        for (int i = top[0]; i < top[1]; ) {
            int b0 = u8(b, i);
            if (b0 <= 21) {                          // an operator
                int op = b0 == 12 ? 1200 + u8(b, i + 1) : b0;
                i += b0 == 12 ? 2 : 1;
                if (op == 15 && n > 0) charsetAt = ops[n - 1];
                if (op == 17 && n > 0) charStrings = ops[n - 1];
                n = 0;
                continue;
            }
            int v;
            if (b0 == 28) { v = (short) ((u8(b, i + 1) << 8) | u8(b, i + 2)); i += 3; }
            else if (b0 == 29) { v = (u8(b, i + 1) << 24) | (u8(b, i + 2) << 16) | (u8(b, i + 3) << 8) | u8(b, i + 4); i += 5; }
            else if (b0 == 30) { i++; while (i < top[1]) { int x = u8(b, i++); if ((x & 0x0f) == 0x0f || (x >> 4) == 0x0f) break; } v = 0; }
            else if (b0 <= 246) { v = b0 - 139; i++; }
            else if (b0 <= 250) { v = (b0 - 247) * 256 + u8(b, i + 1) + 108; i += 2; }
            else { v = -(b0 - 251) * 256 - u8(b, i + 1) - 108; i += 2; }
            if (n < ops.length) ops[n++] = v;
        }
        if (charsetAt <= 2 || charStrings <= 0) return null;   // 0 to 2 are the standard charsets, without names of their own
        int glyphs = u16(b, cff + charStrings);
        HashMap<String, Integer> out = new HashMap<>();
        int c = cff + charsetAt, format = u8(b, c++);
        for (int gid = 1; gid < glyphs; ) {
            if (format == 0) { name(b, strings, u16(b, c), gid++, out); c += 2; }
            else {
                int sid = u16(b, c), left = format == 1 ? u8(b, c + 2) : u16(b, c + 2);
                c += format == 1 ? 3 : 4;
                for (int k = 0; k <= left && gid < glyphs; k++) name(b, strings, sid + k, gid++, out);
            }
        }
        return out;
    }
    private static void name(byte[] b, int strings, int sid, int gid, HashMap<String, Integer> out) {
        if (sid < 391) return;
        int[] s = item(b, strings, sid - 391);
        if (s != null) out.put(new String(b, s[0], s[1] - s[0], StandardCharsets.ISO_8859_1), gid);
    }
    /** Where the table `tag` starts, or -1. */
    private static int table(byte[] b, String tag) {
        int n = u16(b, 4);
        for (int i = 0; i < n; i++) {
            int e = 12 + 16 * i;
            if (new String(b, e, 4, StandardCharsets.ISO_8859_1).equals(tag)) return (int) u32(b, e + 8);
        }
        return -1;
    }
    /** The start and end of item `k` of the INDEX at `at`, or null. */
    private static int[] item(byte[] b, int at, int k) {
        int count = u16(b, at);
        if (k < 0 || k >= count) return null;
        int size = u8(b, at + 2), offs = at + 3, data = offs + (count + 1) * size - 1;
        return new int[] {data + off(b, offs + k * size, size), data + off(b, offs + (k + 1) * size, size)};
    }
    private static int[] first(byte[] b, int at) { return item(b, at, 0); }
    /** Past the INDEX at `at`. */
    private static int skip(byte[] b, int at) {
        int count = u16(b, at);
        if (count == 0) return at + 2;
        int size = u8(b, at + 2), offs = at + 3;
        return offs + (count + 1) * size - 1 + off(b, offs + count * size, size);
    }
    private static int off(byte[] b, int at, int size) { int v = 0; for (int i = 0; i < size; i++) v = (v << 8) | u8(b, at + i); return v; }
    private static int u8(byte[] b, int at) { return b[at] & 0xff; }
    private static int u16(byte[] b, int at) { return (u8(b, at) << 8) | u8(b, at + 1); }
    private static long u32(byte[] b, int at) { return ((long) u16(b, at) << 16) | u16(b, at + 2); }
    private static byte[] read(InputStream in) throws java.io.IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] chunk = new byte[65536];
        for (int n; (n = in.read(chunk)) > 0; ) out.write(chunk, 0, n);
        return out.toByteArray();
    }
}
