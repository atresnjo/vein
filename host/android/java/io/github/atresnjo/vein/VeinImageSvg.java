package io.github.atresnjo.vein;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.util.Base64;
import android.util.Xml;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Locale;
import org.xmlpull.v1.XmlPullParser;

/**
 * SVG pictures, because Android has no way of its own to read one: read once into nodes and drawn at the size asked for,
 * as host/ios/svg.blood does for the iPhone. Read: paths and shapes, groups, `use` and `symbol`, nested `svg`, simple style
 * sheets, gradients, patterns, clip paths, masks, text in plain lines and inline pictures. Left out, and said in the log:
 * filters and markers. Nothing a file names outside is loaded, and how much one may draw is bounded. Any thread.
 */
final class VeinImageSvg {
    private static final int MOST_NODES = 200000, MOST_DEEP = 100, MOST_VISITS = 400000;

    float width, height;
    private Node root;
    private final HashMap<String, Node> ids = new HashMap<>();
    private int visits;

    private static final class Node {
        String tag, words = "";
        Node up;
        final HashMap<String, String> at = new HashMap<>();
        final ArrayList<Node> kids = new ArrayList<>();
        String get(String k) { return at.get(k); }
        String get(String k, String none) { String v = at.get(k); return v == null ? none : v; }
    }

    // ---- Reading

    static VeinImageSvg read(byte[] bytes) throws IOException {
        VeinImageSvg s = new VeinImageSvg();
        StringBuilder sheets = new StringBuilder();
        try {
            XmlPullParser p = Xml.newPullParser();
            p.setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, false);
            p.setInput(new ByteArrayInputStream(bytes), null);
            Node open = null;
            int count = 0;
            for (int e = p.getEventType(); e != XmlPullParser.END_DOCUMENT; ) {
                if (e == XmlPullParser.START_TAG) {
                    if (++count > MOST_NODES) throw new IOException("The SVG has too many parts.");
                    Node n = new Node();
                    n.tag = local(p.getName());
                    n.up = open;
                    for (int i = 0; i < p.getAttributeCount(); i++) n.at.put(local(p.getAttributeName(i)), p.getAttributeValue(i));
                    if (open != null) open.kids.add(n); else if (s.root == null) s.root = n;
                    String id = n.get("id");
                    if (id != null && !s.ids.containsKey(id)) s.ids.put(id, n);
                    open = n;
                } else if (e == XmlPullParser.TEXT && open != null) {
                    if (open.tag.equals("style")) sheets.append(p.getText());
                    else if (open.tag.equals("text") || open.tag.equals("tspan") || open.tag.equals("a")) { Node t = new Node(); t.tag = "#"; t.words = p.getText(); t.up = open; open.kids.add(t); }
                } else if (e == XmlPullParser.END_TAG && open != null) open = open.up;
                try { e = p.next(); } catch (org.xmlpull.v1.XmlPullParserException wrong) {
                    if (s.root == null) throw wrong;
                    break; // drawn up to there
                }
            }
        } catch (org.xmlpull.v1.XmlPullParserException e) { throw new IOException("The SVG cannot be read."); }
        if (s.root == null || !s.root.tag.equals("svg")) throw new IOException("The SVG cannot be read.");
        s.dress(sheets.toString());
        float[] box = numbers(s.root.get("viewBox"), 4);
        s.width = length(s.root.get("width"), box.length == 4 ? box[2] : 300, 16, 0);
        s.height = length(s.root.get("height"), box.length == 4 ? box[3] : 150, 16, 0);
        if (box.length == 4) {
            if (s.width <= 0 && s.height <= 0) { s.width = box[2]; s.height = box[3]; }
            else if (s.width <= 0) s.width = s.height * box[2] / Math.max(0.0001f, box[3]);
            else if (s.height <= 0) s.height = s.width * box[3] / Math.max(0.0001f, box[2]);
        }
        if (!(s.width > 0)) s.width = 300;
        if (!(s.height > 0)) s.height = 150;
        return s;
    }
    private static String local(String name) { int i = name.indexOf(':'); return i < 0 ? name : name.substring(i + 1); }

    /** Style sheets with selectors of one compound (`rect`, `.a`, `#b`, `rect.a`, `*`), and the last word of longer ones; then `style`. */
    private void dress(String sheet) {
        ArrayList<Object[]> rules = new ArrayList<>(); // weight, tag, id, classes, declarations
        String css = sheet.replaceAll("(?s)/\\*.*?\\*/", "").replace("<!--", "").replace("-->", "");
        for (int at = 0; at < css.length() && rules.size() < 4000; ) {
            int open = css.indexOf('{', at), end = open < 0 ? -1 : css.indexOf('}', open);
            if (end < 0) break;
            String[][] says = declarations(css.substring(open + 1, end));
            for (String one : css.substring(at, open).split(",")) {
                String[] words = one.trim().split("[\\s>]+");
                String w = words[words.length - 1];
                if (w.isEmpty() || w.startsWith("@") || w.contains(":") || w.contains("[")) continue;
                String tag = "", id = "";
                ArrayList<String> classes = new ArrayList<>();
                for (String part : w.split("(?=[.#])")) {
                    if (part.startsWith(".")) classes.add(part.substring(1)); else if (part.startsWith("#")) id = part.substring(1); else tag = part;
                }
                int weight = (id.isEmpty() ? 0 : 10000) + classes.size() * 100 + (tag.isEmpty() || tag.equals("*") ? 0 : 1);
                rules.add(new Object[] {weight, tag, id, classes, says});
            }
            at = end + 1;
        }
        rules.sort((a, b) -> Integer.compare((Integer) a[0], (Integer) b[0]));
        dress(root, rules);
    }
    @SuppressWarnings("unchecked")
    private void dress(Node n, ArrayList<Object[]> rules) {
        if (n.tag.equals("#")) return;
        if (!rules.isEmpty()) {
            java.util.List<String> mine = java.util.Arrays.asList(n.get("class", "").trim().split("\\s+"));
            for (Object[] r : rules) {
                String tag = (String) r[1], id = (String) r[2];
                if (!(tag.isEmpty() || tag.equals("*") || tag.equals(n.tag)) || !(id.isEmpty() || id.equals(n.get("id"))) || !mine.containsAll((ArrayList<String>) r[3])) continue;
                for (String[] d : (String[][]) r[4]) n.at.put(d[0], d[1]);
            }
        }
        String own = n.get("style");
        if (own != null) for (String[] d : declarations(own)) n.at.put(d[0], d[1]);
        for (Node k : n.kids) dress(k, rules);
    }
    private static String[][] declarations(String body) {
        ArrayList<String[]> out = new ArrayList<>();
        for (String d : body.split(";(?![^(]*\\))")) {
            int c = d.indexOf(':');
            if (c > 0) out.add(new String[] {d.substring(0, c).trim().toLowerCase(Locale.ROOT), d.substring(c + 1).replace("!important", "").trim()});
        }
        return out.toArray(new String[0][]);
    }

    // ---- Numbers, colors, transforms

    /** Reads the numbers of a list; a path's arguments run into each other, as `1-2.5.5`. */
    private static final class Scan {
        final String t;
        int at;
        Scan(String t) { this.t = t; }
        void skip() { while (at < t.length() && (t.charAt(at) <= ' ' || t.charAt(at) == ',')) at++; }
        boolean more() { skip(); if (at >= t.length()) return false; char c = t.charAt(at); return c == '-' || c == '+' || c == '.' || (c >= '0' && c <= '9'); }
        float num() {
            skip();
            int from = at, n = t.length();
            if (at < n && (t.charAt(at) == '-' || t.charAt(at) == '+')) at++;
            while (at < n && Character.isDigit(t.charAt(at))) at++;
            if (at < n && t.charAt(at) == '.') { at++; while (at < n && Character.isDigit(t.charAt(at))) at++; }
            if (at < n && (t.charAt(at) | 32) == 'e' && at + 1 < n && (Character.isDigit(t.charAt(at + 1)) || ((t.charAt(at + 1) == '-' || t.charAt(at + 1) == '+') && at + 2 < n && Character.isDigit(t.charAt(at + 2))))) {
                at += 2;
                while (at < n && Character.isDigit(t.charAt(at))) at++;
            }
            if (from == at) { at = n; return 0; }
            try { return Float.parseFloat(t.substring(from, at)); } catch (NumberFormatException e) { return 0; }
        }
        boolean flag() { skip(); return at < t.length() && t.charAt(at++) == '1'; }
    }
    private static float[] numbers(String t, int most) {
        if (t == null) return new float[0];
        Scan s = new Scan(t);
        float[] out = new float[Math.min(most, t.length() / 2 + 1)];
        int n = 0;
        while (n < out.length && s.more()) out[n++] = s.num();
        return java.util.Arrays.copyOf(out, n);
    }
    /** A length in units of the picture: `whole` is what a percentage is of, `em` the font's size. */
    private static float length(String t, float whole, float em, float none) {
        if (t == null || t.trim().isEmpty()) return none;
        String v = t.trim();
        Scan s = new Scan(v);
        if (!s.more()) return none;
        float n = s.num();
        switch (v.substring(s.at).trim().toLowerCase(Locale.ROOT)) {
            case "%": return n * whole / 100;
            case "em": return n * em;
            case "ex": return n * em / 2;
            case "pt": return n * 4 / 3;
            case "pc": return n * 16;
            case "in": return n * 96;
            case "cm": return n * 96 / 2.54f;
            case "mm": return n * 96 / 25.4f;
            default: return n;
        }
    }
    private static float share(String t, float none) { return Math.max(0, Math.min(1, length(t, 1, 1, none))); }
    /** The color a text says, or `none` when it cannot be read. */
    private static int color(String t, int now, int none) {
        String v = t.trim().toLowerCase(Locale.ROOT);
        if (v.equals("currentcolor")) return now;
        if (v.equals("transparent")) return 0;
        if (v.startsWith("#")) {
            try {
                long h = Long.parseLong(v.substring(1), 16);
                switch (v.length()) {
                    case 4: return 0xFF000000 | (int) (h >> 8 & 15) * 0x110000 | (int) (h >> 4 & 15) * 0x1100 | (int) (h & 15) * 0x11;
                    case 5: return (int) (h & 15) * 0x11000000 | (int) (h >> 12 & 15) * 0x110000 | (int) (h >> 8 & 15) * 0x1100 | (int) (h >> 4 & 15) * 0x11;
                    case 7: return 0xFF000000 | (int) h;
                    case 9: return (int) (h >> 8 & 0xFFFFFF) | (int) (h & 255) << 24;
                    default: return none;
                }
            } catch (NumberFormatException e) { return none; }
        }
        int open = v.indexOf('('), end = v.indexOf(')');
        if (open > 0 && end > open) {
            String[] p = v.substring(open + 1, end).trim().split("[\\s,/]+");
            if (p.length < 3) return none;
            int a = p.length > 3 ? Math.round(255 * share(p[3], 1)) : 255;
            if (v.startsWith("rgb")) {
                int[] c = new int[3];
                for (int i = 0; i < 3; i++) c[i] = Math.max(0, Math.min(255, Math.round(length(p[i], 255, 1, 0))));
                return Color.argb(a, c[0], c[1], c[2]);
            }
            if (v.startsWith("hsl")) {
                float h = length(p[0].replace("deg", ""), 360, 1, 0) / 360, s = share(p[1], 0), l = share(p[2], 0);
                h -= Math.floor(h);
                float q = l < 0.5f ? l * (1 + s) : l + s - l * s, k = 2 * l - q;
                return Color.argb(a, Math.round(255 * hue(k, q, h + 1 / 3f)), Math.round(255 * hue(k, q, h)), Math.round(255 * hue(k, q, h - 1 / 3f)));
            }
            return none;
        }
        Integer named = NAMES.get(v);
        if (named != null) return 0xFF000000 | named;
        return none;
    }
    private static float hue(float p, float q, float t) {
        if (t < 0) t += 1;
        if (t > 1) t -= 1;
        return t < 1 / 6f ? p + (q - p) * 6 * t : t < 0.5f ? q : t < 2 / 3f ? p + (q - p) * (2 / 3f - t) * 6 : p;
    }
    private static final HashMap<String, Integer> NAMES = new HashMap<>();
    static {
        String all = "black 000000 silver c0c0c0 gray 808080 grey 808080 white ffffff maroon 800000 red ff0000 purple 800080 fuchsia ff00ff magenta ff00ff green 008000 lime 00ff00 olive 808000 yellow ffff00 navy 000080 blue 0000ff teal 008080 aqua 00ffff cyan 00ffff orange ffa500 "
            + "aliceblue f0f8ff antiquewhite faebd7 aquamarine 7fffd4 azure f0ffff beige f5f5dc bisque ffe4c4 blanchedalmond ffebcd blueviolet 8a2be2 brown a52a2a burlywood deb887 cadetblue 5f9ea0 chartreuse 7fff00 chocolate d2691e coral ff7f50 cornflowerblue 6495ed cornsilk fff8dc crimson dc143c "
            + "darkblue 00008b darkcyan 008b8b darkgoldenrod b8860b darkgray a9a9a9 darkgrey a9a9a9 darkgreen 006400 darkkhaki bdb76b darkmagenta 8b008b darkolivegreen 556b2f darkorange ff8c00 darkorchid 9932cc darkred 8b0000 darksalmon e9967a darkseagreen 8fbc8f darkslateblue 483d8b darkslategray 2f4f4f darkslategrey 2f4f4f darkturquoise 00ced1 darkviolet 9400d3 "
            + "deeppink ff1493 deepskyblue 00bfff dimgray 696969 dimgrey 696969 dodgerblue 1e90ff firebrick b22222 floralwhite fffaf0 forestgreen 228b22 gainsboro dcdcdc ghostwhite f8f8ff gold ffd700 goldenrod daa520 greenyellow adff2f honeydew f0fff0 hotpink ff69b4 indianred cd5c5c indigo 4b0082 ivory fffff0 khaki f0e68c "
            + "lavender e6e6fa lavenderblush fff0f5 lawngreen 7cfc00 lemonchiffon fffacd lightblue add8e6 lightcoral f08080 lightcyan e0ffff lightgoldenrodyellow fafad2 lightgray d3d3d3 lightgrey d3d3d3 lightgreen 90ee90 lightpink ffb6c1 lightsalmon ffa07a lightseagreen 20b2aa lightskyblue 87cefa lightslategray 778899 lightslategrey 778899 lightsteelblue b0c4de lightyellow ffffe0 "
            + "limegreen 32cd32 linen faf0e6 mediumaquamarine 66cdaa mediumblue 0000cd mediumorchid ba55d3 mediumpurple 9370db mediumseagreen 3cb371 mediumslateblue 7b68ee mediumspringgreen 00fa9a mediumturquoise 48d1cc mediumvioletred c71585 midnightblue 191970 mintcream f5fffa mistyrose ffe4e1 moccasin ffe4b5 navajowhite ffdead oldlace fdf5e6 olivedrab 6b8e23 orangered ff4500 orchid da70d6 "
            + "palegoldenrod eee8aa palegreen 98fb98 paleturquoise afeeee palevioletred db7093 papayawhip ffefd5 peachpuff ffdab9 peru cd853f pink ffc0cb plum dda0dd powderblue b0e0e6 rebeccapurple 663399 rosybrown bc8f8f royalblue 4169e1 saddlebrown 8b4513 salmon fa8072 sandybrown f4a460 seagreen 2e8b57 seashell fff5ee sienna a0522d skyblue 87ceeb slateblue 6a5acd slategray 708090 slategrey 708090 snow fffafa "
            + "springgreen 00ff7f steelblue 4682b4 tan d2b48c thistle d8bfd8 tomato ff6347 turquoise 40e0d0 violet ee82ee wheat f5deb3 whitesmoke f5f5f5 yellowgreen 9acd32";
        String[] w = all.split(" ");
        for (int i = 0; i + 1 < w.length; i += 2) NAMES.put(w[i], Integer.parseInt(w[i + 1], 16));
    }
    private static Matrix transform(String t) {
        Matrix m = new Matrix();
        if (t == null) return m;
        for (int at = 0; at < t.length(); ) {
            int open = t.indexOf('(', at), end = open < 0 ? -1 : t.indexOf(')', open);
            if (end < 0) break;
            String name = t.substring(at, open).replace(",", " ").trim();
            float[] n = numbers(t.substring(open + 1, end), 6);
            at = end + 1;
            if (n.length == 0) continue;
            Matrix k = new Matrix();
            switch (name) {
                case "matrix": if (n.length == 6) k.setValues(new float[] {n[0], n[2], n[4], n[1], n[3], n[5], 0, 0, 1}); break;
                case "translate": k.setTranslate(n[0], n.length > 1 ? n[1] : 0); break;
                case "scale": k.setScale(n[0], n.length > 1 ? n[1] : n[0]); break;
                case "rotate": if (n.length > 2) k.setRotate(n[0], n[1], n[2]); else k.setRotate(n[0]); break;
                case "skewX": k.setSkew((float) Math.tan(Math.toRadians(n[0])), 0); break;
                case "skewY": k.setSkew(0, (float) Math.tan(Math.toRadians(n[0]))); break;
                default:
            }
            m.preConcat(k);
        }
        return m;
    }
    private static Matrix placed(float[] box, RectF view, String how) {
        Matrix m = new Matrix();
        if (box.length < 4 || box[2] <= 0 || box[3] <= 0) { m.setTranslate(view.left, view.top); return m; }
        float sx = view.width() / box[2], sy = view.height() / box[3];
        String h = how == null ? "xMidYMid meet" : how;
        if (h.contains("none")) { m.setTranslate(-box[0], -box[1]); m.postScale(sx, sy); m.postTranslate(view.left, view.top); return m; }
        float k = h.contains("slice") ? Math.max(sx, sy) : Math.min(sx, sy);
        float fx = h.contains("xMin") ? 0 : h.contains("xMax") ? 1 : 0.5f, fy = h.contains("YMin") ? 0 : h.contains("YMax") ? 1 : 0.5f;
        m.setTranslate(-box[0], -box[1]);
        m.postScale(k, k);
        m.postTranslate(view.left + (view.width() - box[2] * k) * fx, view.top + (view.height() - box[3] * k) * fy);
        return m;
    }

    /** A path's `d`. One that goes wrong is drawn up to there. */
    static Path path(String d) {
        Path p = new Path();
        if (d == null) return p;
        Scan s = new Scan(d);
        float x = 0, y = 0, sx = 0, sy = 0, cx = 0, cy = 0;
        char was = 0, cmd = 0;
        while (true) {
            s.skip();
            if (s.at >= d.length()) break;
            char c = d.charAt(s.at);
            if (Character.isLetter(c)) { cmd = c; s.at++; } else if (!s.more() || cmd == 0) break; else if (cmd == 'm') cmd = 'l'; else if (cmd == 'M') cmd = 'L';
            boolean rel = Character.isLowerCase(cmd);
            char k = Character.toLowerCase(cmd);
            if (k == 'z') { p.close(); x = sx; y = sy; was = k; if (!Character.isLetter(c)) break; continue; }
            if (!s.more()) break;
            if (p.isEmpty() && k != 'm') p.moveTo(x, y);
            float ox = rel ? x : 0, oy = rel ? y : 0;
            switch (k) {
                case 'm': x = ox + s.num(); y = oy + s.num(); p.moveTo(x, y); sx = x; sy = y; break;
                case 'l': x = ox + s.num(); y = oy + s.num(); p.lineTo(x, y); break;
                case 'h': x = ox + s.num(); p.lineTo(x, y); break;
                case 'v': y = oy + s.num(); p.lineTo(x, y); break;
                case 'c': case 's': {
                    float ax, ay;
                    if (k == 'c') { ax = ox + s.num(); ay = oy + s.num(); } else { boolean on = was == 'c' || was == 's'; ax = on ? 2 * x - cx : x; ay = on ? 2 * y - cy : y; }
                    cx = ox + s.num(); cy = oy + s.num();
                    x = ox + s.num(); y = oy + s.num();
                    p.cubicTo(ax, ay, cx, cy, x, y);
                    break;
                }
                case 'q': cx = ox + s.num(); cy = oy + s.num(); x = ox + s.num(); y = oy + s.num(); p.quadTo(cx, cy, x, y); break;
                case 't': { boolean on = was == 'q' || was == 't'; cx = on ? 2 * x - cx : x; cy = on ? 2 * y - cy : y; x = ox + s.num(); y = oy + s.num(); p.quadTo(cx, cy, x, y); break; }
                case 'a': {
                    float rx = s.num(), ry = s.num(), turn = s.num();
                    boolean large = s.flag(), sweep = s.flag();
                    float ex = ox + s.num(), ey = oy + s.num();
                    arc(p, x, y, rx, ry, turn, large, sweep, ex, ey);
                    x = ex; y = ey;
                    break;
                }
                default: return p;
            }
            was = k;
        }
        return p;
    }
    /** An arc between two points, by the notes of the SVG specification. */
    private static void arc(Path p, float x0, float y0, float rx, float ry, float degrees, boolean large, boolean sweep, float x1, float y1) {
        rx = Math.abs(rx); ry = Math.abs(ry);
        if (x0 == x1 && y0 == y1) return;
        if (rx == 0 || ry == 0) { p.lineTo(x1, y1); return; }
        double t = Math.toRadians(degrees), cos = Math.cos(t), sin = Math.sin(t);
        double dx = (x0 - x1) / 2.0, dy = (y0 - y1) / 2.0, a = cos * dx + sin * dy, b = -sin * dx + cos * dy;
        double over = a * a / (rx * rx) + b * b / (ry * ry);
        if (over > 1) { rx *= Math.sqrt(over); ry *= Math.sqrt(over); }
        double under = (double) rx * rx * b * b + (double) ry * ry * a * a;
        double f = under == 0 ? 0 : Math.sqrt(Math.max(0, ((double) rx * rx * ry * ry - under) / under)) * (large == sweep ? -1 : 1);
        double cxr = f * rx * b / ry, cyr = -f * ry * a / rx;
        double cx = cos * cxr - sin * cyr + (x0 + x1) / 2.0, cy = sin * cxr + cos * cyr + (y0 + y1) / 2.0;
        double from = Math.atan2((b - cyr) / ry, (a - cxr) / rx), to = Math.atan2((-b - cyr) / ry, (-a - cxr) / rx), by = to - from;
        if (sweep && by < 0) by += 2 * Math.PI;
        if (!sweep && by > 0) by -= 2 * Math.PI;
        int n = (int) Math.max(1, Math.ceil(Math.abs(by) / (Math.PI / 2) - 1e-6));
        double step = by / n, k = 4.0 / 3 * Math.tan(step / 4);
        for (int i = 0; i < n; i++) {
            double u = from + i * step, v = u + step;
            double c1x = Math.cos(u) - k * Math.sin(u), c1y = Math.sin(u) + k * Math.cos(u), c2x = Math.cos(v) + k * Math.sin(v), c2y = Math.sin(v) - k * Math.cos(v), ex = Math.cos(v), ey = Math.sin(v);
            double[] q = {c1x, c1y, c2x, c2y, ex, ey};
            float[] o = new float[6];
            for (int j = 0; j < 6; j += 2) { double px = q[j] * rx, py = q[j + 1] * ry; o[j] = (float) (cos * px - sin * py + cx); o[j + 1] = (float) (sin * px + cos * py + cy); }
            if (i == n - 1) { o[4] = x1; o[5] = y1; }
            p.cubicTo(o[0], o[1], o[2], o[3], o[4], o[5]);
        }
    }

    // ---- What a node hands down to those in it

    private static final class Look {
        String fill = "black", stroke = "none", family = "", anchor = "start", dash = "none";
        float fillOpacity = 1, strokeOpacity = 1, width = 1, miter = 4, dashAt, size = 16;
        int color = 0xFF000000, weight = 400;
        boolean evenFill, evenClip, italic, seen = true;
        Paint.Cap cap = Paint.Cap.BUTT;
        Paint.Join join = Paint.Join.MITER;
        Look inside(Node n, float whole) {
            Look l = new Look();
            l.fill = say(n, "fill", fill); l.stroke = say(n, "stroke", stroke); l.family = say(n, "font-family", family);
            l.anchor = say(n, "text-anchor", anchor); l.dash = say(n, "stroke-dasharray", dash);
            String c = say(n, "color", null);
            l.color = c == null ? color : VeinImageSvg.color(c, color, color);
            l.size = length(say(n, "font-size", null), size, size, size);
            l.fillOpacity = share(say(n, "fill-opacity", null), fillOpacity); l.strokeOpacity = share(say(n, "stroke-opacity", null), strokeOpacity);
            l.width = length(say(n, "stroke-width", null), whole, l.size, width); l.miter = length(say(n, "stroke-miterlimit", null), 1, 1, miter);
            l.dashAt = length(say(n, "stroke-dashoffset", null), whole, l.size, dashAt);
            l.evenFill = say(n, "fill-rule", evenFill ? "evenodd" : "").equals("evenodd"); l.evenClip = say(n, "clip-rule", evenClip ? "evenodd" : "").equals("evenodd");
            String w = say(n, "font-weight", null), st = say(n, "font-style", null), v = say(n, "visibility", null), k = say(n, "stroke-linecap", null), j = say(n, "stroke-linejoin", null);
            l.weight = w == null ? weight : w.equals("bold") ? 700 : w.equals("normal") ? 400 : (int) length(w, 1, 1, weight);
            l.italic = st == null ? italic : !st.equals("normal");
            l.seen = v == null ? seen : v.equals("visible");
            l.cap = k == null ? cap : k.equals("round") ? Paint.Cap.ROUND : k.equals("square") ? Paint.Cap.SQUARE : Paint.Cap.BUTT;
            l.join = j == null ? join : j.equals("round") ? Paint.Join.ROUND : j.equals("bevel") ? Paint.Join.BEVEL : Paint.Join.MITER;
            return l;
        }
    }
    private static String say(Node n, String k, String was) { String v = n.get(k); return v == null || v.equals("inherit") ? was : v.trim(); }
    private Look natural(Node n) { return n == null ? new Look() : natural(n.up).inside(n, diagonal()); }
    private float diagonal() { return (float) (Math.hypot(view.width(), view.height()) / Math.sqrt(2)); }

    // ---- Drawing

    private RectF view = new RectF();
    /** Draws it at its own size, in its own units; `scale` is pixels a unit of the canvas has. */
    synchronized void draw(Canvas c, float scale) {
        visits = 0;
        view = new RectF(0, 0, width, height);
        frame(c, root, new Look(), view, 0);
    }
    /** An `svg` or a `symbol` in a rectangle. */
    private void frame(Canvas c, Node n, Look up, RectF at, int deep) {
        float[] box = numbers(n.get("viewBox"), 4);
        RectF was = view;
        int s = c.save();
        if (!n.get("overflow", "hidden").equals("visible")) c.clipRect(at);
        c.concat(placed(box, at, n.get("preserveAspectRatio")));
        view = box.length == 4 ? new RectF(0, 0, box[2], box[3]) : new RectF(0, 0, at.width(), at.height());
        Look l = up.inside(n, diagonal());
        for (Node k : n.kids) node(c, k, l, deep + 1);
        view = was;
        c.restoreToCount(s);
    }
    private float x(Node n, String k, Look l, float none) { return length(n.get(k), view.width(), l.size, none); }
    private float y(Node n, String k, Look l, float none) { return length(n.get(k), view.height(), l.size, none); }
    private float r(Node n, String k, Look l, float none) { return length(n.get(k), diagonal(), l.size, none); }
    private Node named(String t) {
        if (t == null) return null;
        int h = t.indexOf('#');
        if (h < 0) return null;
        int end = t.length();
        for (int i = h; i < t.length(); i++) if (t.charAt(i) == ')' || t.charAt(i) == '"' || t.charAt(i) == '\'') { end = i; break; }
        return ids.get(t.substring(h + 1, end));
    }

    private void node(Canvas c, Node n, Look up, int deep) {
        if (++visits > MOST_VISITS || deep > MOST_DEEP) return;
        switch (n.tag) { case "g": case "a": case "switch": case "svg": case "use": case "path": case "rect": case "circle": case "ellipse": case "line": case "polyline": case "polygon": case "text": case "image": break; default: return; }
        if ("none".equals(n.get("display"))) return;
        Look l = up.inside(n, diagonal());
        int s = c.save();
        c.concat(transform(n.get("transform")));
        Node clip = named(n.get("clip-path")), mask = named(n.get("mask"));
        if (clip != null && clip.tag.equals("clipPath")) { Path p = clipOf(clip, n, l, deep + 1); if (p != null) c.clipPath(p); }
        if (n.get("filter") != null && !n.get("filter").equals("none")) VeinDraw.notYet("filters in an SVG");
        if (n.get("marker-end") != null || n.get("marker-start") != null || n.get("marker-mid") != null || n.get("marker") != null) VeinDraw.notYet("markers in an SVG");
        float opacity = share(n.get("opacity"), 1);
        int blend = blend(n.get("mix-blend-mode"));
        boolean masks = mask != null && mask.tag.equals("mask");
        if (opacity <= 0) { c.restoreToCount(s); return; }
        if (opacity < 1 || blend != 0 || masks) {
            Paint p = new Paint();
            p.setAlpha(Math.round(255 * opacity));
            VeinDraw.blendInto(p, blend);
            c.saveLayer(null, p);
        }
        switch (n.tag) {
            case "g": case "a": case "switch": for (Node k : n.kids) node(c, k, l, deep + 1); break;
            case "svg": frame(c, n, up, new RectF(x(n, "x", l, 0), y(n, "y", l, 0), x(n, "x", l, 0) + x(n, "width", l, view.width()), y(n, "y", l, 0) + y(n, "height", l, view.height())), deep + 1); break;
            case "use": {
                Node of = named(n.get("href"));
                if (of == null) break;
                c.translate(x(n, "x", l, 0), y(n, "y", l, 0));
                if (of.tag.equals("symbol") || of.tag.equals("svg"))
                    frame(c, of, l, new RectF(0, 0, x(n, "width", l, x(of, "width", l, view.width())), y(n, "height", l, y(of, "height", l, view.height()))), deep + 1);
                else node(c, of, l, deep + 1);
                break;
            }
            case "image": image(c, n, l); break;
            case "text": text(c, n, l); break;
            default: { Path p = shape(n, l); if (p != null && l.seen) painted(c, p, l, deep); }
        }
        if (masks) masked(c, mask, n, l, deep);
        c.restoreToCount(s);
    }
    private static int blend(String b) {
        if (b == null) return 0;
        String[] all = {"normal", "multiply", "screen", "overlay", "darken", "lighten", "color-dodge", "color-burn", "soft-light", "hard-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity"};
        for (int i = 0; i < all.length; i++) if (all[i].equals(b)) return i;
        return 0;
    }

    /** The outline of a shape; null for a node that has none. */
    private Path shape(Node n, Look l) {
        Path p = new Path();
        switch (n.tag) {
            case "path": p = path(n.get("d")); break;
            case "rect": {
                float w = x(n, "width", l, 0), h = y(n, "height", l, 0), rx = x(n, "rx", l, -1), ry = y(n, "ry", l, -1);
                if (w <= 0 || h <= 0) return null;
                if (rx < 0) rx = Math.max(0, ry);
                if (ry < 0) ry = rx;
                float left = x(n, "x", l, 0), top = y(n, "y", l, 0);
                p.addRoundRect(new RectF(left, top, left + w, top + h), Math.min(rx, w / 2), Math.min(ry, h / 2), Path.Direction.CW);
                break;
            }
            case "circle": case "ellipse": {
                float cx = x(n, "cx", l, 0), cy = y(n, "cy", l, 0), rx = n.tag.equals("circle") ? r(n, "r", l, 0) : x(n, "rx", l, 0), ry = n.tag.equals("circle") ? rx : y(n, "ry", l, rx);
                if (rx <= 0 || ry <= 0) return null;
                p.addOval(new RectF(cx - rx, cy - ry, cx + rx, cy + ry), Path.Direction.CW);
                break;
            }
            case "line": p.moveTo(x(n, "x1", l, 0), y(n, "y1", l, 0)); p.lineTo(x(n, "x2", l, 0), y(n, "y2", l, 0)); break;
            case "polyline": case "polygon": {
                float[] q = numbers(n.get("points"), 1 << 20);
                for (int i = 0; i + 1 < q.length; i += 2) if (i == 0) p.moveTo(q[0], q[1]); else p.lineTo(q[i], q[i + 1]);
                if (n.tag.equals("polygon") && q.length > 1) p.close();
                break;
            }
            default: return null;
        }
        return p;
    }
    private void painted(Canvas c, Path p, Look l, int deep) {
        p.setFillType(l.evenFill ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
        RectF box = new RectF();
        p.computeBounds(box, true);
        Paint f = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        if (inked(f, l.fill, l.fillOpacity, l, box, deep)) c.drawPath(p, f);
        if (l.width <= 0 || l.stroke.equals("none")) return;
        Paint k = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        if (!inked(k, l.stroke, l.strokeOpacity, l, box, deep)) return;
        k.setStyle(Paint.Style.STROKE);
        k.setStrokeWidth(l.width);
        k.setStrokeCap(l.cap);
        k.setStrokeJoin(l.join);
        k.setStrokeMiter(l.miter);
        float[] d = l.dash.equals("none") ? new float[0] : numbers(l.dash, 32);
        float sum = 0;
        for (float one : d) sum += one;
        if (sum > 0) {
            if (d.length % 2 == 1) { float[] two = java.util.Arrays.copyOf(d, d.length * 2); System.arraycopy(d, 0, two, d.length, d.length); d = two; }
            k.setPathEffect(new DashPathEffect(d, l.dashAt));
        }
        c.drawPath(p, k);
    }
    /** Gives `p` the paint a text names; false for none. */
    private boolean inked(Paint p, String what, float opacity, Look l, RectF box, int deep) {
        if (what.equals("none") || opacity <= 0) return false;
        if (what.startsWith("url(")) {
            Node g = named(what);
            if (g != null) {
                Shader s = g.tag.equals("pattern") ? pattern(g, box, deep) : gradient(g, box);
                if (s == null) return false;
                p.setShader(s);
                p.setAlpha(Math.round(255 * opacity));
                return true;
            }
            int end = what.indexOf(')');
            what = end < 0 ? "none" : what.substring(end + 1).trim();
            if (what.isEmpty() || what.equals("none")) return false;
        }
        int color = color(what, l.color, 0xFF000000);
        p.setColor(VeinDraw.alpha(color, opacity));
        return color >>> 24 != 0;
    }
    /** An attribute of a gradient or pattern, or of the one it takes after. */
    private String after(Node g, String k) {
        for (int i = 0; g != null && i < 16; i++) { String v = g.get(k); if (v != null) return v; g = named(g.get("href")); }
        return null;
    }
    private Shader gradient(Node g, RectF box) {
        boolean radial = g.tag.equals("radialGradient");
        if (!radial && !g.tag.equals("linearGradient")) return null;
        Node from = g;
        ArrayList<Node> stops = new ArrayList<>();
        for (int i = 0; from != null && i < 16 && stops.isEmpty(); i++) { for (Node k : from.kids) if (k.tag.equals("stop")) stops.add(k); if (stops.isEmpty()) from = named(from.get("href")); }
        if (stops.isEmpty()) return null;
        int n = stops.size();
        int[] colors = new int[Math.max(2, n)];
        float[] at = new float[colors.length];
        for (int i = 0; i < n; i++) {
            Node s = stops.get(i);
            colors[i] = VeinDraw.alpha(color(say(s, "stop-color", "black"), natural(s).color, 0xFF000000), share(s.get("stop-opacity"), 1));
            at[i] = Math.max(i == 0 ? 0 : at[i - 1], share(s.get("offset"), 0));
        }
        if (n == 1) { colors[1] = colors[0]; at[1] = 1; }
        boolean boxed = !"userSpaceOnUse".equals(after(g, "gradientUnits"));
        if (boxed && (box.width() <= 0 || box.height() <= 0)) return null;
        float w = boxed ? 1 : view.width(), h = boxed ? 1 : view.height(), d = boxed ? 1 : diagonal();
        String spread = after(g, "spreadMethod");
        Shader.TileMode tile = "reflect".equals(spread) ? Shader.TileMode.MIRROR : "repeat".equals(spread) ? Shader.TileMode.REPEAT : Shader.TileMode.CLAMP;
        Shader s;
        if (radial) {
            float cx = length(after(g, "cx"), w, 16, w / 2), cy = length(after(g, "cy"), h, 16, h / 2), r = length(after(g, "r"), d, 16, d / 2);
            float fx = length(after(g, "fx"), w, 16, cx), fy = length(after(g, "fy"), h, 16, cy);
            if (r <= 0) return new LinearGradient(0, 0, 1, 0, colors[n - 1], colors[n - 1], Shader.TileMode.CLAMP);
            if (android.os.Build.VERSION.SDK_INT >= 31 && (fx != cx || fy != cy)) {
                long[] wide = new long[colors.length];
                for (int i = 0; i < wide.length; i++) wide[i] = Color.pack(colors[i]);
                s = new RadialGradient(fx, fy, 0, cx, cy, r, wide, at, tile);
            } else s = new RadialGradient(cx, cy, r, colors, at, tile);
        } else {
            float x1 = length(after(g, "x1"), w, 16, 0), y1 = length(after(g, "y1"), h, 16, 0), x2 = length(after(g, "x2"), w, 16, w), y2 = length(after(g, "y2"), h, 16, 0);
            if (x1 == x2 && y1 == y2) return new LinearGradient(0, 0, 1, 0, colors[n - 1], colors[n - 1], Shader.TileMode.CLAMP);
            s = new LinearGradient(x1, y1, x2, y2, colors, at, tile);
        }
        Matrix m = transform(after(g, "gradientTransform"));
        if (boxed) { m.postScale(box.width(), box.height()); m.postTranslate(box.left, box.top); }
        s.setLocalMatrix(m);
        return s;
    }
    private Shader pattern(Node g, RectF box, int deep) {
        if (deep > 12) return null;
        boolean boxed = !"userSpaceOnUse".equals(after(g, "patternUnits"));
        float w = boxed ? box.width() : view.width(), h = boxed ? box.height() : view.height();
        float k = boxed ? 1 : 0;
        float x = part(after(g, "x"), w, k), y = part(after(g, "y"), h, k), tw = part(after(g, "width"), w, k), th = part(after(g, "height"), h, k);
        if (boxed) { x += box.left; y += box.top; }
        if (!(tw > 0 && th > 0)) return null;
        Node from = g;
        for (int i = 0; from != null && from.kids.isEmpty() && i < 16; i++) from = named(from.get("href"));
        if (from == null) return null;
        float dense = Math.max(1, Math.min(8, 512 / Math.max(tw, th)));
        Bitmap tile = Bitmap.createBitmap(Math.max(1, Math.min(2048, Math.round(tw * dense))), Math.max(1, Math.min(2048, Math.round(th * dense))), Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(tile);
        c.scale(tile.getWidth() / tw, tile.getHeight() / th);
        float[] vb = numbers(after(g, "viewBox"), 4);
        if (vb.length == 4) c.concat(placed(vb, new RectF(0, 0, tw, th), after(g, "preserveAspectRatio")));
        else {
            c.translate(boxed ? 0 : -x, boxed ? 0 : -y);
            if ("objectBoundingBox".equals(after(g, "patternContentUnits"))) c.scale(box.width(), box.height());
            else if (boxed) c.translate(-x, -y);
        }
        Look l = natural(from);
        for (Node n : from.kids) node(c, n, l, deep + 8);
        android.graphics.BitmapShader s = new android.graphics.BitmapShader(tile, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT);
        Matrix m = new Matrix();
        m.setScale(tw / tile.getWidth(), th / tile.getHeight());
        m.postTranslate(x, y);
        m.postConcat(transform(after(g, "patternTransform")));
        s.setLocalMatrix(m);
        return s;
    }
    /** A place or size of a pattern: a share of the box when `boxed` is 1. */
    private static float part(String t, float whole, float boxed) { return boxed == 1 ? length(t, 1, 1, 0) * whole : length(t, whole, 16, 0); }

    /** The outline of what a clip path has. */
    private Path clipOf(Node clip, Node of, Look l, int deep) {
        Path all = new Path();
        Look own = natural(clip);
        for (Node k : clip.kids) {
            if (++visits > MOST_VISITS || deep > MOST_DEEP) break;
            Node n = k;
            Matrix m = transform(k.get("transform"));
            if (k.tag.equals("use")) { n = named(k.get("href")); if (n == null) continue; m.preTranslate(x(k, "x", own, 0), y(k, "y", own, 0)); m.preConcat(transform(n.get("transform"))); }
            Look kl = own.inside(n, diagonal());
            Path p = shape(n, kl);
            if (p == null) continue;
            p.setFillType(kl.evenClip ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
            p.transform(m);
            all.op(p, Path.Op.UNION);
        }
        Matrix m = transform(clip.get("transform"));
        if ("objectBoundingBox".equals(clip.get("clipPathUnits"))) {
            RectF b = bounds(of, l, deep);
            m.postScale(b.width(), b.height());
            m.postTranslate(b.left, b.top);
        }
        all.transform(m);
        Node more = named(clip.get("clip-path"));
        if (more != null && more != clip && deep < 20) { Path p = clipOf(more, of, l, deep + 1); if (p != null) all.op(p, Path.Op.INTERSECT); }
        return all;
    }
    /** What a node covers in its own space, without strokes. */
    private RectF bounds(Node n, Look l, int deep) {
        RectF b = new RectF();
        if (++visits > MOST_VISITS || deep > MOST_DEEP) return b;
        Path p = shape(n, l);
        if (p != null) { p.computeBounds(b, true); return b; }
        if (n.tag.equals("image")) { float x = x(n, "x", l, 0), y = y(n, "y", l, 0); return new RectF(x, y, x + x(n, "width", l, 0), y + y(n, "height", l, 0)); }
        ArrayList<Node> kids = n.kids;
        Matrix shift = new Matrix();
        if (n.tag.equals("use")) { Node of = named(n.get("href")); if (of == null) return b; kids = new ArrayList<>(); kids.add(of); shift.setTranslate(x(n, "x", l, 0), y(n, "y", l, 0)); }
        boolean any = false;
        for (Node k : kids) {
            RectF one = bounds(k, l.inside(k, diagonal()), deep + 1);
            if (one.isEmpty()) continue;
            transform(k.get("transform")).mapRect(one);
            shift.mapRect(one);
            if (any) b.union(one); else b.set(one);
            any = true;
        }
        return b;
    }
    /** Cuts what the layer has by how light the mask is. */
    private void masked(Canvas c, Node mask, Node of, Look l, int deep) {
        Paint in = new Paint();
        in.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.DST_IN));
        if (!"alpha".equals(mask.get("mask-type"))) {
            // How light it is becomes how much of it stays.
            in.setColorFilter(new android.graphics.ColorMatrixColorFilter(new float[] {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.2126f, 0.7152f, 0.0722f, 0, 0}));
        }
        RectF b = bounds(of, l, deep);
        boolean boxed = !"userSpaceOnUse".equals(mask.get("maskUnits"));
        float w = boxed ? b.width() : view.width(), h = boxed ? b.height() : view.height();
        float x = mask.get("x") == null ? -0.1f * w : part(mask.get("x"), w, boxed ? 1 : 0), y = mask.get("y") == null ? -0.1f * h : part(mask.get("y"), h, boxed ? 1 : 0);
        float mw = mask.get("width") == null ? 1.2f * w : part(mask.get("width"), w, boxed ? 1 : 0), mh = mask.get("height") == null ? 1.2f * h : part(mask.get("height"), h, boxed ? 1 : 0);
        if (boxed) { x += b.left; y += b.top; }
        int s = c.saveLayer(null, in);
        // A color filter sees straight colors: black under them, so that what is clear counts as dark.
        if (!"alpha".equals(mask.get("mask-type"))) c.drawColor(0xFF000000);
        c.clipRect(x, y, x + mw, y + mh);
        if ("objectBoundingBox".equals(mask.get("maskContentUnits"))) { c.translate(b.left, b.top); c.scale(b.width(), b.height()); }
        Look ml = natural(mask);
        for (Node k : mask.kids) node(c, k, ml, deep + 8);
        c.restoreToCount(s);
    }
    private void image(Canvas c, Node n, Look l) {
        String h = n.get("href");
        if (h == null || !h.startsWith("data:")) return;
        int comma = h.indexOf(',');
        if (comma < 0 || !h.substring(0, comma).contains("base64")) return;
        Bitmap b;
        try { byte[] raw = Base64.decode(h.substring(comma + 1), Base64.DEFAULT); b = BitmapFactory.decodeByteArray(raw, 0, raw.length); } catch (IllegalArgumentException e) { return; }
        if (b == null) return;
        float x = x(n, "x", l, 0), y = y(n, "y", l, 0), w = x(n, "width", l, b.getWidth()), ht = y(n, "height", l, b.getHeight());
        RectF to = new RectF(x, y, x + w, y + ht);
        c.save();
        c.clipRect(to);
        c.concat(placed(new float[] {0, 0, b.getWidth(), b.getHeight()}, to, n.get("preserveAspectRatio")));
        c.drawBitmap(b, 0, 0, new Paint(Paint.FILTER_BITMAP_FLAG));
        c.restore();
    }

    // ---- Text: lines that begin where `x` and `y` say

    private float penX, penY;
    private boolean spaced;
    private void text(Canvas c, Node n, Look l) { penX = 0; penY = 0; spaced = true; line(c, n, l, 0); }
    private void line(Canvas c, Node n, Look l, int deep) {
        if (deep > 20) return;
        if (n.get("x") != null) { float[] x = numbers(n.get("x"), 1); if (x.length > 0) penX = length(n.get("x"), view.width(), l.size, x[0]); }
        if (n.get("y") != null) { float[] y = numbers(n.get("y"), 1); if (y.length > 0) penY = length(n.get("y"), view.height(), l.size, y[0]); }
        penX += x(n, "dx", l, 0);
        penY += y(n, "dy", l, 0);
        for (Node k : n.kids) {
            if (!k.tag.equals("#")) { if (k.tag.equals("tspan") || k.tag.equals("a")) line(c, k, l.inside(k, diagonal()), deep + 1); continue; }
            String w = k.words.replaceAll("\\s+", " ");
            if (spaced && w.startsWith(" ")) w = w.substring(1);
            if (w.isEmpty()) continue;
            spaced = w.endsWith(" ");
            Paint f = new Paint(Paint.ANTI_ALIAS_FLAG);
            String family = l.family.split(",")[0].replace("\"", "").replace("'", "").trim();
            Typeface t = family.isEmpty() ? Typeface.DEFAULT : VeinDraw.family(family);
            f.setTypeface(Typeface.create(t, Math.max(1, Math.min(1000, l.weight)), l.italic));
            f.setTextSize(l.size);
            float wide = f.measureText(w);
            float x = penX - (l.anchor.equals("middle") ? wide / 2 : l.anchor.equals("end") ? wide : 0);
            Path p = new Path();
            f.getTextPath(w, 0, w.length(), x, penY, p);
            if (l.seen) painted(c, p, l, 0);
            penX += l.anchor.equals("middle") ? wide / 2 : l.anchor.equals("end") ? 0 : wide;
        }
    }
}
