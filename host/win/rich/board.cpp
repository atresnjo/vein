// What the editor copies and is given: the service `rich_board`, what is read from the clipboard and from a drop, a pasted
// picture as a file, and a stretch of the text as HTML. All that is read comes from outside and is data: HTML goes to the
// document as it is, which takes text, marks and links out of it, and RTF is read here in the same way, for what has only that.
// Nothing in either is run or loaded.
#include "editor.h"
#include "../picture/picture.h"
#include "../system/system.h"
#include <algorithm>

namespace vein::rich {

// ---- HTML

static void escaped(std::string &out, std::wstring_view s) {
    std::wstring plain;
    auto flush = [&] { if (!plain.empty()) { out += narrow(plain); plain.clear(); } };
    auto put = [&](const char *name) { flush(); out += name; };
    for (wchar_t c : s) switch (c) {
        case L'&': put("&amp;"); break;
        case L'<': put("&lt;"); break;
        case L'>': put("&gt;"); break;
        case L'"': put("&quot;"); break;
        case L'\u2028': case L'\v': put("<br>"); break;
        case HELD: break;
        default: if (c >= ' ' || c == L'\t' || c == L'\n') plain += c;
    }
    flush();
}
/// Where a link of something from outside, or one that is dragged out, may lead.
static bool leads(const std::string &link) {
    const std::string s = sys::lower(link);
    return !s.compare(0, 7, "http://") || !s.compare(0, 8, "https://") || !s.compare(0, 7, "mailto:");
}
/// How letters look in HTML, as far as it is a word of its own there.
struct Tags {
    bool bold = false, italic = false, under = false, struck = false, mono = false;
    int rise = 0; // 1 above the line, -1 below it
    std::string link;
    bool operator==(const Tags &o) const { return bold == o.bold && italic == o.italic && under == o.under && struck == o.struck && mono == o.mono && rise == o.rise && link == o.link; }
};
static void tagged(std::string &out, std::wstring_view words, const Tags &t) {
    if (words.empty()) return;
    std::string end;
    auto wrap = [&](bool on, const char *name) { if (on) { out += std::string("<") + name + ">"; end = std::string("</") + name + ">" + end; } };
    if (leads(t.link)) { out += "<a href=\""; escaped(out, wide(t.link)); out += "\">"; end = "</a>"; }
    wrap(t.bold, "b"); wrap(t.italic, "i"); wrap(t.under && t.link.empty(), "u"); wrap(t.struck, "s"); wrap(t.mono, "code");
    wrap(t.rise > 0, "sup"); wrap(t.rise < 0, "sub");
    escaped(out, words);
    out += end;
}
std::string htmlOf(const Story &s, uint32_t from, uint32_t to) {
    std::string out;
    const auto &all = s.paras();
    const char *list = nullptr;
    auto ends = [&] { if (list) out += std::string("</") + list + ">"; list = nullptr; };
    for (size_t i = s.paraOf(from); i < all.size() && all[i].from < std::max(to, from + 1); i++) {
        const Para &p = all[i];
        const uint32_t a = std::max(from, p.from) - p.from, b = std::min(to - std::min(to, p.from), uint32_t(p.text.size()));
        const Dress &d = *p.dress;
        if (d.flags & L_RULE) { ends(); out += "<hr>"; continue; }
        if (d.flags & L_CODE) {
            ends();
            // Its lines are paragraphs here.
            if (d.first || all[i].from <= from) out += "<pre><code>"; else out += "\n";
            if (a < b) escaped(out, std::wstring_view(p.text).substr(a, b - a));
            if (d.last || p.to() >= to) out += "</code></pre>";
            continue;
        }
        std::string tag = "p";
        if (d.flags & L_HEADING) tag = "h" + std::to_string(std::clamp(d.level, 1u, 6u));
        const char *kind = nullptr;
        if (d.flags & L_TASK) kind = "ul";
        else if (!d.mark.empty()) kind = iswdigit(d.mark[0]) || (d.mark.size() > 1 && d.mark.back() == L'.') ? "ol" : "ul";
        if (kind) {
            if (!list || strcmp(list, kind)) { ends(); out += std::string("<") + kind + ">"; list = kind; }
            tag = "li";
        } else ends();
        out += "<" + tag + ">";
        uint32_t at = 0;
        for (const Piece &one : p.pieces) {
            const uint32_t x = std::max(a, at), y = std::min(b, at + one.length);
            at += one.length;
            if (x >= y) continue;
            const Run &r = *one.run;
            Tags t{r.weight >= 600 && !(d.flags & L_HEADING), bool(r.flags & ITALIC), bool(r.flags & UNDER), bool(r.flags & STRUCK), bool(r.flags & MONO), r.flags & SUPER ? 1 : r.flags & SUB ? -1 : 0, r.link};
            tagged(out, r.says() ? wide(r.words) : p.text.substr(x, y - x), t);
        }
        out += "</" + tag + ">";
    }
    ends();
    return out;
}

// ---- RTF

/// Reads the letters, marks, paragraphs and links of a text in RTF, and leaves all else out.
class Rtf {
public:
    explicit Rtf(std::string_view s) : s(s) {}
    std::string html() {
        if (s.substr(0, 5) != "{\\rtf") return {};
        all.emplace_back();
        while (i < s.size() && !done) step();
        end();
        close();
        return std::move(out);
    }
private:
    enum Goes { TEXT, NOWHERE_, FONTS, WHERE };
    struct State { Goes goes = TEXT; Tags look; int font = 0, skips = 1; };
    std::string_view s;
    size_t i = 0;
    std::vector<State> all;
    std::map<int, UINT> pages; // the code page of each font
    UINT page = 1252;
    int left = 0;              // so many letters stand for one that was given already
    bool star = false, done = false, open = false;
    std::string raw, where, out;
    std::wstring words;
    Tags look;                 // of `words`

    State &now() { return all.back(); }
    UINT pageNow() const { auto p = pages.find(all.back().font); return p != pages.end() && p->second ? p->second : page; }
    /// Bytes of a code page, once they are all there.
    void decode() {
        if (raw.empty()) return;
        std::wstring w(raw.size(), 0);
        w.resize(size_t(std::max(MultiByteToWideChar(pageNow(), 0, raw.data(), int(raw.size()), w.data(), int(w.size())), 0)));
        raw.clear();
        letters(w);
    }
    void letters(std::wstring_view w) {
        if (now().goes == WHERE) { where += narrow(w); return; }
        if (now().goes != TEXT) return;
        if (!(now().look == look)) { end(); look = now().look; }
        words += w;
    }
    /// What was read with one look is written.
    void end() {
        if (words.empty()) return;
        if (!open) { out += "<p>"; open = true; }
        tagged(out, words, look);
        words.clear();
    }
    void close() { if (open) out += "</p>"; open = false; }
    void byte(char c) {
        if (left) { left--; return; }
        raw += c;
        if (IsDBCSLeadByteEx(pageNow(), BYTE(raw[0])) && raw.size() < 2) return;
        decode();
    }
    void pop() {
        decode();
        const State was = now();
        if (all.size() > 1) all.pop_back(); else done = true;
        if (was.goes == WHERE && now().goes != WHERE) {
            // HYPERLINK "https://…"
            size_t at = where.find("HYPERLINK");
            at = at == where.npos ? at : where.find('"', at);
            const size_t to = at == where.npos ? at : where.find('"', at + 1);
            if (to != where.npos) now().look.link = where.substr(at + 1, to - at - 1);
            where.clear();
        }
    }
    void step() {
        const char c = s[i++];
        if (c == '{') { decode(); if (all.size() < 4096) all.push_back(now()); else done = true; left = 0; return; }
        if (c == '}') { pop(); left = 0; return; }
        if (c == '\r' || c == '\n' || !c) return;
        if (c != '\\') { byte(c); return; }
        if (i >= s.size()) return;
        const char k = s[i];
        if (!isalpha(static_cast<unsigned char>(k))) {
            i++;
            switch (k) {
                case '\'': {
                    auto hex = [&](size_t at) { const char h = at < s.size() ? s[at] : '0'; return h >= '0' && h <= '9' ? h - '0' : (h | 32) >= 'a' && (h | 32) <= 'f' ? (h | 32) - 'a' + 10 : 0; };
                    const char b = char(hex(i) * 16 + hex(i + 1));
                    i += 2;
                    byte(b);
                    return;
                }
                case '*': star = true; return;
                case '~': letter(0xA0); return;
                case '_': letter(0x2011); return;
                case '\r': case '\n': paragraph(); return;
                case '\\': case '{': case '}': byte(k); return;
            }
            return;
        }
        const size_t from = i;
        while (i < s.size() && isalpha(static_cast<unsigned char>(s[i])) && i - from < 32) i++;
        const std::string_view word = s.substr(from, i - from);
        bool given = false, minus = i < s.size() && s[i] == '-';
        if (minus) i++;
        int64_t n = 0;
        while (i < s.size() && isdigit(static_cast<unsigned char>(s[i])) && n < 100000000) { n = n * 10 + (s[i++] - '0'); given = true; }
        if (minus) n = -n;
        if (i < s.size() && s[i] == ' ') i++;
        control(word, given, int(n));
    }
    void letter(wchar_t c) { decode(); if (left) left--; else letters({&c, 1}); }
    void paragraph() {
        decode();
        if (now().goes != TEXT) return;
        end();
        if (!open) out += "<p>";
        out += "</p>";
        open = false;
    }
    void control(std::string_view w, bool given, int n) {
        const bool aside = std::exchange(star, false), on = !given || n;
        decode();
        State &a = now();
        if (w == "bin") { i += std::min(size_t(std::max(n, 0)), s.size() - i); return; }
        if (w == "u") {
            if (left) left--; else { const wchar_t c = wchar_t(n < 0 ? n + 65536 : n); letters({&c, 1}); }
            left = a.skips;
            return;
        }
        if (w == "uc") { a.skips = std::clamp(n, 0, 16); return; }
        if (w == "ansicpg") { page = n > 0 ? UINT(n) : 1252; return; }
        if (w == "mac") { page = CP_MACCP; return; }
        if (w == "fonttbl") { a.goes = FONTS; return; }
        if (w == "f") { a.font = n; return; }
        if (w == "fcharset") {
            CHARSETINFO info{};
            if (a.goes == FONTS && n > 1 && TranslateCharsetInfo(reinterpret_cast<DWORD *>(size_t(n)), &info, TCI_SRCCHARSET)) pages[a.font] = info.ciACP;
            return;
        }
        if (w == "fldinst") { a.goes = WHERE; where.clear(); return; }
        static const char *const SKIPPED[] = {"colortbl", "stylesheet", "info", "pict", "nonshppict", "object", "header", "headerl", "headerr", "headerf", "footer", "footerl", "footerr", "footerf",
            "footnote", "annotation", "listtext", "pntext", "xe", "tc", "txe", "rxe"};
        if (aside || std::any_of(std::begin(SKIPPED), std::end(SKIPPED), [&](const char *o) { return w == o; })) { a.goes = NOWHERE_; return; }
        if (a.goes != TEXT) return;
        if (w == "par" || w == "sect" || w == "row") paragraph();
        else if (w == "line") letter(0x2028);
        else if (w == "tab" || w == "cell") letter('\t');
        else if (w == "plain") { const std::string link = a.look.link; a.look = {}; a.look.link = link; }
        else if (w == "b") a.look.bold = on;
        else if (w == "i") a.look.italic = on;
        else if (w == "ulnone") a.look.under = false;
        else if (w == "ul" || w == "uld" || w == "uldb" || w == "ulw") a.look.under = on;
        else if (w == "strike" || w == "striked") a.look.struck = on;
        else if (w == "super") a.look.rise = on ? 1 : 0;
        else if (w == "sub") a.look.rise = on ? -1 : 0;
        else if (w == "nosupersub") a.look.rise = 0;
        else {
            static const std::pair<const char *, wchar_t> SIGNS[] = {{"emdash", 0x2014}, {"endash", 0x2013}, {"bullet", 0x2022}, {"lquote", 0x2018}, {"rquote", 0x2019},
                {"ldblquote", 0x201C}, {"rdblquote", 0x201D}, {"emspace", 0x2003}, {"enspace", 0x2002}, {"zwj", 0x200D}, {"zwnj", 0x200C}, {"ltrmark", 0x200E}, {"rtlmark", 0x200F}};
            for (auto &[name, c] : SIGNS) if (w == name) letter(c);
        }
    }
};

// ---- Reading

bool takesAny(board::Held &from) {
    for (const char *kind : {TYPE, "public.html", "public.utf8-plain-text", "public.file-url", "public.rtf"}) if (from.has(kind)) return true;
    return from.hasPicture();
}
Taken takeFrom(board::Held &from, bool plain) {
    Taken t;
    if (auto own = from.data(TYPE)) { t.own = std::move(*own); t.own.resize(std::min(t.own.size(), t.own.find('\0'))); }
    if (auto html = from.html()) t.html = std::move(*html);
    if (auto text = from.text()) t.text = std::move(*text);
    // Some apps have only this.
    if (t.html.empty() && !plain) if (auto rtf = from.data("public.rtf"); rtf && rtf->size() < 64 << 20) t.html = Rtf(*rtf).html();
    for (auto &f : from.files()) t.files.push_back(narrow(f));
    if (!t.any()) t.picture = from.picture();
    return t;
}
void keepPicture(std::function<std::optional<board::Picture>()> make, std::function<void(std::string)> then) {
    // A large one takes a while.
    sys::aside([make = std::move(make), then = std::move(then)] {
        std::string path;
        if (auto p = make()) {
            std::string file = std::move(p->bytes);
            if (p->kind != "public.png") { auto pixels = pics::decoded(file); file = pixels ? pics::png(*pixels) : std::string(); }
            wchar_t temp[MAX_PATH + 1];
            // In a folder of its own, so that the file has a name to show.
            if (!file.empty() && GetTempPathW(MAX_PATH + 1, temp)) {
                const std::wstring folder = sys::under(temp, sys::uniqueName()), to = sys::under(folder, L"Pasted picture.png");
                if (sys::makeFolder(folder) && sys::writeFile(to, file)) path = narrow(to); else log("a pasted picture could not be written: %lu", GetLastError());
            }
        }
        post([then, path] { then(path); });
    });
}

VEIN_LOAD {
    onCall("rich_board", [](uint32_t request, Reader r) {
        board::Clip c;
        // The end is marked, for the clipboard may give more room than was asked for.
        std::string own(r.str());
        own += '\0';
        c.html = r.str();
        c.text = r.str();
        c.data.emplace_back(TYPE, std::move(own));
        const bool ok = board::copy(c);
        const auto why = sys::failureNow();
        if (!ok) log("could not copy: %s", why.words.c_str());
        if (!request) return;
        if (ok) reply(request, sys::DONE); else sys::answer(request, why);
    });
}
}
