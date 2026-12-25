package io.github.atresnjo.vein;

import android.graphics.BitmapShader;
import android.graphics.LinearGradient;
import android.graphics.RuntimeShader;
import android.graphics.Shader;
import android.graphics.Bitmap;
import android.util.Log;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;

/**
 * Metal's shading language, which an app writes its shaders in, to Android's (AGSL). Most of the two is the same; what
 * differs is changed word by word. `Program` is one that compiled, from Android 13 (API 33).
 *
 * AGSL has less than Metal, and a source that needs it does not compile, which the log says: numbers without a sign and
 * work on bits, `dfdx`, `dfdy` and `fwidth`, `while` and loops whose end is not a constant, arrays with their values,
 * `#if`, and `discard_fragment`.
 */
final class VeinDrawShader {
    private VeinDrawShader() {}

    private static final int WORD = 0, NUMBER = 1, SIGN = 2;
    private static final class Token {
        String space, text; int is; // what stands before it, and itself
        Token(String space, String text, int is) { this.space = space; this.text = text; this.is = is; }
        Token copy() { return new Token(space, text, is); }
        boolean opens() { return text.equals("(") || text.equals("[") || text.equals("{"); }
        boolean closes() { return text.equals(")") || text.equals("]") || text.equals("}"); }
    }
    private static final String[] LONG = {"<<=", ">>=", "...", "::", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "##"};
    private static boolean wordly(char c) { return c < 128 && (Character.isLetterOrDigit(c) || c == '_'); }
    private static List<Token> cut(String s) {
        ArrayList<Token> out = new ArrayList<>();
        StringBuilder space = new StringBuilder();
        for (int i = 0, n = s.length(); i < n; ) {
            char c = s.charAt(i), next = i + 1 < n ? s.charAt(i + 1) : 0;
            int to = i, is = SIGN;
            if (Character.isWhitespace(c)) { space.append(c); i++; continue; }
            if (c == '\\' && (next == '\n' || next == '\r')) { space.append(' '); i += 2; continue; }
            if (c == '/' && next == '/') { while (i < n && s.charAt(i) != '\n') i++; continue; }
            if (c == '/' && next == '*') {
                int end = s.indexOf("*/", i + 2);
                space.append(' ');
                for (end = end < 0 ? n : end + 2; i < end; i++) if (s.charAt(i) == '\n') space.append('\n');
                continue;
            }
            if (c >= '0' && c <= '9' || c == '.' && next >= '0' && next <= '9') {
                boolean hex = c == '0' && (next == 'x' || next == 'X');
                while (to < n && (wordly(s.charAt(to)) || s.charAt(to) == '.' || !hex && (s.charAt(to) == '+' || s.charAt(to) == '-') && (s.charAt(to - 1) == 'e' || s.charAt(to - 1) == 'E'))) to++;
                is = NUMBER;
            } else if (wordly(c)) { while (to < n && wordly(s.charAt(to))) to++; is = WORD; }
            else { to = i + 1; for (String l : LONG) if (s.startsWith(l, i)) { to = i + l.length(); break; } }
            out.add(new Token(space.toString(), s.substring(i, to), is));
            space.setLength(0);
            i = to;
        }
        out.add(new Token(space.toString(), "", SIGN));
        return out;
    }
    private static Token word(String s) { return new Token("", s, WORD); }
    private static Token sign(String s) { return new Token("", s, SIGN); }

    // ---- Words

    private static final HashMap<String, String> NAMES = new HashMap<>();
    /** Words that mean something in AGSL and nothing in Metal: an app may have a variable of that name. */
    private static final HashSet<String> TAKEN = new HashSet<>(Arrays.asList("in", "out", "inout", "uniform", "layout", "highp", "mediump", "lowp", "flat", "buffer", "sample", "common", "partition", "active", "filter", "input",
        "output", "shader", "blender", "colorFilter", "workgroup", "readonly", "writeonly", "attribute", "varying", "precision", "invariant", "resource", "superp", "noinline", "noperspective", "patch", "subroutine", "interface", "external",
        "extern", "fixed", "half", "mod", "unpremul", "premul", "inversesqrt", "dFdx", "dFdy", "fwidth", "lessThan", "greaterThan", "equal", "vec2", "vec3", "vec4", "mat2", "mat3", "mat4", "ivec2", "ivec3", "ivec4", "bvec2", "bvec3", "bvec4", "sampler2D", "texture"));
    private static void names(String... pairs) { for (int i = 0; i < pairs.length; i += 2) NAMES.put(pairs[i], pairs[i + 1]); }
    static {
        names("fabs", "abs", "fmin", "min", "fmax", "max", "powr", "pow", "atan2", "atan", "rsqrt", "inversesqrt", "fmod", "vein_fmod", "trunc", "vein_trunc", "rint", "vein_round", "round", "vein_round", "sinh", "vein_sinh",
            "cosh", "vein_cosh", "tanh", "vein_tanh", "log10", "vein_log10", "exp10", "vein_exp10", "sincos", "vein_sincos", "select", "vein_select", "fma", "vein_fma", "min3", "vein_min3", "max3", "vein_max3", "median3", "vein_median3",
            "length_squared", "vein_length_squared", "distance_squared", "vein_distance_squared", "fdim", "vein_fdim", "absdiff", "vein_absdiff", "copysign", "vein_copysign", "sinpi", "vein_sinpi", "cospi", "vein_cospi", "tanpi", "vein_tanpi",
            "M_PI_F", "3.14159265", "M_PI_H", "3.14159265", "M_PI_2_F", "1.57079633", "M_PI_4_F", "0.785398163", "M_1_PI_F", "0.318309886", "M_2_PI_F", "0.636619772", "M_2_SQRTPI_F", "1.12837917", "M_E_F", "2.71828183", "M_SQRT2_F", "1.41421356",
            "M_SQRT1_2_F", "0.707106781", "M_LN2_F", "0.693147181", "M_LN10_F", "2.30258509", "M_LOG2E_F", "1.44269504", "M_LOG10E_F", "0.434294482", "MAXFLOAT", "3.4e38", "FLT_MAX", "3.4e38", "FLT_MIN", "1.17549435e-38", "FLT_EPSILON", "1.1920929e-7",
            "size_t", "int", "ptrdiff_t", "int", "int8_t", "int", "int16_t", "int", "int32_t", "int", "uint8_t", "int", "uint16_t", "int", "uint32_t", "int");
        // Types with fewer bits than 32 are as wide as the others, and all whole numbers have a sign.
        for (String end : new String[] {"", "2", "3", "4"}) {
            for (String t : new String[] {"half", "packed_float", "packed_half"}) NAMES.put(t + end, "float" + end);
            for (String t : new String[] {"short", "char", "uint", "ushort", "uchar"}) NAMES.put(t + end, "int" + end);
        }
        for (int a = 2; a < 5; a++) for (int b = 2; b < 5; b++) NAMES.put("half" + a + "x" + b, "float" + a + "x" + b);
    }
    /** Functions AGSL does not have, for numbers and vectors: T is the type, B its truth. */
    private static final String[][] MORE = {
        {"vein_trunc", "T vein_trunc(T x) { return sign(x) * floor(abs(x)); }"},
        {"vein_fmod", "T vein_fmod(T a, T b) { T q = a / b; return a - b * (sign(q) * floor(abs(q))); }", "T vein_fmod(T a, float b) { return vein_fmod(a, T(b)); }"},
        {"vein_round", "T vein_round(T x) { return floor(x + 0.5); }"},
        {"vein_sinh", "T vein_sinh(T x) { return (exp(x) - exp(-x)) * 0.5; }"},
        {"vein_cosh", "T vein_cosh(T x) { return (exp(x) + exp(-x)) * 0.5; }"},
        {"vein_tanh", "T vein_tanh(T x) { T a = clamp(x, T(-20.0), T(20.0)); return (exp(a) - exp(-a)) / (exp(a) + exp(-a)); }"},
        {"vein_log10", "T vein_log10(T x) { return log(x) * 0.434294482; }"},
        {"vein_exp10", "T vein_exp10(T x) { return exp(x * 2.30258509); }"},
        {"vein_sincos", "T vein_sincos(T x, out T c) { c = cos(x); return sin(x); }"},
        {"vein_select", "T vein_select(T a, T b, bool c) { return c ? b : a; }", "T vein_select(T a, T b, B c) { return mix(a, b, T(c)); }"},
        {"vein_fma", "T vein_fma(T a, T b, T c) { return a * b + c; }"},
        {"vein_min3", "T vein_min3(T a, T b, T c) { return min(a, min(b, c)); }"},
        {"vein_max3", "T vein_max3(T a, T b, T c) { return max(a, max(b, c)); }"},
        {"vein_median3", "T vein_median3(T a, T b, T c) { return max(min(a, b), min(max(a, b), c)); }"},
        {"vein_length_squared", "float vein_length_squared(T a) { return dot(a, a); }"},
        {"vein_distance_squared", "float vein_distance_squared(T a, T b) { return dot(a - b, a - b); }"},
        {"vein_fdim", "T vein_fdim(T a, T b) { return max(a - b, T(0.0)); }"},
        {"vein_absdiff", "T vein_absdiff(T a, T b) { return abs(a - b); }"},
        {"vein_copysign", "T vein_copysign(T a, T b) { return abs(a) * (step(T(0.0), b) * 2.0 - 1.0); }"},
        {"vein_sinpi", "T vein_sinpi(T a) { return sin(a * 3.14159265); }"},
        {"vein_cospi", "T vein_cospi(T a) { return cos(a * 3.14159265); }"},
        {"vein_tanpi", "T vein_tanpi(T a) { return tan(a * 3.14159265); }"},
    };
    private static boolean typed(String s) {
        for (String k : new String[] {"float", "int", "bool"}) if (s.startsWith(k)) { String e = s.substring(k.length()); if (e.isEmpty() || e.matches("[2-4](x[2-4])?")) return true; }
        return false;
    }

    // ---- One pass over the words

    private static final class Changer {
        final List<Token> t;
        final int count;
        Changer(String source, int count) { t = cut(source); this.count = count; }
        boolean has(int i, String s) { return i >= 0 && i < t.size() && t.get(i).text.equals(s); }
        boolean word(int i) { return i >= 0 && i < t.size() && t.get(i).is == WORD; }
        int closing(int i) {
            int deep = 0;
            for (; i < t.size(); i++) { if (t.get(i).opens()) deep++; else if (t.get(i).closes() && --deep == 0) return i; }
            return t.size() - 1;
        }
        void drop(int from, int to) {
            if (to <= from) return;
            StringBuilder left = new StringBuilder();
            for (int i = from; i < to; i++) for (char c : t.get(i).space.toCharArray()) if (c == '\n') left.append(c);
            t.subList(from, to).clear();
            if (from < t.size()) { Token n = t.get(from); n.space = left + (n.space.isEmpty() ? " " : n.space); }
        }
        void put(int i, Token... more) { if (i < t.size()) { more[0].space = t.get(i).space; t.get(i).space = ""; } t.addAll(i, Arrays.asList(more)); }

        // #define, which AGSL has not: what it stands for goes where its name is.
        private final class Macro { ArrayList<String> takes; List<Token> body; }
        void lines() {
            HashMap<String, Macro> all = new HashMap<>();
            for (int i = 0; i < t.size(); i++) {
                if (!has(i, "#")) continue;
                int to = i + 1;
                while (to < t.size() - 1 && t.get(to).space.indexOf('\n') < 0) to++;
                if (has(i + 1, "define") && to > i + 2) {
                    Macro m = new Macro();
                    int at = i + 3;
                    if (at < to && has(at, "(") && t.get(at).space.isEmpty()) {
                        m.takes = new ArrayList<>();
                        for (at++; at < to && !has(at, ")"); at++) if (word(at)) m.takes.add(t.get(at).text);
                        at++;
                    }
                    m.body = new ArrayList<>(t.subList(Math.min(at, to), to));
                    all.put(t.get(i + 2).text, m);
                }
                drop(i--, to);
            }
            if (all.isEmpty()) return;
            for (int i = 0, made = 0; i < t.size() && made < 20000; i++) {
                Macro m = word(i) && !has(i - 1, ".") ? all.get(t.get(i).text) : null;
                if (m == null || m.takes != null && !has(i + 1, "(")) continue;
                HashMap<String, List<Token>> given = new HashMap<>();
                int end = i + 1;
                if (m.takes != null) {
                    int close = closing(i + 1), from = i + 2, deep = 0, n = 0;
                    for (int k = from; k <= close; k++) {
                        if (deep == 0 && (k == close || has(k, ","))) { if (n < m.takes.size()) given.put(m.takes.get(n++), new ArrayList<>(t.subList(from, k))); from = k + 1; }
                        else if (t.get(k).opens()) deep++;
                        else if (t.get(k).closes()) deep--;
                    }
                    end = close + 1;
                }
                ArrayList<Token> out = new ArrayList<>();
                String own = t.get(i).text;
                for (Token b : m.body) { List<Token> g = given.get(b.text); if (g == null) { if (!b.text.equals(own)) out.add(b.copy()); } else for (Token x : g) out.add(x.copy()); }
                if (!out.isEmpty()) out.get(0).space = t.get(i).space;
                t.subList(i, end).clear();
                t.addAll(i, out);
                made += out.size() + 1;
                i--; // what it stands for may have others
            }
        }

        /** The names of Metal's library. */
        void library() {
            for (int i = 0; i < t.size(); i++) {
                if (has(i, "using") && has(i + 1, "namespace")) { int to = i; while (to < t.size() - 1 && !has(to, ";")) to++; drop(i--, to + 1); }
                else if ((has(i, "metal") || has(i, "fast") || has(i, "precise") || has(i, "math") || has(i, "simd")) && has(i + 1, "::")) { drop(i, i + 2); i--; }
                else if (has(i, "[") && has(i + 1, "[")) { int to = closing(i); if (has(to - 1, "]")) drop(i--, to + 1); }
                else if (has(i, "vec") && has(i + 1, "<") && has(i + 3, ",") && has(i + 5, ">")) { t.get(i).text = t.get(i + 2).text + t.get(i + 4).text; t.subList(i + 1, i + 6).clear(); }
                else if (has(i, "static_cast") && has(i + 1, "<") && has(i + 3, ">")) { t.get(i).text = t.get(i + 2).text; t.subList(i + 1, i + 4).clear(); }
            }
        }

        private boolean place(int i) {
            for (String s : new String[] {"constant", "thread", "device", "threadgroup", "constexpr", "const", "static", "inline", "restrict", "volatile"}) if (has(i, s)) return true;
            return false;
        }
        /** Where things are kept, pointers and references. An app's numbers are at a place that is counted from their first. */
        void places() {
            HashSet<String> pointers = new HashSet<>(); // of the function around, to the app's numbers
            boolean shade = false;
            for (int i = 0, deep = 0, round = 0; i < t.size(); i++) {
                if (has(i, "{")) deep++;
                else if (has(i, "}")) { if (--deep == 0) pointers.clear(); }
                else if (has(i, "(")) round++;
                else if (has(i, ")")) round--;
                else if (has(i, ";") && deep == 0) pointers.clear();
                if (!word(i)) continue;
                if (deep == 0 && round == 0 && has(i + 1, "(")) shade = has(i, "shade");
                if (place(i)) {
                    boolean still = false, writes = false;
                    int to = i;
                    for (; place(to); to++) { if (has(to, "constant") || has(to, "constexpr") || has(to, "const")) still = true; if (has(to, "thread")) writes = true; }
                    if (!word(to)) continue;
                    int after = to + 1;
                    for (; place(after); after++) if (has(after, "const") || has(after, "constant")) still = true; // `float const &x`
                    boolean points = has(after, "*"), refers = has(after, "&");
                    if (points || refers) {
                        int name = after + 1;
                        while (place(name)) name++;
                        if (points && name < t.size()) { pointers.add(t.get(name).text); t.get(to).text = "int"; }
                        drop(to + 1, name);
                        drop(i, to);
                        if (refers && writes && !still) put(i, VeinDrawShader.word("inout"), new Token(" ", "", SIGN));
                        continue;
                    }
                    drop(to + 1, after);
                    boolean function = deep == 0 && round == 0 && has(to + 2, "("), whole = has(to, "int") && has(to + 2, "=") && t.get(to + 3).is == NUMBER && has(to + 4, ";");
                    drop(i, to);
                    // A constant there is known before it runs: in a function that is only a number, such as the end of a loop.
                    if (still && !function && round == 0 && (deep == 0 || whole)) put(i++, VeinDrawShader.word("const"), new Token(" ", "", SIGN));
                    continue;
                }
                // A reference without a place, as helpers of plain C++ have it.
                if (round > 0 && has(i + 1, "&") && word(i + 2) && (has(i + 3, ",") || has(i + 3, ")")) && (has(i - 1, "(") || has(i - 1, ","))) {
                    drop(i + 1, i + 2);
                    put(i, VeinDrawShader.word("inout"), new Token(" ", "", SIGN));
                    i += 2;
                    continue;
                }
                if (!pointers.contains(t.get(i).text) || has(i - 1, ".")) continue;
                if (has(i + 1, "[")) {
                    // `u[n]` is `vein_at(u + int(n))`, and the app's own numbers by a place that is written there are at hand.
                    int to = closing(i + 1);
                    if (shade && to == i + 3 && t.get(i + 2).text.matches("[0-9]+") && Integer.parseInt(t.get(i + 2).text) < count) { t.get(i).text = "vein_numbers"; continue; }
                    t.get(to).text = ")";
                    put(to, sign(")"));
                    t.get(i + 1).text = "(";
                    put(i + 1, sign("+"), VeinDrawShader.word("int"));
                    put(i, VeinDrawShader.word("vein_at"), sign("("));
                    round += 2;
                    i += 5;
                } else if (has(i - 1, "*") && (i < 2 || t.get(i - 2).is == SIGN && !t.get(i - 2).closes() || has(i - 2, "return"))) {
                    put(i + 1, sign(")"));
                    t.get(i - 1).text = "(";
                    put(i - 1, VeinDrawShader.word("vein_at"));
                    round++;
                    i++;
                }
            }
        }

        void words() {
            // What the app calls its own functions may be the name of one there.
            HashSet<String> own = new HashSet<>();
            for (int i = 0, deep = 0; i + 2 < t.size(); i++) {
                if (t.get(i).opens()) deep++; else if (t.get(i).closes() && deep > 0) deep--;
                if (deep == 0 && word(i) && word(i + 1) && has(i + 2, "(") && !has(i + 1, "shade")) own.add(t.get(i + 1).text);
            }
            for (int i = 0; i < t.size(); i++) {
                Token w = t.get(i);
                if (w.is == NUMBER) {
                    if (w.text.startsWith("0x") || w.text.startsWith("0X")) { try { w.text = Integer.toString((int) Long.parseLong(w.text.substring(2).replaceAll("[uUlL]+$", ""), 16)); } catch (NumberFormatException e) { /* as it is */ } }
                    else w.text = w.text.replaceAll("[fFhHuUlL]+$", "");
                    continue;
                }
                if (w.is != WORD || has(i - 1, ".") || w.text.equals("inout")) continue;
                String to = NAMES.get(w.text);
                if (own.contains(w.text)) w.text += "_v"; else if (to != null) w.text = to; else if (TAKEN.contains(w.text)) w.text += "_v";
            }
        }
        /** `(float2)x` is `float2(x)`. */
        void casts() {
            for (int i = 0; i + 3 < t.size(); i++) {
                if (!has(i, "(") || !has(i + 2, ")") || !word(i + 1) || !typed(t.get(i + 1).text) || word(i - 1) && !has(i - 1, "return")) continue;
                int end = i + 3;
                while (has(end, "-") || has(end, "+") || has(end, "!")) end++;
                if (t.get(end).is == SIGN && !has(end, "(")) continue;
                for (boolean more = true; more; ) { end = has(end, "(") ? closing(end) + 1 : end + 1; while (has(end, "(") || has(end, "[")) end = closing(end) + 1; more = has(end, "."); if (more) end++; }
                put(end, sign(")"));
                t.get(i + 1).space = t.get(i).space;
                t.get(i + 2).text = "(";
                t.remove(i);
            }
        }
    }

    private static final String[] PICTURES = {"content", "backdrop", "from", "to"};
    /** A source of the app for `RuntimeShader`, with `count` numbers. */
    static String translated(String source, int count) {
        Changer c = new Changer(source, count);
        c.lines();
        c.library();
        c.places();
        c.words();
        c.casts();
        HashSet<String> used = new HashSet<>();
        for (Token w : c.t) if (w.is == WORD) used.add(w.text);
        StringBuilder out = new StringBuilder("uniform float2 vein_size; uniform float2 vein_pointer; uniform float vein_time; uniform float vein_scale; uniform float vein_pressed; uniform float vein_progress; uniform float vein_overflow;\n");
        out.append("uniform float vein_numbers[").append(Math.max(1, count)).append("];\n");
        out.append("struct Vein { float2 size; float time; float scale; float2 pointer; float pressed; float progress; float overflow; float spare; };\n");
        if (used.contains("vein_at")) out.append("float vein_at(int i) { for (int k = 0; k < ").append(Math.max(1, count)).append("; k++) { if (k == i) return vein_numbers[k]; } return 0.0; }\n");
        for (String name : PICTURES)
            out.append("uniform shader vein_").append(name).append(";\nfloat4 sample_").append(name).append("(float2 uv) { float2 p = uv * vein_size + vein_overflow; float2 all = vein_size + 2.0 * vein_overflow; if (p.x < 0.0 || p.y < 0.0 || p.x > all.x || p.y > all.y) return float4(0.0); float4 c = float4(vein_")
                .append(name).append(".eval(p * vein_scale)); return c.a > 0.0 ? float4(c.rgb / c.a, c.a) : float4(0.0); }\n");
        for (String[] m : MORE) {
            if (!used.contains(m[0])) continue;
            for (String type : new String[] {"float", "float2", "float3", "float4"}) for (int i = 1; i < m.length; i++) {
                if (type.equals("float") && i > 1) continue; // it is the same
                out.append(m[i].replaceAll("\\bT\\b", type).replaceAll("\\bB\\b", type.replace("float", "bool"))).append('\n');
            }
        }
        for (Token w : c.t) out.append(w.space).append(w.text);
        return out.append("\nhalf4 main(float2 at) {\n  Vein v; v.size = vein_size; v.time = vein_time; v.scale = vein_scale; v.pointer = vein_pointer; v.pressed = vein_pressed; v.progress = vein_progress; v.overflow = vein_overflow; v.spare = 0.0;\n"
            + "  float4 c = saturate(shade((at / vein_scale - vein_overflow) / vein_size, v, 0));\n  return half4(half3(c.rgb * c.a), half(c.a));\n}\n").toString();
    }

    // ---- What runs, from API 33

    /** What a shader reads of the node or the window it is over. */
    static final class Look { float w, h, time, x = -1, y = -1, pressed, progress, reach; }

    static final class Program {
        private final RuntimeShader shader;
        private final int count;
        private Program(RuntimeShader s, int count) { shader = s; this.count = count; clear(); }
        private static Shader none() { return new LinearGradient(0, 0, 1, 0, 0, 0, Shader.TileMode.CLAMP); }
        private void clear() { for (String p : PICTURES) shader.setInputShader("vein_" + p, none()); }
        /** The picture `from` or `to`, of the size its box has with its reach; null for a clear one. */
        void picture(String name, Bitmap b) {
            if (b == null) { shader.setInputShader("vein_" + name, none()); return; }
            BitmapShader s = new BitmapShader(b, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
            s.setFilterMode(BitmapShader.FILTER_MODE_LINEAR);
            shader.setInputShader("vein_" + name, s);
        }
        RuntimeShader with(Look l, float[] numbers) {
            shader.setFloatUniform("vein_size", Math.max(l.w, 0.01f), Math.max(l.h, 0.01f));
            shader.setFloatUniform("vein_pointer", l.x, l.y);
            shader.setFloatUniform("vein_time", l.time);
            shader.setFloatUniform("vein_scale", VeinDraw.density());
            shader.setFloatUniform("vein_pressed", l.pressed);
            shader.setFloatUniform("vein_progress", l.progress);
            shader.setFloatUniform("vein_overflow", l.reach);
            shader.setFloatUniform("vein_numbers", Arrays.copyOf(numbers, Math.max(1, count)));
            return shader;
        }
    }
    /** AGSL by the app's source, "" for one that does not compile. */
    private static final HashMap<String, String> known = new HashMap<>();
    /** A program of the app's source for one that draws it; null when it does not compile, or below API 33. Any thread. */
    static Program program(String source, int count) {
        if (source.isEmpty()) return null;
        if (android.os.Build.VERSION.SDK_INT < 33) { VeinDraw.notYet("shaders below Android 13"); return null; }
        String key = count + ":" + source, text;
        synchronized (known) { text = known.get(key); }
        if (text != null && text.isEmpty()) return null;
        try {
            if (text == null) text = translated(source, count);
            Program p = new Program(new RuntimeShader(text), count);
            synchronized (known) { known.put(key, text); }
            return p;
        } catch (RuntimeException e) {
            Log.w("vein", "a shader did not compile: " + e.getMessage());
            synchronized (known) { known.put(key, ""); }
            return null;
        }
    }
}
