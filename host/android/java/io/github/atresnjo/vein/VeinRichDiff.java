package io.github.atresnjo.vein;

import android.text.TextPaint;
import java.util.HashSet;

/**
 * The diff view's column (base/diff_view.blood): source `diff.advance` measures the advance of `0` in the font the view
 * counts columns in, as the code it shows is monospaced, and answers 6603 with it in points.
 */
final class VeinRichDiff {
    private VeinRichDiff() {}

    static final int ON_ADVANCE = 6603;
    private static final HashSet<Integer> live = new HashSet<>();

    /** The advance of `0`, in points, at `size` points in the first of `families`: the system's font for code for none or `monospace`. */
    static float advance(float size, String families) {
        String first = families == null ? "" : families.split(",", -1)[0].trim();
        first = first.replaceAll("^['\"]+|['\"]+$", "");
        boolean system = first.isEmpty() || first.equals("monospace") || first.equals("ui-monospace");
        TextPaint p = new TextPaint(TextPaint.ANTI_ALIAS_FLAG);
        float d = VeinRich.density();
        p.setTextSize(Math.max(1, size) * d);
        p.setTypeface(VeinTextFonts.face(system ? "" : first, 400, false, system));
        return p.measureText("0") / d;
    }

    /** The source starts: answered once, after the batch that started it. */
    static void start(int slot, float size, String families) {
        live.add(slot);
        final float w = advance(size, families);
        long ticket = Vein.ticket(slot);
        Vein.main.post(() -> { if (live.contains(slot)) Vein.later(ticket, VeinRich.EV_CUSTOM, ON_ADVANCE, w, null); });
    }
    static void stop(int slot) { live.remove(slot); }
}
