package io.github.atresnjo.vein;

import android.content.Context;
import android.content.res.Configuration;
import android.view.View;
import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/**
 * What the rich text editor, the code editor, the terminal and the rest of part A9 share: the colors of the app,
 * reading and writing Vein's bytes, and telling the app what happened.
 */
final class VeinRich {
    private VeinRich() {}

    static final int EV_CUSTOM = 16;
    /** `ON_FOCUS`: b is 1 when the view took the focus, 0 when it lost it. */
    static final int ON_FOCUS = 1;

    /**
     * A color of the app, a pair of `vein.Color`'s light and dark words, as `0xAARRGGBB` for the look the app has
     * now: the system's colors (the user's own where Android has them) and mixed ones resolved, clear staying 0. A3's
     * `VeinDraw` asks Blood and keeps the answers until the look changes. Ask again when you draw.
     */
    static int color(int light, int dark) { return VeinDraw.argb(light, dark); }

    /** Whether the app shows its dark look, as the activity tells Blood. */
    static boolean dark(Context c) {
        boolean night = (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
        return VeinSystemApp.dark(c, night);
    }

    /** `EV_CUSTOM` of a node: `code` is the `ON_*` of what happened. */
    static void emit(View node, int code, float b, byte[] body) { Vein.event(node, EV_CUSTOM, code, b, body); }
    static void emit(View node, int code, float b) { emit(node, code, b, null); }

    static float density() { return Vein.density; }

    /** A pair of colors, `vein.Color`, kept as Blood wrote it, resolved when it is drawn. */
    static final class Pair {
        int light, dark;
        Pair() {}
        Pair(int light, int dark) { this.light = light; this.dark = dark; }
        boolean clear() { return light == 0 && dark == 0; }
        int argb() { return clear() ? 0 : color(light, dark); }
        boolean same(Pair o) { return o != null && o.light == light && o.dark == dark; }
    }

    /** Reads the fields of Vein's bytes as vein/facet.blood writes them: little-endian words, texts with their length padded to four. Zero past the end. */
    static final class In {
        final ByteBuffer b;
        In(byte[] bytes) { b = ByteBuffer.wrap(bytes == null ? new byte[0] : bytes).order(ByteOrder.LITTLE_ENDIAN); }
        In(byte[] bytes, int from, int to) { b = ByteBuffer.wrap(bytes, from, Math.max(0, to - from)).slice().order(ByteOrder.LITTLE_ENDIAN); }
        boolean more() { return b.remaining() > 0; }
        int left() { return b.remaining(); }
        int at() { return b.position(); }
        void at(int p) { b.position(Math.max(0, Math.min(p, b.limit()))); }
        void skip(int n) { at(b.position() + n); }
        int u32() { if (b.remaining() >= 4) return b.getInt(); end(); return 0; }
        long u64() { if (b.remaining() >= 8) return b.getLong(); end(); return 0; }
        float f32() { if (b.remaining() >= 4) return b.getFloat(); end(); return 0; }
        private void end() { b.position(b.limit()); }
        boolean flag() { return u32() != 0; }
        Pair color() { int l = u32(); return new Pair(l, u32()); }
        /** A length and that many bytes, padded to four. */
        byte[] blob() {
            int n = u32();
            if (n < 0 || n > b.remaining()) { at(b.limit()); return new byte[0]; }
            byte[] out = new byte[n];
            b.get(out);
            skip((4 - n % 4) % 4);
            return out;
        }
        String str() { return new String(blob(), StandardCharsets.UTF_8); }
    }

    /** Writes fields as `In` reads them. */
    static final class Out {
        private final ByteArrayOutputStream o = new ByteArrayOutputStream();
        private final byte[] w = new byte[4];
        Out u32(int v) { w[0] = (byte) v; w[1] = (byte) (v >> 8); w[2] = (byte) (v >> 16); w[3] = (byte) (v >> 24); o.write(w, 0, 4); return this; }
        Out f32(float v) { return u32(Float.floatToRawIntBits(v)); }
        Out flag(boolean v) { return u32(v ? 1 : 0); }
        Out raw(byte[] b) { o.write(b, 0, b.length); return this; }
        Out blob(byte[] b) { u32(b.length); o.write(b, 0, b.length); for (int i = b.length % 4; i != 0 && i < 4; i++) o.write(0); return this; }
        Out str(String s) { return blob(s == null ? new byte[0] : s.getBytes(StandardCharsets.UTF_8)); }
        int size() { return o.size(); }
        byte[] bytes() { return o.toByteArray(); }
    }

    static byte[] utf8(String s) { return s == null ? new byte[0] : s.getBytes(StandardCharsets.UTF_8); }
    static String words(byte[] b) { return b == null ? "" : new String(b, StandardCharsets.UTF_8); }
}
