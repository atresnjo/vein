package io.github.atresnjo.vein;

import java.nio.charset.StandardCharsets;

/**
 * The code editor's copy of its text, as facet 540 brings it: UTF-8, whole or by its changes, each with its revision.
 * Places are bytes; Android's text counts UTF-16 units, so how many units come before each block of 4096 bytes is
 * counted as far as it was asked for.
 */
final class VeinCodeText {
    private static final int BLOCK = 4096;

    byte[] bytes = new byte[0];
    int length;
    int rev;
    /** The whole text came, and Blood is to hear which revision it is; changes were missed and it is to send all. */
    boolean got, lost;
    private int[] blocks = new int[] {0};
    private int counted = 1;

    /** Facet 540: the revision, whether the whole text follows, then it or the changes. Answers whether it changed. */
    boolean mirror(VeinRich.In r) {
        int now = r.u32();
        if (r.flag()) {
            if (now == rev && got) return false;
            byte[] all = r.blob();
            bytes = all;
            length = all.length;
            counted = 1;
            rev = now;
            got = true;
            lost = false;
            return true;
        }
        int n = r.u32();
        boolean changed = false;
        while (n-- > 0 && r.more()) {
            int piece = r.u32(), at = r.u32(), gone = r.u32();
            byte[] with = r.blob();
            if (Integer.compareUnsigned(piece, rev) <= 0) continue;
            if (piece != rev + 1 || at < 0 || gone < 0 || (long) at + gone > length) break;
            replace(at, gone, with);
            counted = Math.max(1, Math.min(counted, at / BLOCK + 1));
            rev = piece;
            changed = true;
        }
        lost = rev != now;
        return changed;
    }

    private void replace(int at, int gone, byte[] with) {
        int grown = length - gone + with.length;
        if (grown > bytes.length || bytes.length > grown * 4 + 4096) {
            byte[] b = new byte[Math.max(grown + grown / 2, 64)];
            System.arraycopy(bytes, 0, b, 0, at);
            System.arraycopy(with, 0, b, at, with.length);
            System.arraycopy(bytes, at + gone, b, at + with.length, length - at - gone);
            bytes = b;
        } else {
            System.arraycopy(bytes, at + gone, bytes, at + with.length, length - at - gone);
            System.arraycopy(with, 0, bytes, at, with.length);
        }
        length = grown;
    }

    private int count(int from, int to) {
        int n = 0;
        for (int i = from; i < to; i++) {
            int c = bytes[i] & 0xFF;
            if ((c & 0xC0) != 0x80) n++;
            if (c >= 0xF0) n++;
        }
        return n;
    }
    /** Counts on until the start of block `n` is known, or until `units` are passed. */
    private void countTo(int n, long units) {
        if (blocks.length < counted + 1) { int[] b = new int[Math.max(counted * 2, 8)]; System.arraycopy(blocks, 0, b, 0, counted); blocks = b; }
        int sum = blocks[counted - 1];
        while (counted <= n && (long) counted * BLOCK <= length && sum <= units) {
            sum += count((counted - 1) * BLOCK, counted * BLOCK);
            if (blocks.length <= counted) { int[] b = new int[blocks.length * 2]; System.arraycopy(blocks, 0, b, 0, counted); blocks = b; }
            blocks[counted++] = sum;
        }
    }
    /** The UTF-16 units before byte `place`. */
    int unitsAt(int place) {
        int at = Math.max(0, Math.min(place, length));
        int block = at / BLOCK;
        countTo(block, Long.MAX_VALUE);
        return blocks[Math.min(block, counted - 1)] + count(Math.min(block, counted - 1) * BLOCK, at);
    }
    /** The byte where `units` UTF-16 units have gone by. */
    int byteAt(int units) {
        countTo(Integer.MAX_VALUE - 1, units);
        int lo = 0, hi = counted;
        while (lo + 1 < hi) { int mid = (lo + hi) >>> 1; if (blocks[mid] <= units) lo = mid; else hi = mid; }
        int n = blocks[lo];
        int i = lo * BLOCK;
        // A block may start inside a character that the one before counted.
        while (i < length && (bytes[i] & 0xC0) == 0x80) i++;
        while (i < length && n < units) {
            n += (bytes[i] & 0xFF) >= 0xF0 ? 2 : 1;
            i++;
            while (i < length && (bytes[i] & 0xC0) == 0x80) i++;
        }
        return i;
    }
    int units() { return unitsAt(length); }

    String text(int at, int to) {
        int a = Math.max(0, Math.min(at, length)), b = Math.max(a, Math.min(to, length));
        return new String(bytes, a, b - a, StandardCharsets.UTF_8);
    }
    /** The line of a place, from 0. */
    int lineOf(int at) {
        int n = 0;
        for (int i = 0, end = Math.min(at, length); i < end; i++) if (bytes[i] == '\n') n++;
        return n;
    }
    /** Where line `line` (from 0) starts. */
    int lineAt(int line) {
        int at = 0;
        while (line > 0 && at < length) {
            int next = at;
            while (next < length && bytes[next] != '\n') next++;
            if (next == length) return length;
            at = next + 1;
            line--;
        }
        return at;
    }
    /** How many bytes the character that begins at `at` has, or the one that ends there when `back`. */
    int step(int at, boolean back) {
        if (back) {
            if (at <= 0) return 0;
            int i = at - 1;
            while (i > 0 && (bytes[i] & 0xC0) == 0x80) i--;
            return at - i;
        }
        if (at >= length) return 0;
        int i = at + 1;
        while (i < length && (bytes[i] & 0xC0) == 0x80) i++;
        return i - at;
    }
}
