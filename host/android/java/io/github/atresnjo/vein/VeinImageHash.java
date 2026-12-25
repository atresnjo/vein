package io.github.atresnjo.vein;

import android.graphics.Bitmap;
import android.util.Base64;
import java.util.ArrayList;

/**
 * Placeholders drawn from a few bytes: ThumbHash (evanw.github.io/thumbhash, by Evan Wallace, MIT) and BlurHash
 * (blurha.sh, by Wolt, MIT), as host/shared/image_hash.blood draws them. Any thread. Null for what is none.
 */
final class VeinImageHash {
    private VeinImageHash() {}

    private static int unit(double v) { return (int) Math.max(0, Math.min(255, 255 * v)); }
    /** One channel's factors, four bits each; `index` is where the next begins. */
    private static double[] channel(byte[] h, int start, int[] index, int nx, int ny, double scale) {
        ArrayList<Double> out = new ArrayList<>();
        for (int cy = 0; cy < ny; cy++)
            for (int cx = cy > 0 ? 0 : 1; cx * ny < nx * (ny - cy); cx++) {
                int i = start + (index[0] >> 1);
                int nibble = i < h.length ? (h[i] & 0xff) >> ((index[0] & 1) << 2) & 15 : 0;
                index[0]++;
                out.add((nibble / 7.5 - 1) * scale);
            }
        double[] all = new double[out.size()];
        for (int i = 0; i < all.length; i++) all[i] = out.get(i);
        return all;
    }
    static Bitmap thumb(String text) {
        byte[] h = Base64.decode(text.replace('-', '+').replace('_', '/'), Base64.DEFAULT);
        if (h.length < 5) return null;
        int h24 = (h[0] & 0xff) | (h[1] & 0xff) << 8 | (h[2] & 0xff) << 16, h16 = (h[3] & 0xff) | (h[4] & 0xff) << 8;
        double ldc = (h24 & 63) / 63.0, pdc = (h24 >> 6 & 63) / 31.5 - 1, qdc = (h24 >> 12 & 63) / 31.5 - 1;
        double lscale = (h24 >> 18 & 31) / 31.0, pscale = (h16 >> 3 & 63) / 63.0, qscale = (h16 >> 9 & 63) / 63.0;
        boolean alpha = h24 >> 23 != 0, wide = h16 >> 15 != 0;
        int lx = Math.max(3, wide ? (alpha ? 5 : 7) : h16 & 7), ly = Math.max(3, wide ? h16 & 7 : (alpha ? 5 : 7));
        if (alpha && h.length < 6) return null;
        double adc = alpha ? (h[5] & 15) / 15.0 : 1, ascale = alpha ? (h[5] >> 4 & 15) / 15.0 : 0;
        int start = alpha ? 6 : 5;
        int[] index = {0};
        double[] lac = channel(h, start, index, lx, ly, lscale), pac = channel(h, start, index, 3, 3, pscale * 1.25), qac = channel(h, start, index, 3, 3, qscale * 1.25);
        double[] aac = alpha ? channel(h, start, index, 5, 5, ascale) : new double[0];
        double ratio = (double) lx / ly;
        int w = (int) Math.round(ratio > 1 ? 32 : 32 * ratio), ht = (int) Math.round(ratio > 1 ? 32 / ratio : 32);
        int[] px = new int[w * ht];
        double[] fx = new double[8], fy = new double[8];
        for (int y = 0; y < ht; y++)
            for (int x = 0; x < w; x++) {
                double l = ldc, p = pdc, q = qdc, a = adc;
                for (int cx = 0; cx < Math.max(lx, alpha ? 5 : 3); cx++) fx[cx] = Math.cos(Math.PI / w * (x + 0.5) * cx);
                for (int cy = 0; cy < Math.max(ly, alpha ? 5 : 3); cy++) fy[cy] = Math.cos(Math.PI / ht * (y + 0.5) * cy);
                int j = 0;
                for (int cy = 0; cy < ly; cy++) for (int cx = cy > 0 ? 0 : 1; cx * ly < lx * (ly - cy); cx++, j++) l += lac[j] * fx[cx] * fy[cy] * 2;
                j = 0;
                for (int cy = 0; cy < 3; cy++) for (int cx = cy > 0 ? 0 : 1; cx < 3 - cy; cx++, j++) { double f = fx[cx] * fy[cy] * 2; p += pac[j] * f; q += qac[j] * f; }
                j = 0;
                if (alpha) for (int cy = 0; cy < 5; cy++) for (int cx = cy > 0 ? 0 : 1; cx < 5 - cy; cx++, j++) a += aac[j] * fx[cx] * fy[cy] * 2;
                double b = l - 2.0 / 3 * p, r = (3 * l - b + q) / 2, g = r - q;
                px[y * w + x] = unit(a) << 24 | unit(r) << 16 | unit(g) << 8 | unit(b);
            }
        return Bitmap.createBitmap(px, w, ht, Bitmap.Config.ARGB_8888);
    }

    private static final String CHARS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz#$%*+,-.:;=?@[]^_{|}~";
    private static int digits(String s, int from, int to) {
        int v = 0;
        for (int i = from; i < to; i++) { int k = CHARS.indexOf(s.charAt(i)); if (k < 0) throw new IllegalArgumentException("not a BlurHash"); v = v * 83 + k; }
        return v;
    }
    private static double linear(int c) { double v = c / 255.0; return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); }
    private static int gamma(double x) { double v = Math.max(0, Math.min(1, x)); return (int) Math.round((v <= 0.0031308 ? v * 12.92 : 1.055 * Math.pow(v, 1 / 2.4) - 0.055) * 255); }
    private static double signed(double v) { return Math.copySign(v * v, v); }
    static Bitmap blur(String s) {
        if (s.length() < 6) return null;
        int size = digits(s, 0, 1), nx = size % 9 + 1, ny = size / 9 + 1;
        if (s.length() != 4 + 2 * nx * ny) return null;
        double max = (digits(s, 1, 2) + 1) / 166.0;
        double[][] colors = new double[nx * ny][];
        int dc = digits(s, 2, 6);
        colors[0] = new double[] {linear(dc >> 16 & 255), linear(dc >> 8 & 255), linear(dc & 255)};
        for (int i = 1; i < colors.length; i++) {
            int v = digits(s, 4 + i * 2, 6 + i * 2);
            colors[i] = new double[] {signed((v / 361 - 9) / 9.0) * max, signed((v / 19 % 19 - 9) / 9.0) * max, signed((v % 19 - 9) / 9.0) * max};
        }
        int n = 32;
        int[] px = new int[n * n];
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                double r = 0, g = 0, b = 0;
                for (int j = 0; j < ny; j++)
                    for (int i = 0; i < nx; i++) {
                        double f = Math.cos(Math.PI * x * i / n) * Math.cos(Math.PI * y * j / n);
                        double[] c = colors[i + j * nx];
                        r += c[0] * f; g += c[1] * f; b += c[2] * f;
                    }
                px[y * n + x] = 0xFF000000 | gamma(r) << 16 | gamma(g) << 8 | gamma(b);
            }
        return Bitmap.createBitmap(px, n, n, Bitmap.Config.ARGB_8888);
    }
}
