// Adapted from other work and changed; see THIRD_PARTY.md.
package io.github.atresnjo.vein;

import android.graphics.Bitmap;

/** Blurs a picture: a stack blur, close to a Gaussian one. Any thread. */
final class VeinImageBlur {
    private VeinImageBlur() {}

    /** `from` blurred by `radius` pixels, a new bitmap. */
    static Bitmap blurred(Bitmap from, int radius) {
        // A wide blur of fewer pixels looks the same and costs far less.
        int shrink = Math.max(1, Math.min(radius / 12, 8));
        int w = Math.max(1, from.getWidth() / shrink), h = Math.max(1, from.getHeight() / shrink);
        Bitmap out = shrink > 1 ? Bitmap.createScaledBitmap(from, w, h, true) : from;
        out = out.copy(Bitmap.Config.ARGB_8888, true);
        int r = Math.max(1, Math.min(254, radius / shrink));
        int[] px = new int[w * h];
        out.getPixels(px, 0, w, 0, 0, w, h);
        // Mixed with their alpha, so that what is clear lends no color.
        for (int i = 0; i < px.length; i++) { int c = px[i], a = c >>> 24; if (a < 255) px[i] = a << 24 | (c >> 16 & 255) * a / 255 << 16 | (c >> 8 & 255) * a / 255 << 8 | (c & 255) * a / 255; }
        int[] stack = new int[(2 * r + 1) * 4];
        for (int y = 0; y < h; y++) line(px, y * w, 1, w, r, stack);
        for (int x = 0; x < w; x++) line(px, x, w, h, r, stack);
        for (int i = 0; i < px.length; i++) { int c = px[i], a = c >>> 24; if (a > 0 && a < 255) px[i] = a << 24 | Math.min(255, (c >> 16 & 255) * 255 / a) << 16 | Math.min(255, (c >> 8 & 255) * 255 / a) << 8 | Math.min(255, (c & 255) * 255 / a); }
        out.setPixels(px, 0, w, 0, 0, w, h);
        return out;
    }
    /** One pass over `count` pixels from `start`, `step` apart. */
    private static void line(int[] px, int start, int step, int count, int radius, int[] stack) {
        int div = 2 * radius + 1, last = count - 1;
        long[] sum = new long[4], in = new long[4], out = new long[4];
        for (int i = 0; i <= radius; i++) {
            int p = px[start];
            for (int c = 0; c < 4; c++) { int v = p >>> (24 - c * 8) & 0xff; stack[i * 4 + c] = v; sum[c] += (long) v * (i + 1); out[c] += v; }
        }
        for (int i = 1; i <= radius; i++) {
            int p = px[start + Math.min(i, last) * step];
            for (int c = 0; c < 4; c++) { int v = p >>> (24 - c * 8) & 0xff; stack[(i + radius) * 4 + c] = v; sum[c] += (long) v * (radius + 1 - i); in[c] += v; }
        }
        long weight = (long) (radius + 1) * (radius + 1);
        int sp = radius;
        for (int x = 0; x < count; x++) {
            int value = 0;
            for (int c = 0; c < 4; c++) { value |= (int) (sum[c] / weight) << (24 - c * 8); sum[c] -= out[c]; }
            int coming = px[start + Math.min(x + radius + 1, last) * step];
            px[start + x * step] = value;
            int slot = (sp + div - radius) % div;
            for (int c = 0; c < 4; c++) {
                int v = coming >>> (24 - c * 8) & 0xff;
                out[c] -= stack[slot * 4 + c];
                stack[slot * 4 + c] = v;
                in[c] += v;
                sum[c] += in[c];
            }
            sp = (sp + 1) % div;
            for (int c = 0; c < 4; c++) { out[c] += stack[sp * 4 + c]; in[c] -= stack[sp * 4 + c]; }
        }
    }
}
