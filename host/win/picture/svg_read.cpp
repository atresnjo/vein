// An SVG file read into nodes with their styles resolved, after host/ios/svg.blood: XML as forgiving as it has to be, style
// sheets, colors. A file is a picture by itself: nothing it names outside is loaded.
#include "svg.h"
#include <set>

namespace vein::pics::svg {

bool sameWord(Text a, Text b) { return sys::same(a, b); }
void Node::set(Text name, Text value) {
    for (auto &a : at) if (a.first == name) { a.second = value; return; }
    at.emplace_back(name, value);
}

// ---- Colors

static const char *const NAMES = "aliceblue f0f8ff antiquewhite faebd7 aqua 00ffff aquamarine 7fffd4 azure f0ffff beige f5f5dc bisque ffe4c4 black 000000 blanchedalmond ffebcd blue 0000ff blueviolet 8a2be2 brown a52a2a burlywood deb887 cadetblue 5f9ea0 chartreuse 7fff00 chocolate d2691e coral ff7f50 cornflowerblue 6495ed cornsilk fff8dc crimson dc143c cyan 00ffff darkblue 00008b darkcyan 008b8b darkgoldenrod b8860b darkgray a9a9a9 darkgreen 006400 darkgrey a9a9a9 darkkhaki bdb76b darkmagenta 8b008b darkolivegreen 556b2f darkorange ff8c00 darkorchid 9932cc darkred 8b0000 darksalmon e9967a darkseagreen 8fbc8f darkslateblue 483d8b darkslategray 2f4f4f darkslategrey 2f4f4f darkturquoise 00ced1 darkviolet 9400d3 deeppink ff1493 deepskyblue 00bfff dimgray 696969 dimgrey 696969 dodgerblue 1e90ff firebrick b22222 floralwhite fffaf0 forestgreen 228b22 fuchsia ff00ff gainsboro dcdcdc ghostwhite f8f8ff gold ffd700 goldenrod daa520 gray 808080 green 008000 greenyellow adff2f grey 808080 honeydew f0fff0 hotpink ff69b4 indianred cd5c5c indigo 4b0082 ivory fffff0 khaki f0e68c lavender e6e6fa lavenderblush fff0f5 lawngreen 7cfc00 lemonchiffon fffacd lightblue add8e6 lightcoral f08080 lightcyan e0ffff lightgoldenrodyellow fafad2 lightgray d3d3d3 lightgreen 90ee90 lightgrey d3d3d3 lightpink ffb6c1 lightsalmon ffa07a lightseagreen 20b2aa lightskyblue 87cefa lightslategray 778899 lightslategrey 778899 lightsteelblue b0c4de lightyellow ffffe0 lime 00ff00 limegreen 32cd32 linen faf0e6 magenta ff00ff maroon 800000 mediumaquamarine 66cdaa mediumblue 0000cd mediumorchid ba55d3 mediumpurple 9370db mediumseagreen 3cb371 mediumslateblue 7b68ee mediumspringgreen 00fa9a mediumturquoise 48d1cc mediumvioletred c71585 midnightblue 191970 mintcream f5fffa mistyrose ffe4e1 moccasin ffe4b5 navajowhite ffdead navy 000080 oldlace fdf5e6 olive 808000 olivedrab 6b8e23 orange ffa500 orangered ff4500 orchid da70d6 palegoldenrod eee8aa palegreen 98fb98 paleturquoise afeeee palevioletred db7093 papayawhip ffefd5 peachpuff ffdab9 peru cd853f pink ffc0cb plum dda0dd powderblue b0e0e6 purple 800080 rebeccapurple 663399 red ff0000 rosybrown bc8f8f royalblue 4169e1 saddlebrown 8b4513 salmon fa8072 sandybrown f4a460 seagreen 2e8b57 seashell fff5ee sienna a0522d silver c0c0c0 skyblue 87ceeb slateblue 6a5acd slategray 708090 slategrey 708090 snow fffafa springgreen 00ff7f steelblue 4682b4 tan d2b48c teal 008080 thistle d8bfd8 tomato ff6347 turquoise 40e0d0 violet ee82ee wheat f5deb3 white ffffff whitesmoke f5f5f5 yellow ffff00 yellowgreen 9acd32";

static int hexOf(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static uint32_t hexFrom(Text t) { uint32_t v = 0; for (char c : t) { if (hexOf(c) < 0) break; v = v << 4 | uint32_t(hexOf(c)); } return v; }
static double unit(double x) { return std::clamp(x, 0.0, 1.0); }

std::optional<Ink> ink(Text said) {
    const std::string low = sys::lower(trim(said));
    const Text t = low;
    auto bytes = [](uint32_t v, double a) { return Ink{(v >> 16 & 255) / 255.0, (v >> 8 & 255) / 255.0, (v & 255) / 255.0, a}; };
    if (starts(t, "#")) {
        const uint32_t v = hexFrom(t.substr(1));
        switch (t.size() - 1) {
            case 3: return Ink{(v >> 8 & 15) / 15.0, (v >> 4 & 15) / 15.0, (v & 15) / 15.0, 1};
            case 4: return Ink{(v >> 12 & 15) / 15.0, (v >> 8 & 15) / 15.0, (v >> 4 & 15) / 15.0, (v & 15) / 15.0};
            case 6: return bytes(v, 1);
            case 8: return bytes(v >> 8, (v & 255) / 255.0);
        }
        return {};
    }
    if (t == "transparent") return Ink{0, 0, 0, 0};
    const bool rgb = starts(t, "rgb"), hsl = starts(t, "hsl"), srgb = starts(t, "color(srgb "), wide = starts(t, "color(display-p3");
    if (rgb || hsl || srgb || wide) {
        Scan s{t, rgb || hsl ? t.find('(') : t.find(' ')};
        double v[4] = {0, 0, 0, 1};
        bool part[4] = {};
        int k = 0;
        for (s.at = std::min(s.at, t.size() - 1) + 1; k < 4 && !s.end() && s.now() != ')';) {
            double x;
            if (!s.number(x)) { if (s.now() != ')') s.at++; continue; }
            v[k] = x;
            if (s.now() == '%') { part[k] = true; s.at++; }
            k++;
        }
        if (k < 3) return {};
        const double a = unit(part[3] ? v[3] / 100 : v[3]);
        if (hsl) {
            const double h = v[0] / 360, sat = unit(v[1] / 100), l = unit(v[2] / 100), q = l < 0.5 ? l * (1 + sat) : l + sat - l * sat, p = 2 * l - q;
            auto hue = [&](double t) { t -= std::floor(t); return t < 1 / 6.0 ? p + (q - p) * 6 * t : t < 0.5 ? q : t < 2 / 3.0 ? p + (q - p) * (2 / 3.0 - t) * 6 : p; };
            return Ink{hue(h + 1 / 3.0), hue(h), hue(h - 1 / 3.0), a};
        }
        for (int i = 0; i < 3; i++) v[i] = unit(v[i] / (part[i] ? 100 : rgb ? 255 : 1));
        if (wide) {
            double l[3];
            for (int i = 0; i < 3; i++) l[i] = v[i] <= 0.04045 ? v[i] / 12.92 : std::pow((v[i] + 0.055) / 1.055, 2.4);
            const double o[3] = {1.2249 * l[0] - 0.2247 * l[1], -0.0420 * l[0] + 1.0419 * l[1], -0.0197 * l[0] - 0.0786 * l[1] + 1.0979 * l[2]};
            for (int i = 0; i < 3; i++) { const double x = unit(o[i]); v[i] = x <= 0.0031308 ? x * 12.92 : 1.055 * std::pow(x, 1 / 2.4) - 0.055; }
        }
        return Ink{v[0], v[1], v[2], a};
    }
    static const auto &names = *[] {
        auto *all = new std::map<Text, uint32_t>;
        for (Text rest = NAMES; !rest.empty();) {
            const size_t gap = rest.find(' ');
            (*all)[rest.substr(0, gap)] = hexFrom(rest.substr(gap + 1, 6));
            rest.remove_prefix(std::min(gap + 8, rest.size()));
        }
        return all;
    }();
    auto it = names.find(t);
    return it == names.end() ? std::nullopt : std::optional(bytes(it->second, 1));
}

Text named(Text t) {
    const size_t from = t.find('#');
    if (from == t.npos) return {};
    Text rest = t.substr(from + 1);
    if (starts(trim(t), "url(")) rest = rest.substr(0, rest.find_first_of("\"')"));
    return trim(rest);
}

// ---- Style sheets

struct Said { std::string name, value; bool important; };
/// Compounds from the last to the first, each with how it stands to the one after it; `parts` has words such as `rect`,
/// `.a`, `#b`, `*`. An empty one matches nothing.
struct Rule { std::vector<std::vector<std::string>> parts; std::vector<bool> child; int weight; size_t order; std::shared_ptr<const std::vector<Said>> says; };

static std::vector<Said> declarations(Text body) {
    std::vector<Said> out;
    for (size_t at = 0; at < body.size();) {
        // A `;` in brackets or quotes ends nothing.
        size_t to = at;
        int deep = 0;
        for (char quote = 0; to < body.size(); to++) {
            const char c = body[to];
            if (quote) { if (c == quote) quote = 0; continue; }
            if (c == '"' || c == '\'') quote = c; else if (c == '(') deep++; else if (c == ')') deep--; else if (c == ';' && deep <= 0) break;
        }
        const Text one = body.substr(at, to - at);
        at = to + 1;
        const size_t colon = one.find(':');
        if (colon == one.npos) continue;
        Text value = trim(one.substr(colon + 1));
        const Text name = trim(one.substr(0, colon));
        const size_t bang = value.rfind('!');
        const bool important = bang != value.npos && sameWord(trim(value.substr(bang + 1)), "important");
        if (important) value = trim(value.substr(0, bang));
        if (!name.empty() && !value.empty()) out.push_back({std::string(name), std::string(value), important});
    }
    return out;
}
/// The words of one compound such as `rect.a#b`; none for what is not read here, and so never true.
static std::vector<std::string> compound(Text t) {
    std::vector<std::string> words;
    if (t.find_first_of(":[+~") != t.npos) return words;
    for (size_t from = 0; from < t.size();) {
        const size_t to = std::min(t.find_first_of(".#", from + 1), t.size());
        words.emplace_back(t.substr(from, to - from));
        from = to;
    }
    return words;
}
static void sheet(const std::string &text, std::vector<Rule> &rules) {
    std::string css;
    for (size_t at = 0; at < text.size();) {
        const size_t open = text.find("/*", at);
        css.append(text, at, open == text.npos ? text.npos : open - at);
        if (open == text.npos) break;
        css += ' ';
        const size_t close = text.find("*/", open + 2);
        at = close == text.npos ? text.size() : close + 2;
    }
    const Text s = css;
    for (size_t at = 0; at < s.size() && rules.size() < MOST_RULES;) {
        const size_t open = s.find('{', at);
        if (open == s.npos) break;
        Text head = trim(s.substr(at, open - at));
        // A rule such as `@import url(x);` before the selector.
        while (starts(head, "@") && head.find(';') != head.npos) head = trim(head.substr(head.find(';') + 1));
        at = open + 1;
        if (starts(head, "@")) {
            // @media, @font-face: over it, with what is nested in it.
            for (int deep = 1; deep && at < s.size(); at++) deep += s[at] == '{' ? 1 : s[at] == '}' ? -1 : 0;
            continue;
        }
        const size_t close = std::min(s.find('}', at), s.size());
        auto says = std::make_shared<std::vector<Said>>(declarations(s.substr(at, close - at)));
        at = close + 1;
        if (says->empty()) continue;
        for (size_t from = 0; from <= head.size() && rules.size() < MOST_RULES;) {
            const size_t comma = std::min(head.find(',', from), head.size());
            const Text one = head.substr(from, comma - from);
            from = comma + 1;
            Rule r{{}, {}, 0, rules.size(), says};
            bool child = false;
            for (size_t i = 0; i < one.size();) {
                if (blank(one[i])) { i++; continue; }
                if (one[i] == '>') { child = true; i++; continue; }
                size_t to = i;
                while (to < one.size() && !blank(one[to]) && one[to] != '>') to++;
                auto words = compound(one.substr(i, to - i));
                for (auto &w : words) r.weight += w[0] == '#' ? 10000 : w[0] == '.' ? 100 : w == "*" ? 0 : 1;
                r.parts.insert(r.parts.begin(), std::move(words));
                r.child.insert(r.child.begin(), child);
                child = false;
                i = to;
            }
            if (!r.parts.empty() && r.parts.size() <= 16) rules.push_back(std::move(r));
        }
    }
}
template <class F> static void eachClass(const Node &n, F f) {
    const Text t = n["class"];
    for (size_t at = 0; at < t.size();) {
        while (at < t.size() && blank(t[at])) at++;
        size_t to = at;
        while (to < t.size() && !blank(t[to])) to++;
        if (to > at) f(t.substr(at, to - at));
        at = to;
    }
}
static bool fits(const Node &n, const std::vector<std::string> &words) {
    for (auto &w : words) {
        const Text rest = Text(w).substr(1);
        if (w[0] == '*') continue;
        if (w[0] == '#') { if (n["id"] != rest || rest.empty()) return false; }
        else if (w[0] == '.') { bool found = false; eachClass(n, [&](Text c) { found = found || c == rest; }); if (!found) return false; }
        else if (n.tag != w) return false;
    }
    return !words.empty();
}
static bool applies(const Rule &r, const Node &node) {
    if (!fits(node, r.parts[0])) return false;
    const Node *n = &node;
    for (size_t i = 1; i < r.parts.size(); i++) {
        n = n->up;
        if (r.child[i - 1]) { if (!n || !fits(*n, r.parts[i])) return false; continue; }
        while (n && !fits(*n, r.parts[i])) n = n->up;
        if (!n) return false;
    }
    return true;
}
/// A color that cannot be read leaves what was said before it, as in `fill: red; fill: lab(..)`.
static void say(Node &n, const Said &s) {
    const Text k = s.name, v = s.value;
    const bool color = k == "fill" || k == "stroke" || k == "color" || (k.size() > 6 && k.substr(k.size() - 6) == "-color");
    if (color && !starts(v, "url(") && v != "none" && v != "inherit" && !starts(v, "context-") && !sameWord(v, "currentColor") && !ink(v)) return;
    n.set(k, v);
}
using Filed = std::map<std::string, std::vector<size_t>, std::less<>>;
/// Puts what style sheets and `style` say over the attributes.
static void dress(Node &n, const Filed &filed, const std::vector<Rule> &rules) {
    if (n.tag.empty()) return;
    std::vector<size_t> hit;
    if (!rules.empty()) {
        auto look = [&](Text word) { if (auto it = filed.find(word); it != filed.end()) for (size_t r : it->second) if (applies(rules[r], n)) hit.push_back(r); };
        look("*");
        look(n.tag);
        if (n.has("id")) look("#" + std::string(n["id"]));
        std::set<std::string> classes;
        eachClass(n, [&](Text c) { classes.insert("." + std::string(c)); });
        for (auto &c : classes) look(c);
        std::sort(hit.begin(), hit.end(), [&](size_t a, size_t b) { return rules[a].weight != rules[b].weight ? rules[a].weight < rules[b].weight : a < b; });
    }
    const auto own = n.has("style") ? declarations(std::string(n["style"])) : std::vector<Said>();
    for (bool important : {false, true}) {
        for (size_t r : hit) for (auto &s : *rules[r].says) if (s.important == important) say(n, s);
        for (auto &s : own) if (s.important == important) say(n, s);
    }
    for (auto *k : n.kids) dress(*k, filed, rules);
}

// ---- XML

namespace {
struct Xml {
    std::string_view s;
    size_t at = 0;
    File &file;
    std::vector<Node *> open;
    std::map<std::string, std::string, std::less<>> entities; // those the file declares itself
    std::string words;
    size_t given = 0; // bytes that entities became

    static bool ends(char c) { return blank(c) || c == '>' || c == '/' || c == '='; }
    static void put(std::string &out, uint32_t c) {
        if (!c || c > 0x10ffff || (c >= 0xd800 && c < 0xe000)) return;
        if (c < 0x80) out += char(c);
        else if (c < 0x800) { out += char(0xc0 | c >> 6); out += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { out += char(0xe0 | c >> 12); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
        else { out += char(0xf0 | c >> 18); out += char(0x80 | (c >> 12 & 63)); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
    }
    std::string plain(Text t) {
        std::string out;
        for (size_t i = 0; i < t.size();) {
            const size_t amp = std::min(t.find('&', i), t.size());
            out.append(t, i, amp - i);
            if (amp == t.size()) break;
            const size_t end = t.find(';', amp);
            i = amp + 1;
            if (end == t.npos || end - amp > 64) { out += '&'; continue; }
            const Text name = t.substr(amp + 1, end - amp - 1);
            if (name == "lt") out += '<'; else if (name == "gt") out += '>'; else if (name == "amp") out += '&'; else if (name == "quot") out += '"'; else if (name == "apos") out += '\'';
            else if (starts(name, "#")) put(out, uint32_t(name.size() > 1 && (name[1] | 32) == 'x' ? hexFrom(name.substr(2)) : strtoul(std::string(name.substr(1)).c_str(), nullptr, 10)));
            // What they stand for is not read again, so none grows without end.
            else if (auto it = entities.find(name); it != entities.end() && given < (16u << 20)) { out += it->second; given += it->second.size(); }
            else if (it == entities.end()) { out += '&'; continue; }
            i = end + 1;
        }
        return out;
    }
    void putWords() {
        if (!words.empty() && !open.empty()) {
            file.all.emplace_back();
            Node &t = file.all.back();
            t.text = std::move(words);
            t.up = open.back();
            open.back()->kids.push_back(&t);
        }
        words.clear();
    }
    void found(std::string t) {
        if (open.empty()) return;
        const Text in = open.back()->tag;
        if (in == "style" || in == "text" || in == "tspan" || in == "a" || in == "textPath") words += t;
    }
    /// `<!DOCTYPE ... [ <!ENTITY name "value"> ]>`
    void declared() {
        const size_t begin = at;
        int deep = 0;
        char quote = 0;
        for (; at < s.size(); at++) {
            const char c = s[at];
            if (quote) { if (c == quote) quote = 0; continue; }
            if (c == '"' || c == '\'') quote = c;
            else if (c == '[') deep++;
            else if (c == ']') deep--;
            else if (c == '>' && deep <= 0) break;
        }
        const Text all = s.substr(begin, at - begin);
        if (at < s.size()) at++;
        for (size_t i = 0; (i = all.find("<!ENTITY", i)) != all.npos && entities.size() < 1000;) {
            i += 8;
            const size_t from = all.find_first_of("\"'", i);
            if (from == all.npos) break;
            const size_t to = all.find(all[from], from + 1);
            if (to == all.npos) break;
            const Text name = trim(all.substr(i, from - i));
            // `SYSTEM "file"` lies outside.
            if (name.find_first_of(" \t\r\n") == name.npos && to - from < 4096) entities.emplace(name, plain(all.substr(from + 1, to - from - 1)));
            i = to + 1;
        }
    }
    bool began() {
        if (file.all.size() >= MOST_NODES || open.size() >= size_t(MOST_DEEP)) return false;
        auto local = [](Text n) { const size_t c = n.find(':'); return c == n.npos ? n : n.substr(c + 1); };
        size_t to = at;
        while (to < s.size() && !ends(s[to])) to++;
        file.all.emplace_back();
        Node &n = file.all.back();
        n.tag = local(s.substr(at, to - at));
        if (n.tag.empty()) return false;
        at = to;
        bool closed = false;
        for (;;) {
            while (at < s.size() && blank(s[at])) at++;
            if (at >= s.size()) return false;
            if (s[at] == '>') { at++; break; }
            if (s[at] == '/') { closed = true; at++; continue; }
            to = at;
            while (to < s.size() && !ends(s[to])) to++;
            const Text name = s.substr(at, to - at);
            at = to;
            while (at < s.size() && blank(s[at])) at++;
            Text value;
            if (at < s.size() && s[at] == '=') {
                at++;
                while (at < s.size() && blank(s[at])) at++;
                if (at >= s.size()) return false;
                if (s[at] == '"' || s[at] == '\'') { to = s.find(s[at], at + 1); if (to == s.npos) return false; value = s.substr(at + 1, to - at - 1); at = to + 1; }
                else { to = at; while (to < s.size() && !blank(s[to]) && s[to] != '>') to++; value = s.substr(at, to - at); at = to; }
            } else if (name.empty()) { at++; continue; }
            if (name.empty() || starts(name, "xmlns")) continue;
            const Text own = name == "xml:space" ? Text("xml-space") : local(name);
            // `href` before `xlink:href`.
            if (own == name || !n.has(own)) n.set(own, plain(value));
        }
        if (!open.empty()) { n.up = open.back(); open.back()->kids.push_back(&n); }
        else if (!file.root) file.root = &n;
        if (n.has("id")) file.ids.insert_or_assign(std::string(n["id"]), &n);
        if (!closed) open.push_back(&n);
        return true;
    }
    /// One that ends too soon has what was read by then.
    void read() {
        while (at < s.size()) {
            const size_t lt = std::min(s.find('<', at), s.size());
            if (lt > at) found(plain(s.substr(at, lt - at)));
            if (lt == s.size()) break;
            at = lt + 1;
            const Text rest = s.substr(at);
            auto past = [&](Text end) { const size_t e = s.find(end, at); at = e == s.npos ? s.size() : e + end.size(); return e == s.npos ? s.size() : e; };
            if (starts(rest, "!--")) { at += 3; past("-->"); }
            else if (starts(rest, "![CDATA[")) { at += 8; const size_t from = at, to = past("]]>"); found(std::string(s.substr(from, to - from))); }
            else if (starts(rest, "!")) declared();
            else if (starts(rest, "?")) past("?>");
            else if (starts(rest, "/")) {
                putWords();
                at++;
                const size_t to = std::min(s.find('>', at), s.size());
                Text name = trim(s.substr(at, to - at));
                if (const size_t c = name.find(':'); c != name.npos) name.remove_prefix(c + 1);
                at = std::min(to + 1, s.size());
                // An end nobody waits for is passed over.
                for (size_t i = open.size(); i--;) if (open[i]->tag == name) { open.resize(i); break; }
                if (open.empty()) break;
            } else {
                putWords();
                if (!began()) break;
                if (open.empty()) break; // the root closed itself
            }
        }
        putWords();
    }
};
}

static void styles(const Node &n, std::vector<Rule> &rules) {
    if (n.is("style")) for (auto *k : n.kids) if (k->tag.empty()) sheet(k->text, rules);
    for (auto *k : n.kids) if (!k->tag.empty()) styles(*k, rules);
}
/// A file in another writing than UTF-8 says so in its first line.
static std::string unwritten(std::string_view xml) {
    const Text head = xml.substr(0, xml.substr(0, 256).find("?>"));
    const size_t at = head.find("encoding=");
    UINT page = 0;
    if (at != head.npos && at + 10 < head.size()) {
        const std::string name = sys::lower(head.substr(at + 10, head.find(head[at + 9], at + 10) - at - 10));
        page = name == "iso-8859-1" || name == "latin1" || name == "windows-1252" ? 1252 : name == "iso-8859-2" ? 28592 : name == "windows-1250" ? 1250 : name == "windows-1251" ? 1251 : name == "koi8-r" ? 20866 : name == "shift_jis" ? 932 : name == "gbk" || name == "gb2312" ? 936 : name == "euc-jp" ? 20932 : 0;
    }
    if (!page) return {};
    const int n = MultiByteToWideChar(page, 0, xml.data(), int(xml.size()), nullptr, 0);
    std::wstring w(size_t(std::max(n, 0)), 0);
    MultiByteToWideChar(page, 0, xml.data(), int(xml.size()), w.data(), n);
    return narrow(w);
}
std::unique_ptr<File> parse(std::string_view xml) {
    auto file = std::make_unique<File>();
    const std::string other = unwritten(xml);
    Xml x{other.empty() ? xml : other, 0, *file, {}, {}, {}, 0};
    x.read();
    if (!file->root || !file->root->is("svg")) return nullptr;
    std::vector<Rule> rules;
    styles(*file->root, rules);
    // Each rule under the word that fewest nodes have.
    Filed filed;
    for (size_t i = 0; i < rules.size(); i++) {
        Text key;
        for (auto &w : rules[i].parts[0]) if (key.empty() || w[0] == '#' || (w[0] == '.' && key[0] != '#')) key = w;
        if (!key.empty()) filed[std::string(key)].push_back(i);
    }
    dress(*file->root, filed, rules);
    for (auto &n : file->all) if (auto m = n["mix-blend-mode"]; !m.empty() && m != "normal") file->blends = true;
    return file;
}

// ---- Styles

static Paint paintOf(Text said, const Paint &was, const Look &from) {
    if (said.empty() || said == "inherit") return was;
    const Text t = trim(said);
    // The paint of the line a marker stands on.
    if (starts(t, "context-")) {
        if (!from.marks) return {};
        Paint p = t == "context-fill" ? from.markFill : from.markStroke;
        if (p.kind == CURRENT) { p.kind = FLAT; p.ink = from.markColor; }
        return p;
    }
    if (starts(t, "url(")) {
        // After it, what to take when there is no such paint.
        const size_t end = t.find(')');
        return {REF, end == t.npos ? Ink{0, 0, 0, 0} : ink(t.substr(end + 1)).value_or(Ink{0, 0, 0, 0}), named(t)};
    }
    if (t == "none") return {NONE, was.ink, {}};
    if (sameWord(t, "currentColor")) return {CURRENT, was.ink, {}};
    if (auto k = ink(t)) return {FLAT, *k, {}};
    return was;
}
/// `italic bold 12px/30px Georgia, serif`
static void fontSaid(Look &s, const Look &up, Text t) {
    bool italic = false;
    int weight = 400;
    for (size_t at = 0; at < t.size();) {
        while (at < t.size() && blank(t[at])) at++;
        size_t to = at;
        while (to < t.size() && !blank(t[to])) to++;
        const Text word = t.substr(at, to - at);
        at = to;
        if (word == "italic" || word == "oblique") italic = true;
        else if (word == "bold") weight = 700;
        else if (!word.empty() && (word[0] == '.' || (word[0] >= '0' && word[0] <= '9'))) {
            // `600` is a weight, `600px` a size.
            if (word.size() == 3 && word.find_first_not_of("0123456789") == word.npos) { weight = atoi(std::string(word).c_str()); continue; }
            Text family = trim(t.substr(at));
            if (starts(family, "/")) { size_t skip = family.find_first_of(" \t\n"); if (word.find('/') == word.npos && skip == 1) skip = family.find_first_of(" \t\n", 2); family = skip == family.npos ? Text() : trim(family.substr(skip)); }
            if (family.empty()) return;
            s.italic = italic; s.weight = weight; s.size = length(word, up.size, up.size, up.size); s.family = family;
            return;
        }
    }
}

Look inside(const Look &up, const Node &n) {
    Look s = up;
    if (n.at.empty()) return s;
    auto given = [&](Text k) { const Text t = n[k]; return t == "inherit" ? Text() : t; };
    Text x;
    auto on = [&](Text k) { return !(x = given(k)).empty(); };
    if (on("color")) s.color = ink(x).value_or(s.color);
    s.fill = paintOf(n["fill"], s.fill, up);
    s.stroke = paintOf(n["stroke"], s.stroke, up);
    if (on("fill-opacity")) s.fillOpacity = share(x, 1);
    if (on("stroke-opacity")) s.strokeOpacity = share(x, 1);
    if (on("font")) fontSaid(s, up, x);
    if (on("font-size")) {
        static const std::pair<Text, double> words[] = {{"xx-small", 9}, {"x-small", 10}, {"small", 13}, {"medium", 16}, {"large", 18}, {"x-large", 24}, {"xx-large", 32}, {"smaller", 0}, {"larger", 0}};
        s.size = length(x, up.size, up.size, up.size);
        for (auto &[w, size] : words) if (x == w) s.size = size > 0 ? size : w == "smaller" ? up.size / 1.2 : up.size * 1.2;
    }
    if (on("font-family")) s.family = x;
    if (on("font-weight")) {
        const int v = atoi(std::string(x).c_str());
        s.weight = x == "bold" ? 700 : x == "normal" ? 400 : x == "bolder" ? std::min(900, up.weight + 300) : x == "lighter" ? std::max(100, up.weight - 300) : v > 0 ? std::min(v, 950) : 400;
    }
    if (on("font-style")) s.italic = x != "normal";
    if (on("letter-spacing")) s.spacing = x == "normal" ? 0 : length(x, s.size, s.size, 0);
    if (on("text-anchor")) s.anchor = x == "middle" ? 1 : x == "end" ? 2 : 0;
    if (on("dominant-baseline") || on("alignment-baseline"))
        s.line = x == "central" ? 1 : x == "middle" ? 2 : x == "hanging" ? 3 : x == "text-before-edge" || x == "text-top" ? 4 : x == "text-after-edge" || x == "text-bottom" || x == "ideographic" ? 5 : x == "mathematical" ? 6 : 0;
    if (on("xml-space")) s.keepSpace = x == "preserve";
    if (on("white-space")) s.keepSpace = starts(x, "pre");
    if (on("stroke-width")) s.width = std::max(0.0, length(x, 0, s.size, 1));
    if (on("stroke-linecap")) s.cap = x == "round" ? D2D1_CAP_STYLE_ROUND : x == "square" ? D2D1_CAP_STYLE_SQUARE : D2D1_CAP_STYLE_FLAT;
    if (on("stroke-linejoin")) s.join = x == "round" ? D2D1_LINE_JOIN_ROUND : x == "bevel" ? D2D1_LINE_JOIN_BEVEL : D2D1_LINE_JOIN_MITER_OR_BEVEL;
    if (on("stroke-miterlimit")) s.miter = std::max(1.0, length(x, 1, 1, 4));
    if (on("stroke-dasharray")) s.dashes = x == "none" ? Text() : x;
    if (on("stroke-dashoffset")) s.dashAt = length(x, 0, s.size, 0);
    if (on("fill-rule")) s.evenOdd = x == "evenodd";
    if (on("clip-rule")) s.clipEvenOdd = x == "evenodd";
    if (on("visibility")) s.hidden = x != "visible";
    if (on("paint-order")) s.strokeFirst = starts(x, "stroke") || starts(x, "markers stroke");
    if (on("color-interpolation-filters")) s.linear = x != "sRGB";
    if (on("marker")) s.markerStart = s.markerMid = s.markerEnd = named(x);
    if (on("marker-start")) s.markerStart = named(x);
    if (on("marker-mid")) s.markerMid = named(x);
    if (on("marker-end")) s.markerEnd = named(x);
    return s;
}
Look natural(const Node *n) { return n ? inside(natural(n->up), *n) : Look(); }
}
