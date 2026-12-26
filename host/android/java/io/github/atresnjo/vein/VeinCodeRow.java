package io.github.atresnjo.vein;

import android.text.TextPaint;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;

/**
 * A row of the code editor as Blood describes it (base/code_view.blood, `Code.draw_row`): which one, its line and first
 * byte, what it shows, its runs of color and face, the labels and ghosts put in it, and the boxes on it; and how it is
 * laid out, in points: where each UTF-16 unit of what it shows begins. Rows that look the same keep their layout, so
 * the bytes that describe its look are its key.
 */
final class VeinCodeRow {
    static final int ROW_ACTIVE = 1, ROW_FOLDS = 2, ROW_FOLDED = 4, ROW_DOTS = 8;
    static final int RUN_UNDER = 4, RUN_THROUGH = 8;

    /** The bytes of its look, for finding a row that looks the same. */
    static final class Key {
        final byte[] b; final int hash;
        Key(byte[] b) { this.b = b; hash = Arrays.hashCode(b); }
        @Override public int hashCode() { return hash; }
        @Override public boolean equals(Object o) { return o instanceof Key && ((Key) o).hash == hash && Arrays.equals(((Key) o).b, b); }
    }

    final Key key;
    int row, line, at, number;
    final int flags, guides, behind, length;
    final float x, high;
    final int[] bars;
    final byte[] shownBytes;
    final String shown;
    /** Six numbers each: at, length, place, stands, kind, bg. */
    final int[] inserts;
    /** Four each: at, length, colors (text | behind << 16), flags (style | face << 8). */
    final int[] runs;
    /** Three each: at, to, kind. */
    final int[] boxes;

    /** Where the row starts in the text, and where its letters stand in it. */
    float y, base, end;
    int units;
    /** For each byte shown its unit; null when they are the same. */
    private int[] map;
    /** Where each unit begins; one more for the end. */
    float[] xs = new float[1];
    /** Pieces of one look between tabs: from and to in units, face index * 4 + style, the color's number. */
    int[] pieces = new int[0];
    int pieceCount;

    VeinCodeRow(byte[] body) {
        key = new Key(body);
        VeinRich.In r = new VeinRich.In(body);
        flags = r.u32();
        x = r.f32();
        high = r.f32();
        guides = r.u32();
        behind = r.u32();
        int n = r.u32();
        if (n < 0 || n > r.left() / 4) n = 0;
        bars = new int[n];
        for (int i = 0; i < n; i++) bars[i] = r.u32();
        length = r.u32();
        shownBytes = r.blob();
        shown = new String(shownBytes, StandardCharsets.UTF_8);
        inserts = list(r, 6);
        runs = list(r, 4);
        boxes = list(r, 3);
    }
    private static int[] list(VeinRich.In r, int each) {
        int n = r.u32();
        if (n < 0 || n > r.left() / (each * 4)) n = 0;
        int[] out = new int[n * each];
        for (int i = 0; i < out.length; i++) out[i] = r.u32();
        return out;
    }

    int insertCount() { return inserts.length / 6; }
    int runCount() { return runs.length / 4; }
    int boxCount() { return boxes.length / 3; }

    /** The unit of byte `b` of what is shown. */
    int unit(int b) {
        int byteAt = Math.max(0, Math.min(b, shownBytes.length));
        int u = map == null ? byteAt : map[byteAt];
        return Math.min(u, units);
    }

    /**
     * Lays out the letters: `faces` has the editor's first; `stops` is how wide a tab is, and `from` where the row starts
     * among the stops.
     */
    void lay(ArrayList<VeinCodeFace> faces, float stops, float from) {
        int nb = shownBytes.length;
        // The units of each byte, as a String of these bytes has them.
        int n = 0;
        boolean same = true;
        int[] m = new int[nb + 1];
        for (int i = 0; i < nb; i++) {
            int c = shownBytes[i] & 0xFF;
            if (i > 0 && (c & 0xC0) == 0x80) { m[i] = m[i - 1]; same = false; continue; }
            m[i] = n;
            n += c >= 0xF0 ? 2 : 1;
        }
        m[nb] = n;
        units = shown.length();
        map = same && n == nb ? null : m;
        if (map != null) for (int i = 0; i <= nb; i++) map[i] = Math.min(map[i], units);

        VeinCodeFace plain = faces.get(0);
        float ascent = plain.ascent, descent = plain.descent;
        // The face and color of each unit.
        int[] look = new int[units], tint = new int[units];
        for (int i = 0; i < runCount(); i++) {
            int a = unit(runs[i * 4]), b = unit(runs[i * 4] + runs[i * 4 + 1]);
            if (b <= a) continue;
            int face = Math.min(runs[i * 4 + 3] >>> 8, faces.size() - 1);
            VeinCodeFace f = faces.get(face);
            ascent = Math.max(ascent, f.ascent);
            descent = Math.max(descent, f.descent);
            int l = face * 4 + (runs[i * 4 + 3] & 3), t = runs[i * 4 + 2] & 0xFFFF;
            for (int u = a; u < b; u++) { look[u] = l; tint[u] = t; }
        }
        base = Math.round((high - ascent - descent) / 2 + ascent);
        xs = new float[units + 1];
        int[] ps = new int[16];
        int count = 0;
        float at = 0;
        float[] widths = new float[Math.max(units, 1)];
        int u = 0;
        while (u < units) {
            char c = shown.charAt(u);
            if (c == '\t') {
                float next = stops > 0 ? (float) ((Math.floor((from + at) / stops + 0.001) + 1) * stops - from) : at + plain.space;
                xs[u] = at;
                at = next;
                u++;
                continue;
            }
            int e = u + 1;
            while (e < units && shown.charAt(e) != '\t' && look[e] == look[u] && tint[e] == tint[u]) e++;
            TextPaint p = faces.get(look[u] >> 2).paint(look[u] & 3);
            p.getTextWidths(shown, u, e, widths);
            if (count * 4 + 4 > ps.length) ps = Arrays.copyOf(ps, ps.length * 2);
            ps[count * 4] = u; ps[count * 4 + 1] = e; ps[count * 4 + 2] = look[u]; ps[count * 4 + 3] = tint[u];
            count++;
            for (int k = u; k < e; k++) { xs[k] = at; at += widths[k - u]; }
            u = e;
        }
        xs[units] = at;
        end = at;
        pieces = ps;
        pieceCount = count;
    }

    float xOfUnit(int u) { return xs[Math.max(0, Math.min(u, units))]; }
    /** The unit nearest to `x`, never inside a pair of surrogates. */
    int unitAt(float x) {
        if (x >= end) return units;
        if (x <= 0) return 0;
        int lo = 0, hi = units;
        while (lo + 1 < hi) { int mid = (lo + hi) >>> 1; if (xs[mid] <= x) lo = mid; else hi = mid; }
        int u = x - xs[lo] < xs[hi] - x ? lo : hi;
        if (u > 0 && u < units && Character.isLowSurrogate(shown.charAt(u))) u = x - xs[u - 1] < xs[Math.min(u + 1, units)] - x ? u - 1 : u + 1;
        return Math.min(u, units);
    }
    /** Where byte `place` of the row is among the bytes shown: past labels, and before a ghost at it. */
    int shownAt(int place) {
        long by = 0;
        for (int i = 0; i < insertCount(); i++) {
            int kat = inserts[i * 6], klen = inserts[i * 6 + 1], kplace = inserts[i * 6 + 2], kstands = inserts[i * 6 + 3];
            if (place <= kplace) break;
            if (place < kplace + kstands) return kat;
            by += (long) klen - kstands;
        }
        return (int) Math.max(0, Math.min(place + by, shownBytes.length));
    }
    /** The byte of the row that byte `b` shown stands for. */
    int placeOf(int b) {
        long by = 0;
        for (int i = 0; i < insertCount(); i++) {
            int kat = inserts[i * 6], klen = inserts[i * 6 + 1], kplace = inserts[i * 6 + 2], kstands = inserts[i * 6 + 3];
            if (b <= kat) break;
            if (b < kat + klen) return kplace + (b - kat < klen / 2 ? 0 : kstands);
            by += (long) klen - kstands;
        }
        return (int) Math.max(0, Math.min(b - by, length));
    }
    float xOfPlace(int place) { return xOfUnit(unit(shownAt(place))); }
    int placeAtX(float x) {
        int u = unitAt(x);
        int b = u;
        if (map != null) { b = 0; while (b < shownBytes.length && map[b] < u) b++; }
        return placeOf(b);
    }
}
