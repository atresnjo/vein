package io.github.atresnjo.vein;

import android.content.Context;
import android.content.res.AssetManager;
import android.graphics.Typeface;
import android.os.Build;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Locale;

/**
 * Families of text: the system's by their names, the app's own from `assets/fonts`, and those `Cmds.add_font` hands
 * over while the app runs. A family is known by the name inside its file, as on Apple.
 */
final class VeinTextFonts {
    private VeinTextFonts() {}

    /** One file of a family: its weight, whether it slants, and where it is. */
    static final class Face {
        final int weight;
        final boolean italic;
        final Typeface typeface;
        final String asset, file;
        Face(int weight, boolean italic, Typeface typeface, String asset, String file) {
            this.weight = weight; this.italic = italic; this.typeface = typeface; this.asset = asset; this.file = file;
        }
    }

    private static final HashMap<String, ArrayList<Face>> own = new HashMap<>();
    private static final HashMap<String, Typeface> made = new HashMap<>();
    private static boolean scanned;
    /** The families of text that names none, from `Cmds.font`; "" is the system's. */
    static String app = "";
    /** Grows whenever what a family name means changes, so that kept paints are made again. */
    static int generation;

    /** The app's fonts, once: every .ttf, .otf and .ttc under `assets/fonts`. */
    static void scan(Context c) {
        if (scanned || c == null) return;
        scanned = true;
        AssetManager am = c.getAssets();
        walk(am, "fonts");
    }
    private static void walk(AssetManager am, String dir) {
        String[] all;
        try { all = am.list(dir); } catch (Exception e) { return; }
        if (all == null) return;
        for (String name : all) {
            String path = dir + "/" + name;
            String low = name.toLowerCase(Locale.ROOT);
            if (low.endsWith(".ttf") || low.endsWith(".otf") || low.endsWith(".ttc")) {
                try (InputStream in = am.open(path)) {
                    byte[] b = read(in);
                    Info info = info(b);
                    if (info == null) continue;
                    Typeface t = Typeface.createFromAsset(am, path);
                    add(info, new Face(info.weight, info.italic, t, path, null));
                } catch (Exception e) {
                    android.util.Log.w("vein", "the font " + path + " cannot be read");
                }
            } else if (!low.contains(".")) walk(am, path);
        }
    }
    private static byte[] read(InputStream in) throws java.io.IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] chunk = new byte[65536];
        for (int n; (n = in.read(chunk)) > 0; ) out.write(chunk, 0, n);
        return out.toByteArray();
    }
    private static void add(Info info, Face f) {
        String key = info.family.toLowerCase(Locale.ROOT);
        ArrayList<Face> faces = own.get(key);
        if (faces == null) { faces = new ArrayList<>(); own.put(key, faces); }
        faces.add(f);
        made.clear();
        generation++;
    }

    /** `Cmds.add_font`: the family of the font in `file`, or null when it is none. */
    static String add(byte[] file) {
        scan(Vein.context);
        Info info = file == null ? null : info(file);
        if (info == null || Vein.context == null) return null;
        try {
            File dir = new File(Vein.context.getCacheDir(), "fonts");
            if (!dir.isDirectory() && !dir.mkdirs()) return null;
            File f = new File(dir, java.util.UUID.randomUUID() + ".font");
            try (FileOutputStream out = new FileOutputStream(f)) { out.write(file); }
            Typeface t = Typeface.createFromFile(f);
            add(info, new Face(info.weight, info.italic, t, null, f.getPath()));
            return info.family;
        } catch (Exception e) {
            return null;
        }
    }

    /** `vein_host_font`: the families of text that names none from now on. */
    static void setApp(String families) {
        String now = families == null ? "" : families;
        if (now.equals(app)) return;
        app = now;
        made.clear();
        generation++;
    }

    /** The families in a list such as `Inter, 'Noto Sans SC', serif`, most wanted first. */
    static ArrayList<String> names(String families) {
        ArrayList<String> out = new ArrayList<>();
        if (families == null) return out;
        for (String part : families.split(",")) {
            String n = part.trim();
            if (n.length() >= 2 && (n.charAt(0) == '\'' || n.charAt(0) == '"') && n.charAt(n.length() - 1) == n.charAt(0)) n = n.substring(1, n.length() - 1).trim();
            if (!n.isEmpty()) out.add(n);
        }
        return out;
    }

    /** The system's family for one of CSS's generic names, or for a name of its own; null when it has none. */
    private static Typeface system(String name) {
        switch (name.toLowerCase(Locale.ROOT)) {
            case "system-ui": case "ui-sans-serif": case "sans-serif": case "-apple-system": return Typeface.SANS_SERIF;
            case "serif": case "ui-serif": return Typeface.SERIF;
            case "monospace": case "ui-monospace": return Typeface.MONOSPACE;
            case "ui-rounded": return Typeface.create("sans-serif-rounded", Typeface.NORMAL);
            case "cursive": return Typeface.create("cursive", Typeface.NORMAL);
            case "fantasy": return Typeface.create("casual", Typeface.NORMAL);
            default: return null;
        }
    }

    /** The app's own file of `family` nearest to regular, for drawing its glyphs by their names; null without one. */
    static Face regular(String family) { return family == null ? null : nearest(family, 400, false); }
    /** The face of `family` nearest to the weight and slant, or null when the app has no such family. */
    private static Face nearest(String family, int weight, boolean italic) {
        ArrayList<Face> faces = own.get(family.toLowerCase(Locale.ROOT));
        if (faces == null || faces.isEmpty()) return null;
        Face best = null;
        int score = Integer.MAX_VALUE;
        for (Face f : faces) {
            int s = Math.abs(f.weight - weight) + (f.italic == italic ? 0 : 2000);
            if (s < score) { score = s; best = f; }
        }
        return best;
    }

    /**
     * The typeface for these families (the app's when empty), at this weight, upright or slanted; `mono` is the
     * system's monospaced one, as Apple gives it for `mono`.
     */
    static Typeface face(String families, int weight, boolean italic, boolean mono) {
        scan(Vein.context);
        int w = Math.max(1, Math.min(1000, weight == 0 ? 400 : weight));
        String list = mono ? "monospace" : families == null || families.isEmpty() ? app : families;
        String key = list + "|" + w + "|" + italic;
        Typeface t = made.get(key);
        if (t != null) return t;
        t = resolve(names(list), w, italic);
        made.put(key, t);
        return t;
    }
    private static Typeface resolve(ArrayList<String> names, int w, boolean italic) {
        if (Build.VERSION.SDK_INT >= 29 && names.size() > 1) {
            Typeface chain = chain(names, w, italic);
            if (chain != null) return chain;
        }
        for (String n : names) {
            Face f = nearest(n, w, italic);
            if (f != null) return Typeface.create(f.typeface, w, italic);
            Typeface s = system(n);
            if (s == null) {
                Typeface named = Typeface.create(n, Typeface.NORMAL);
                // A name the system does not know gives its default: then the next name is tried.
                if (named != null && !named.equals(Typeface.DEFAULT)) s = named;
            }
            if (s != null) return Typeface.create(s, w, italic);
        }
        return Typeface.create(Typeface.DEFAULT, w, italic);
    }
    /** A character the first family lacks comes from the next (Android 10 and later), the system's at the end. */
    private static Typeface chain(ArrayList<String> names, int w, boolean italic) {
        try {
            Typeface.CustomFallbackBuilder b = null;
            String generic = "sans-serif";
            for (String n : names) {
                Face f = nearest(n, w, italic);
                if (f == null) {
                    if (system(n) != null) { generic = n.toLowerCase(Locale.ROOT).contains("serif") && !n.toLowerCase(Locale.ROOT).contains("sans") ? "serif" : n.toLowerCase(Locale.ROOT).contains("mono") ? "monospace" : "sans-serif"; break; }
                    continue;
                }
                android.graphics.fonts.Font.Builder fb = f.asset != null ? new android.graphics.fonts.Font.Builder(Vein.context.getAssets(), f.asset) : new android.graphics.fonts.Font.Builder(new File(f.file));
                android.graphics.fonts.Font font = fb.setWeight(f.weight).setSlant(f.italic ? android.graphics.fonts.FontStyle.FONT_SLANT_ITALIC : android.graphics.fonts.FontStyle.FONT_SLANT_UPRIGHT).build();
                android.graphics.fonts.FontFamily fam = new android.graphics.fonts.FontFamily.Builder(font).build();
                if (b == null) b = new Typeface.CustomFallbackBuilder(fam); else b.addCustomFallback(fam);
            }
            if (b == null) return null;
            b.setSystemFallback(generic);
            b.setStyle(new android.graphics.fonts.FontStyle(w, italic ? android.graphics.fonts.FontStyle.FONT_SLANT_ITALIC : android.graphics.fonts.FontStyle.FONT_SLANT_UPRIGHT));
            return b.build();
        } catch (Exception e) {
            return null;
        }
    }

    /** Whether the face itself slants, so that a slant is not added on top. */
    static boolean slants(Typeface t) { return t != null && t.isItalic(); }

    // ---- What a font file says of itself: its family, weight and slant (OpenType's `name`, `OS/2` and `head`)

    static final class Info { String family; int weight = 400; boolean italic; }

    static Info info(byte[] b) {
        try {
            int base = 0;
            if (b.length >= 16 && u32(b, 0) == 0x74746366) base = (int) u32(b, 12); // 'ttcf': the first font
            int tables = u16(b, base + 4);
            int name = -1, os2 = -1, head = -1;
            for (int i = 0; i < tables; i++) {
                int at = base + 12 + i * 16;
                long tag = u32(b, at);
                int off = (int) u32(b, at + 8);
                if (tag == 0x6E616D65) name = off;       // 'name'
                else if (tag == 0x4F532F32) os2 = off;   // 'OS/2'
                else if (tag == 0x68656164) head = off;  // 'head'
            }
            if (name < 0) return null;
            Info info = new Info();
            info.family = family(b, name);
            if (info.family == null || info.family.isEmpty()) return null;
            if (os2 >= 0 && os2 + 64 <= b.length) {
                info.weight = Math.max(1, Math.min(1000, u16(b, os2 + 4)));
                info.italic = (u16(b, os2 + 62) & 1) != 0;
            } else if (head >= 0 && head + 46 <= b.length) {
                int style = u16(b, head + 44);
                info.weight = (style & 1) != 0 ? 700 : 400;
                info.italic = (style & 2) != 0;
            }
            return info;
        } catch (RuntimeException e) {
            return null;
        }
    }
    /** The typographic family (name 16) or else the family (name 1), Windows' in English first. */
    private static String family(byte[] b, int table) {
        int count = u16(b, table + 2), strings = table + u16(b, table + 4);
        String best = null;
        int score = -1;
        for (int i = 0; i < count; i++) {
            int r = table + 6 + i * 12;
            int platform = u16(b, r), lang = u16(b, r + 4), id = u16(b, r + 6), len = u16(b, r + 8), off = u16(b, r + 10);
            if (id != 1 && id != 16) continue;
            if (strings + off + len > b.length) continue;
            String s;
            if (platform == 3 || platform == 0) s = new String(b, strings + off, len, StandardCharsets.UTF_16BE);
            else if (platform == 1) s = new String(b, strings + off, len, StandardCharsets.ISO_8859_1);
            else continue;
            int sc = (id == 16 ? 4 : 0) + (platform == 3 && lang == 0x409 ? 2 : platform == 3 || platform == 0 ? 1 : 0);
            if (sc > score) { score = sc; best = s.trim(); }
        }
        return best;
    }
    private static int u16(byte[] b, int at) { return ((b[at] & 0xFF) << 8) | (b[at + 1] & 0xFF); }
    private static long u32(byte[] b, int at) { return ((long) u16(b, at) << 16) | u16(b, at + 2); }
}
