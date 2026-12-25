// Metal's shading language to Direct3D's. Most of the two is the same. What differs is changed word by word; matrices,
// which one keeps by columns and the other by rows, need to be found in the expressions they are multiplied in.
#include "hlsl.h"
#include <cctype>
#include <cstring>
#include <initializer_list>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vein::art {
namespace {

enum class Is : uint8_t { Word, Number, Sign };
struct Token {
    std::string space, text; // what stands before it, and itself
    Is is = Is::Sign;
};
using Tokens = std::vector<Token>;

Tokens cut(std::string_view s) {
    Tokens out;
    std::string space;
    size_t i = 0;
    auto put = [&](size_t to, Is is) { out.push_back({std::move(space), std::string(s.substr(i, to - i)), is}); space.clear(); i = to; };
    auto word = [](char c) { return std::isalnum(uint8_t(c)) || c == '_'; };
    while (i < s.size()) {
        const char c = s[i], next = i + 1 < s.size() ? s[i + 1] : 0;
        if (std::isspace(uint8_t(c))) { space += c; i++; }
        else if (c == '\\' && (next == '\n' || next == '\r')) { space += c; i++; }
        else if (c == '/' && next == '/') { while (i < s.size() && s[i] != '\n') i++; }
        else if (c == '/' && next == '*') {
            const size_t end = s.find("*/", i + 2), to = end == s.npos ? s.size() : end + 2;
            space += ' ';
            for (; i < to; i++) if (s[i] == '\n') space += '\n';
        } else if (std::isdigit(uint8_t(c)) || (c == '.' && std::isdigit(uint8_t(next)))) {
            size_t to = i;
            const bool hex = c == '0' && (next == 'x' || next == 'X');
            while (to < s.size() && (word(s[to]) || s[to] == '.' || (!hex && (s[to] == '+' || s[to] == '-') && (s[to - 1] == 'e' || s[to - 1] == 'E')))) to++;
            put(to, Is::Number);
        } else if (word(c)) {
            size_t to = i;
            while (to < s.size() && word(s[to])) to++;
            put(to, Is::Word);
        } else {
            static const char *const LONG[] = {"<<=", ">>=", "...", "::", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "##"};
            size_t n = 1;
            for (const char *one : LONG) if (s.substr(i, strlen(one)) == one) { n = strlen(one); break; }
            put(i + n, Is::Sign);
        }
    }
    out.push_back({std::move(space), "", Is::Sign});
    return out;
}
std::string joined(const Tokens &t, size_t from, size_t to) {
    std::string out;
    for (size_t i = from; i < to; i++) { out += t[i].space; out += t[i].text; }
    return out;
}
bool opens(const Token &t) { return t.text == "(" || t.text == "[" || t.text == "{"; }
bool closes(const Token &t) { return t.text == ")" || t.text == "]" || t.text == "}"; }
/// Where what opens at `i` closes, or the end.
size_t closing(const Tokens &t, size_t i) {
    int deep = 0;
    for (; i < t.size(); i++) { if (opens(t[i])) deep++; else if (closes(t[i]) && --deep == 0) return i; }
    return t.size() - 1;
}

// ---- Words

/// What has another name there. Types with fewer bits than 32 are as wide as the others.
const std::unordered_map<std::string, std::string> &names() {
    static const auto &all = *new std::unordered_map<std::string, std::string>{
        {"mix", "lerp"}, {"fract", "frac"}, {"dfdx", "ddx"}, {"dfdy", "ddy"}, {"pow", "vein_pow"}, {"powr", "vein_pow"}, {"rint", "round"},
        {"fabs", "abs"}, {"fmin", "min"}, {"fmax", "max"}, {"fma", "mad"}, {"sincos", "vein_sincos"}, {"popcount", "countbits"}, {"reverse_bits", "reversebits"},
        {"half", "float"}, {"half2", "float2"}, {"half3", "float3"}, {"half4", "float4"}, {"packed_float2", "float2"}, {"packed_float3", "float3"}, {"packed_float4", "float4"},
        {"packed_half2", "float2"}, {"packed_half3", "float3"}, {"packed_half4", "float4"},
        {"half2x2", "float2x2"}, {"half3x3", "float3x3"}, {"half4x4", "float4x4"}, {"half2x3", "float2x3"}, {"half3x2", "float3x2"}, {"half2x4", "float2x4"}, {"half4x2", "float4x2"}, {"half3x4", "float3x4"}, {"half4x3", "float4x3"},
        {"short", "int"}, {"short2", "int2"}, {"short3", "int3"}, {"short4", "int4"}, {"char", "int"}, {"char2", "int2"}, {"char3", "int3"}, {"char4", "int4"},
        {"ushort", "uint"}, {"ushort2", "uint2"}, {"ushort3", "uint3"}, {"ushort4", "uint4"}, {"uchar", "uint"}, {"uchar2", "uint2"}, {"uchar3", "uint3"}, {"uchar4", "uint4"},
        {"int8_t", "int"}, {"int16_t", "int"}, {"int32_t", "int"}, {"uint8_t", "uint"}, {"uint16_t", "uint"}, {"uint32_t", "uint"}, {"size_t", "uint"}, {"ptrdiff_t", "int"}};
    return all;
}
/// Words that mean something there and nothing in Metal: an app may have a variable of that name.
bool taken(std::string word) {
    static const auto &all = *new std::unordered_set<std::string>{
        "asm", "asm_fragment", "blendstate", "buffer", "cbuffer", "centroid", "column_major", "compile", "compile_fragment", "compileshader", "computeshader", "consumestructuredbuffer", "decl", "depthstencilstate", "depthstencilview", "domainshader",
        "dword", "export", "extern", "fxgroup", "geometryshader", "groupshared", "hullshader", "in", "inout", "inputpatch", "interface", "line", "lineadj", "linear", "linestream", "matrix", "min10float", "min12int", "min16float", "min16int", "min16uint",
        "nointerpolation", "noperspective", "out", "outputpatch", "packoffset", "pass", "pixelfragment", "pixelshader", "point", "pointstream", "precise", "rasterizerstate", "register", "rendertargetview", "row_major", "sample", "sampler", "samplerstate",
        "shared", "snorm", "stateblock", "stateblock_state", "string", "structuredbuffer", "tbuffer", "technique", "technique10", "technique11", "texture", "triangle", "triangleadj", "trianglestream", "uniform", "unorm", "vector", "vertexfragment", "vertexshader",
        // Functions of its own that a helper of an app is likely to be called.
        "abort", "clip", "ddx", "ddy", "degrees", "dst", "frac", "lerp", "lit", "mad", "mul", "noise", "radians", "rcp", "tex2d", "texture2d"};
    for (char &c : word) c = char(std::tolower(uint8_t(c)));
    return all.count(word) > 0;
}
/// A type of numbers: how many rows and columns, 0 and 1 for what has one.
bool typed(const std::string &s, int &rows, int &columns) {
    static const char *const KINDS[] = {"float", "int", "uint", "bool"};
    for (const char *k : KINDS) {
        const size_t n = strlen(k);
        if (s.compare(0, n, k)) continue;
        rows = columns = 1;
        if (s.size() == n) return true;
        auto digit = [&](size_t i) { return i < s.size() && s[i] >= '2' && s[i] <= '4' ? s[i] - '0' : 0; };
        if (!(columns = digit(n))) continue;
        if (s.size() == n + 1) return true;
        rows = columns;
        if (s.size() == n + 3 && s[n + 1] == 'x' && (columns = digit(n + 2))) return true;
    }
    return false;
}
bool isMatrix(const std::string &s) { int r, c; return typed(s, r, c) && r > 1; }

// ---- One pass over the words

struct Changer {
    Tokens t;
    std::unordered_set<std::string> pointers; // of the function around, to the app's numbers
    bool has(size_t i, const char *s) const { return i < t.size() && t[i].text == s; }
    void drop(size_t from, size_t to) {
        // Lines stay where they are.
        std::string left;
        for (size_t i = from; i < to; i++) for (char c : t[i].space) if (c == '\n') left += c;
        t.erase(t.begin() + ptrdiff_t(from), t.begin() + ptrdiff_t(to));
        if (from < t.size()) t[from].space = left + (t[from].space.empty() ? " " : t[from].space);
    }

    /// Puts these before `i`, with what stood before `i` before them.
    void add(size_t i, std::initializer_list<const char *> texts) {
        Tokens more;
        for (const char *one : texts) more.push_back({"", one, std::isalpha(uint8_t(one[0])) ? Is::Word : std::isdigit(uint8_t(one[0])) ? Is::Number : Is::Sign});
        if (i < t.size()) std::swap(more[0].space, t[i].space);
        t.insert(t.begin() + ptrdiff_t(i), more.begin(), more.end());
    }

    /// The lines for the preprocessor and the names of Metal's library.
    void library() {
        for (size_t i = 0; i < t.size(); i++) {
            if (has(i, "#") && (has(i + 1, "include") || has(i + 1, "import") || has(i + 1, "pragma"))) {
                size_t to = i + 1;
                while (to < t.size() - 1 && t[to].space.find('\n') == std::string::npos) to++;
                drop(i--, to);
            } else if (has(i, "using") && has(i + 1, "namespace")) {
                size_t to = i;
                while (to < t.size() - 1 && !has(to, ";")) to++;
                drop(i--, to + 1);
            } else if ((has(i, "metal") || has(i, "fast") || has(i, "precise") || has(i, "math") || has(i, "simd")) && has(i + 1, "::")) { drop(i, i + 2); i--; }
            else if (has(i, "[") && has(i + 1, "[")) {
                const size_t to = closing(t, i);
                if (has(to - 1, "]")) drop(i--, to + 1);
            } else if (has(i, "vec") && has(i + 1, "<") && has(i + 3, ",") && has(i + 5, ">")) {
                t[i].text = t[i + 2].text + t[i + 4].text;
                drop(i + 1, i + 6);
            } else if (has(i, "static_cast") && has(i + 1, "<") && has(i + 3, ">")) {
                t[i].text = t[i + 2].text;
                drop(i + 1, i + 4);
            } else if (has(i, "discard_fragment") && has(i + 1, "(") && has(i + 2, ")")) {
                // A statement there; the compiler takes no macro with empty parentheses.
                t[i].text = "discard";
                drop(i + 1, i + 3);
            } else if (has(i, "as_type") && has(i + 1, "<") && has(i + 3, ">")) {
                const std::string &to = t[i + 2].text;
                t[i].text = to[0] == 'u' ? "asuint" : to[0] == 'i' || to[0] == 's' ? "asint" : "asfloat";
                drop(i + 1, i + 4);
            }
        }
    }

    /// Where things are kept, pointers and references. An app's numbers are at a place that is counted from their first.
    void places() {
        int deep = 0, round = 0; // braces, parentheses
        auto place = [&](size_t i) { return has(i, "constant") || has(i, "thread") || has(i, "device") || has(i, "threadgroup") || has(i, "constexpr") || has(i, "const") || has(i, "static") || has(i, "inline") || has(i, "restrict") || has(i, "volatile"); };
        for (size_t i = 0; i < t.size(); i++) {
            if (has(i, "{")) deep++;
            else if (has(i, "}")) { if (--deep == 0) pointers.clear(); }
            else if (has(i, "(")) round++;
            else if (has(i, ")")) round--;
            else if (has(i, ";") && deep == 0) pointers.clear();
            if (t[i].is != Is::Word) continue;
            if (place(i)) {
                bool still = false, writes = false;
                size_t to = i;
                for (; place(to); to++) {
                    if (has(to, "constant") || has(to, "constexpr") || has(to, "const")) still = true;
                    if (has(to, "thread")) writes = true;
                }
                if (to >= t.size() || t[to].is != Is::Word) continue;
                size_t after = to + 1;
                while (place(after)) { if (has(after, "const") || has(after, "constant")) still = true; after++; } // `float const &x`
                const bool points = has(after, "*"), refers = has(after, "&");
                if (points || refers) {
                    size_t name = after + 1;
                    while (place(name)) name++;
                    if (points && name < t.size()) { pointers.insert(t[name].text); t[to].text = "int"; }
                    drop(to + 1, name);
                    drop(i, to);
                    if (refers && writes && !still) t[i].text = "inout " + t[i].text;
                    continue;
                }
                drop(to + 1, after);
                // Outside of functions it is a value, unless a function follows, which has no such word.
                const bool function = deep == 0 && round == 0 && has(to + 2, "(");
                drop(i, to);
                if (still && !function) t[i].text = (deep == 0 && round == 0 ? "static const " : "const ") + t[i].text;
                continue;
            }
            // A reference without a place, as helpers of plain C++ have it.
            if (round > 0 && has(i + 1, "&") && i + 2 < t.size() && t[i + 2].is == Is::Word && (has(i + 3, ",") || has(i + 3, ")")) && (has(i - 1, "(") || has(i - 1, ","))) {
                int r, c;
                if (typed(t[i].text, r, c) || names().count(t[i].text)) { drop(i + 1, i + 2); t[i].text = "inout " + t[i].text; continue; }
            }
            if (!pointers.count(t[i].text)) continue;
            if (has(i + 1, "[")) {
                // `u[n]` is `vein_at(u + int(n))`.
                const size_t to = closing(t, i + 1);
                t[to].text = ")";
                add(to, {")"});
                t[i + 1].text = "(";
                add(i + 1, {"+", "int"});
                add(i, {"vein_at", "("});
                round += 2;
                i += 5;
            } else if (i > 0 && has(i - 1, "*") && (i < 2 || (t[i - 2].is == Is::Sign && !closes(t[i - 2])) || has(i - 2, "return"))) {
                add(i + 1, {")"});
                t[i - 1].text = "(";
                add(i - 1, {"vein_at"});
                round++;
                i++;
            }
        }
    }

    void words() {
        // What the app calls its own functions may be the name of one there.
        std::unordered_set<std::string> own;
        for (size_t i = 0, deep = 0; i + 2 < t.size(); i++) {
            if (opens(t[i])) deep++; else if (closes(t[i]) && deep) deep--;
            if (deep == 0 && t[i].is == Is::Word && t[i + 1].is == Is::Word && has(i + 2, "(") && !has(i + 1, "shade")) own.insert(t[i + 1].text);
        }
        for (size_t i = 0; i < t.size(); i++) {
            if (t[i].is != Is::Word) continue;
            std::string &s = t[i].text, front;
            // What `places` put before a type.
            if (const size_t gap = s.rfind(' '); gap != s.npos) { front = s.substr(0, gap + 1); s.erase(0, gap + 1); }
            const bool member = has(i - 1, ".");
            auto to = names().find(s);
            if (has(i - 1, "#")) {}
            else if (!member && own.count(s)) s += "_v";
            else if (!member && to != names().end()) s = to->second;
            else if (taken(s)) s += "_v";
            else if (s == "NAN") s = "asfloat(0x7fc00000)";
            else if (s == "INFINITY" || s == "HUGE_VALF") s = "asfloat(0x7f800000)";
            s = front + s;
        }
    }

    /// `float2(0.5)`: one number for all of a vector is a cast there, and for a matrix it is its diagonal.
    void makers() {
        for (size_t i = 0; i + 1 < t.size(); i++) {
            int rows, columns;
            if (t[i].is != Is::Word || !has(i + 1, "(") || !typed(t[i].text, rows, columns) || (rows == 1 && columns == 1)) continue;
            size_t to = closing(t, i + 1);
            if (to == i + 2) { add(to, {"0"}); to++; }
            bool many = false;
            int deep = 0;
            for (size_t k = i + 2; k < to && !many; k++) { if (opens(t[k])) deep++; else if (closes(t[k])) deep--; else many = deep == 0 && has(k, ","); }
            if (many) continue;
            if (rows > 1) { if (rows == columns) t[i].text = "vein_even" + std::to_string(rows); continue; }
            // `((float2)(0.5))`
            add(to, {")"});
            add(i + 1, {")"});
            add(i, {"(", "("});
            i += 4;
        }
    }
};

// ---- Matrices

/// Metal's `float2x2(a, b)` has the columns a and b; there they are its rows, so each matrix is the other one turned. A
/// product then is `mul` of its sides the other way around.
struct Products {
    const Tokens &t;
    std::unordered_set<std::string> matrices, functions, numbers;

    explicit Products(const Tokens &t) : t(t) {
        functions = {"transpose", "vein_even2", "vein_even3", "vein_even4"};
        for (size_t i = 0; i + 2 < t.size(); i++) {
            std::string type = t[i].text;
            if (const size_t gap = type.rfind(' '); gap != type.npos) type.erase(0, gap + 1);
            int rows, columns;
            if (t[i].is != Is::Word || t[i + 1].is != Is::Word || !typed(type, rows, columns) || (rows == 1 && columns > 1)) continue;
            auto &to = rows > 1 ? matrices : numbers;
            if (t[i + 2].text == "(") { if (rows > 1) functions.insert(t[i + 1].text); continue; }
            to.insert(t[i + 1].text);
            // The others of the same line.
            int deep = 0;
            for (size_t k = i + 2; k + 2 < t.size() && t[k].text != ";"; k++) {
                if (opens(t[k])) deep++;
                else if (closes(t[k])) { if (--deep < 0) break; }
                else if (deep == 0 && t[k].text == "," && t[k + 1].is == Is::Word) {
                    if (t[k + 2].is == Is::Word) break; // the next parameter
                    to.insert(t[k + 1].text);
                }
            }
        }
    }
    /// Whether one side of a product is a matrix.
    bool matrix(size_t from, size_t to) const {
        while (from < to && (t[from].text == "-" || t[from].text == "+")) from++;
        if (from >= to) return false;
        if (t[from].text == "(") return closing(t, from) + 1 == to && sum(from + 1, to - 1);
        if (t[from].is != Is::Word) return false;
        if (from + 1 == to) return matrices.count(t[from].text) > 0;
        return t[from + 1].text == "(" && closing(t, from + 1) + 1 == to && (isMatrix(t[from].text) || functions.count(t[from].text));
    }
    /// Whether it is one number for sure.
    bool number(size_t from, size_t to) const {
        while (from < to && (t[from].text == "-" || t[from].text == "+")) from++;
        if (from >= to) return false;
        if (from + 1 == to) return t[from].is == Is::Number || numbers.count(t[from].text);
        if (t[to - 2].text == ".") return t[to - 1].text.size() == 1;
        return t[from].text == "vein_at" || t[from].text == "float";
    }
    /// The same for a whole expression.
    bool sum(size_t from, size_t to) const {
        for (size_t i = from; i < to;) {
            if (t[i].is == Is::Sign && !opens(t[i])) { i++; continue; }
            size_t end = after(i, to);
            bool is = matrix(i, end), one = number(i, end);
            i = end;
            while (i < to && (t[i].text == "*" || t[i].text == "/" || t[i].text == "%")) {
                end = after(i + 1, to);
                const bool other = matrix(i + 1, end), plain = number(i + 1, end);
                is = (is && (other || plain)) || (other && one);
                one = one && plain;
                i = end;
            }
            if (is) return true;
        }
        return false;
    }
    /// As it stands, with what is in its parentheses done.
    std::string operand(size_t from, size_t to) const {
        std::string out;
        for (size_t i = from; i < to; i++) {
            out += t[i].space; out += t[i].text;
            if (!opens(t[i])) continue;
            const size_t end = std::min(closing(t, i), to);
            out += all(i + 1, end);
            if (end < to) { out += t[end].space; out += t[end].text; }
            i = end;
        }
        return out;
    }
    /// The end of the side of a product that begins at `i`: a sign in front is its own.
    size_t after(size_t i, size_t to) const {
        while (i < to && (t[i].text == "-" || t[i].text == "+" || t[i].text == "!" || t[i].text == "~")) i++;
        while (i < to && (t[i].is != Is::Sign || opens(t[i]) || t[i].text == "." || t[i].text == "++" || t[i].text == "--")) i = opens(t[i]) ? closing(t, i) + 1 : i + 1;
        return std::min(i, to);
    }
    std::string all(size_t from, size_t to) const {
        std::string out;
        for (size_t i = from; i < to;) {
            if (t[i].is == Is::Sign && !opens(t[i])) { out += t[i].space; out += t[i].text; i++; continue; }
            const size_t end = after(i, to);
            // The type, a block or a condition before the first side are not of it.
            size_t start = i;
            for (size_t k = i; k < end; k++) {
                const bool asks = t[k].text == "if" || t[k].text == "for" || t[k].text == "while" || t[k].text == "switch";
                if (asks && k + 1 < end && opens(t[k + 1])) start = (k = closing(t, k + 1)) + 1;
                else if (t[k].text == "{") start = (k = closing(t, k)) + 1;
                else if (opens(t[k])) k = closing(t, k);
                else if (k + 1 < end && t[k].is == Is::Word && t[k + 1].is == Is::Word) start = k + 1;
            }
            start = std::min(start, end);
            out += operand(i, start);
            i = end;
            if (start == end) continue;
            std::string made = operand(start, end);
            const std::string gap = t[start].space;
            bool is = matrix(start, end), one = number(start, end);
            if (i < to && t[i].text == "*=") {
                size_t stop = i + 1;
                while (stop < to && t[stop].text != ";" && t[stop].text != "," && !closes(t[stop])) stop = opens(t[stop]) ? closing(t, stop) + 1 : stop + 1;
                stop = std::min(stop, to);
                if (sum(i + 1, stop)) { out += made + " = mul(" + all(i + 1, stop) + ", " + made + ")"; i = stop; continue; }
            }
            while (i < to && (t[i].text == "*" || t[i].text == "/" || t[i].text == "%")) {
                const size_t next = after(i + 1, to);
                const bool other = matrix(i + 1, next), plain = number(i + 1, next);
                const std::string right = operand(i + 1, next);
                const bool turns = t[i].text == "*" && ((is && !plain) || (other && !one));
                if (turns) made = gap + "mul(" + right + ", " + made + ")"; else made += t[i].space + t[i].text + right;
                is = (is && (other || plain)) || (other && one);
                one = one && plain;
                i = next;
            }
            out += made;
        }
        return out;
    }
};

// ---- What is around it

const char *const HEAD = R"(
cbuffer vein_built : register(b0) {
  float4 vein_turn; float4 vein_move;
  float4 vein_back; float4 vein_from_;
  float2 vein_size; float vein_time; float vein_scale;
  float2 vein_pointer; float vein_pressed; float vein_progress;
  float vein_overflow; float vein_dots; float2 vein_none;
  float4 vein_numbers[256];
};
struct Vein { float2 size; float time; float scale; float2 pointer; float pressed; float progress; float overflow; float spare; };
static float2 vein_scene;
float vein_at(int i) { return i < 0 || i > 1023 ? 0 : vein_numbers[uint(i) >> 2][uint(i) & 3]; }
float4 vein_read(Texture2D t, SamplerState s, float4 at, float2 uv) {
  float2 p = uv * vein_size;
  if (any(p < -vein_overflow) || any(p > vein_size + vein_overflow)) return 0;
  float2 px = float2(p.x * vein_turn.x + p.y * vein_turn.z, p.x * vein_turn.y + p.y * vein_turn.w) + vein_move.xy;
  float4 c = t.SampleLevel(s, at.xy + (px - vein_scene) * at.zw, 0);
  return c.a > 0 ? float4(c.rgb / c.a, c.a) : 0;
}
#define vein_pow(x, y) (pow(abs(x), (y)) * (1 - 2.0 * ((x) < 0) * (frac((y) * 0.5) != 0)))
#define distance_squared(a, b) dot((a) - (b), (a) - (b))
#define length_squared(a) dot((a), (a))
#define min3(a, b, c) min((a), min((b), (c)))
#define max3(a, b, c) max((a), max((b), (c)))
#define median3(a, b, c) max(min((a), (b)), min(max((a), (b)), (c)))
#define select(a, b, c) ((c) ? (b) : (a))
#define exp10(x) pow(10, (x))
#define sinpi(x) sin((x) * 3.14159265)
#define cospi(x) cos((x) * 3.14159265)
#define tanpi(x) tan((x) * 3.14159265)
#define asinh(x) log((x) + sqrt((x) * (x) + 1))
#define acosh(x) log((x) + sqrt((x) * (x) - 1))
#define atanh(x) (0.5 * log((1 + (x)) / (1 - (x))))
#define copysign(x, y) (abs(x) * ((y) < 0 ? -1 : 1))
#define fdim(x, y) max((x) - (y), 0)
#define absdiff(x, y) (max((x), (y)) - min((x), (y)))
#define M_PI_F 3.14159265
#define M_PI_H 3.14159265
#define M_PI_2_F 1.57079633
#define M_PI_4_F 0.785398163
#define M_1_PI_F 0.318309886
#define M_2_PI_F 0.636619772
#define M_2_SQRTPI_F 1.12837917
#define M_E_F 2.71828183
#define M_SQRT2_F 1.41421356
#define M_SQRT1_2_F 0.707106781
#define M_LN2_F 0.693147181
#define M_LN10_F 2.30258509
#define M_LOG2E_F 1.44269504
#define M_LOG10E_F 0.434294482
#define MAXFLOAT 3.402823466e+38
#define FLT_MAX 3.402823466e+38
#define FLT_MIN 1.175494351e-38
#define FLT_EPSILON 1.192092896e-07
float2x2 vein_even2(float2x2 m) { return m; }
float2x2 vein_even2(float n) { return float2x2(n, 0, 0, n); }
float3x3 vein_even3(float3x3 m) { return m; }
float3x3 vein_even3(float n) { return float3x3(n, 0, 0, 0, n, 0, 0, 0, n); }
float4x4 vein_even4(float4x4 m) { return m; }
float4x4 vein_even4(float n) { return float4x4(n, 0, 0, 0, 0, n, 0, 0, 0, 0, n, 0, 0, 0, 0, n); }
float vein_sincos(float x, out float c) { float s; sincos(x, s, c); return s; }
float2 vein_sincos(float2 x, out float2 c) { float2 s; sincos(x, s, c); return s; }
float3 vein_sincos(float3 x, out float3 c) { float3 s; sincos(x, s, c); return s; }
float4 vein_sincos(float4 x, out float4 c) { float4 s; sincos(x, s, c); return s; }
)";
const char *const NAMES[4] = {"content", "backdrop", "from", "to"};

} // namespace

std::string translated(std::string_view source, unsigned reads) {
    Changer c;
    c.t = cut(source);
    c.library();
    c.places();
    c.words();
    c.makers();

    std::string out = HEAD, inputs, sets;
    int n = 0;
    for (int i = 0; i < 4; i++) {
        const std::string name = std::string("float4 sample_") + NAMES[i] + "(float2 uv) { return ";
        if (!(reads >> i & 1)) { out += name + "0; }\n"; continue; }
        const std::string k = std::to_string(n++);
        out += "Texture2D vein_t" + k + " : register(t" + k + "); SamplerState vein_s" + k + " : register(s" + k + "); static float4 vein_uv" + k + ";\n";
        out += name + "vein_read(vein_t" + k + ", vein_s" + k + ", vein_uv" + k + ", uv); }\n";
        inputs += ", float4 uv" + k + " : TEXCOORD" + k;
        sets += "  vein_uv" + k + " = uv" + k + ";\n";
    }
    out += "#line 1 \"shader\"\n";
    bool turns = false;
    for (const Token &one : c.t) turns = turns || (one.is == Is::Word && (one.text.find("float2x") != std::string::npos || one.text.find("float3x") != std::string::npos || one.text.find("float4x") != std::string::npos || one.text.find("vein_even") == 0));
    out += turns ? Products(c.t).all(0, c.t.size()) : joined(c.t, 0, c.t.size());
    // Its edge is soft where the box is turned or lies between pixels.
    out += "\n#line 1 \"vein\"\nfloat4 main(float4 pos : SV_POSITION, float4 scene : SCENE_POSITION" + inputs + ") : SV_TARGET {\n  vein_scene = scene.xy;\n" + sets +
        "  float2 p = float2(scene.x * vein_back.x + scene.y * vein_back.z, scene.x * vein_back.y + scene.y * vein_back.w) + vein_from_.xy;\n"
        "  float2 in_ = saturate(min(p + vein_overflow, vein_size + vein_overflow - p) * vein_dots + 0.5);\n"
        "  Vein v = { vein_size, vein_time, vein_scale, vein_pointer, vein_pressed, vein_progress, vein_overflow, 0 };\n"
        "  float4 c = saturate(shade(p / vein_size, v, 0));\n"
        "  return float4(c.rgb * c.a, c.a) * (in_.x * in_.y);\n}\n";
    return out;
}
}
