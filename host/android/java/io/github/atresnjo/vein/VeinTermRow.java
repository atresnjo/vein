package io.github.atresnjo.vein;

import java.nio.charset.StandardCharsets;

/**
 * A row of a terminal as base/term_view.blood's `TermRow.write` describes it: runs of cells that look the same, its
 * text without the blanks at its end, and, when a cell is not one ASCII character, for each character twice its UTF-16
 * units and one more when it is wide.
 */
final class VeinTermRow {
    static final int BOLD = 1, DIM = 2, ITALIC = 4, UNDER = 8, INVERSE = 16, HIDDEN = 32, STRIKE = 64;

    /** Five words for each run: its first column, how many cells, the colors of its text and behind it, its style. */
    final int[] runs;
    final int count;
    final String text;
    /** Null when every cell is one ASCII character. */
    final byte[] units;
    /** As Blood wrote it: a row that is the same keeps what was made of it. */
    final byte[] body;

    VeinTermRow(byte[] body) {
        this.body = body;
        VeinRich.In in = new VeinRich.In(body);
        int n = in.u32();
        if (n < 0 || n > in.left() / 20) n = 0;
        count = n;
        runs = new int[n * 5];
        for (int i = 0; i < n * 5; i++) runs[i] = in.u32();
        text = new String(in.blob(), StandardCharsets.UTF_8);
        units = in.flag() ? null : in.blob();
    }

    int at(int run) { return runs[run * 5]; }
    int cells(int run) { return runs[run * 5 + 1]; }
    int fg(int run) { return runs[run * 5 + 2]; }
    int bg(int run) { return runs[run * 5 + 3]; }
    int style(int run) { return runs[run * 5 + 4]; }
    int unit(int i) { return units[i] & 0xFF; }

    /** How many UTF-16 units are before a column. */
    int unitsAt(int col) {
        if (units == null) return Math.min(Math.max(col, 0), text.length());
        int n = 0, x = 0, i = 0;
        while (i < units.length && x < col) { int u = unit(i); n += u >> 1; x += 1 + (u & 1); i++; }
        return Math.min(n, text.length());
    }
    /** The column a unit is in. */
    int colAt(int unit) {
        if (units == null) return Math.min(Math.max(unit, 0), text.length());
        int n = 0, x = 0;
        for (int i = 0; i < units.length; i++) { int u = unit(i); n += u >> 1; if (n > unit) break; x += 1 + (u & 1); }
        return x;
    }
    /** How many cells the character at a column has. */
    int wide(int col) {
        if (units == null) return 1;
        int x = 0;
        for (int i = 0; i < units.length && x <= col; i++) {
            int w = 1 + (unit(i) & 1);
            if (x == col) return w;
            x += w;
        }
        return 1;
    }
}
