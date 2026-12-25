// The terminal, `term` with facet 570: what base/term_view.blood wrote, its keys, the pointer, input methods and assistive
// technology. The screen itself is Blood's, base/term.blood; here is what shows of it, and about a screen more each way. It
// follows host/shared/term.blood and host/mac/term.blood, with the keys of docs/windows-blood.md.
#include "rows.h"
#include "../access/access.h"
#include "../drop/drag.h"
#include "../overlay/words.h"
#include "../text/field.h"
#include "../text/input.h"
#include "../text/layout.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#pragma comment(lib, "user32.lib")

namespace vein::term {

namespace {

enum : uint32_t { SIZED = 6700, SEEN, TYPED, KEY, PASTED, POINTED, PICKED, PICKED_ALL, COPIED };
enum : uint32_t { DOWN, MOVED, UP };

/// What `Term.draw` writes before the rows, in the same order. Lines count from the first that is kept.
struct Frame { uint32_t gone, lines, cols, rows, flags, shape, line, col, fromLine, fromCol, toLine, toCol, turn, top, first, count; };
enum { HAS_CURSOR = 1, FOLLOWS = 2 };

Point through(const Matrix &m, Point p) { return {p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32}; }

/// All rows of a terminal scroll in it. Heights in them count from the top of the first line that is kept. The text it speaks of is
/// that of the rows it knows, with a line break between them.
class TermNode final : public Node, public text::Acts, public access::Speaks {
    static constexpr float BAR = 12, THIN = 2, FAT = 6; // the room of the scroll bar, and its thumb at rest and under the pointer
public:
    TermNode() : in(*this), reads(*this), typing(in) {}
    ~TermNode() override { vein::cancel(pulling); vein::cancel(fading); stopFrames(gliding); if (caretOf) DestroyCaret(); }

    // ---- What Blood says

    void args(Reader r) override {
        // Now it has its slot.
        if (!std::exchange(drops, true)) takeDrops();
        coming.assign(reinterpret_cast<const char *>(r.at), size_t(r.end - r.at));
        pending = true;
        later();
    }
    void look(Reader r) {
        if (!r.has()) return;
        const std::string_view font = r.str();
        const float s = r.f32(), high = r.f32();
        families = font;
        size = s >= 1 ? std::min(s, 200.f) : 13;
        row = std::clamp(high, 4.f, 400.f);
        left = r.f32(); top = r.f32(); right = r.f32(); bottom = r.f32();
        shape = r.u32();
        for (VeinColor &c : colors) c = r.color();
        redraw();
        later();
    }
    void setFrame(Rect r, bool animate) override {
        const bool same = r.w == frame.w && r.h == frame.h;
        Node::setFrame(r, animate);
        if (!same) later();
    }

    // ---- What the core asks

    bool focusable() override { return true; }
    bool types() override { return true; }
    uint32_t cursor(Point p) override { return overBar(p) ? 0 : 2; }
    uint32_t rolls() override { return most() > 0.5f ? 2 : 0; }
    void draw(Draw &d) override;
    void focus(bool on, Focused how) override;
    bool key(const Key &k) override;
    bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result) override;
    bool press(const Press &p) override;
    void gone() override { leaves_ = true; typing.focus(false); }

    // ---- Menus and other parts

    bool can(text::Act a) override {
        switch (a) {
            case text::Act::Copy: return selects();
            case text::Act::Paste: return board::hasText() || IsClipboardFormatAvailable(CF_HDROP);
            case text::Act::SelectAll: return now.lines > 0;
            default: return false;
        }
    }
    void act(text::Act a) override {
        typing.finish();
        switch (a) {
            case text::Act::Copy: copy(); break;
            case text::Act::Paste: paste(); break;
            case text::Act::SelectAll: tell(PICKED_ALL); break;
            default: break;
        }
    }
    bool insert(std::wstring_view s, const Point *) override {
        typing.finish();
        return tell(PASTED, narrow(s));
    }

    // ---- For assistive technology

    void axAbout(uint32_t, access::About &a) override {
        a.role = access::R_DOCUMENT;
        if (a.name.empty()) a.name = "Terminal";
    }
    access::Words *axWords() override { return &reads; }

private:
    /// What an input method knows: only what it composes. The lines of a program are not its to change.
    struct In final : text::Typed {
        TermNode &n;
        explicit In(TermNode &n) : n(n) {}
        Shown shown() override { return {n.composed, 0, std::min(n.composedFrom, n.composedTo), std::max(n.composedFrom, n.composedTo), n.composedTo < n.composedFrom}; }
        void type(const text::Composed &c) override { n.compose(c); }
        Rect boxOf(uint32_t from, uint32_t to) override { return n.inWindow(n.composedBox(from, to)); }
        Rect box() override { return n.inWindow({0, 0, n.frame.w, n.frame.h}); }
        uint32_t placeOf(Point p) override { return n.composedAt(n.local(p)); }
        Window *shownIn() override { return n.window(); }
    } in;
    struct Reads final : access::Words {
        TermNode &n;
        explicit Reads(TermNode &n) : n(n) {}
        uint32_t length() override { return uint32_t(n.text().size()); }
        std::wstring slice(access::Range r) override { return n.text().substr(std::min(r.at, length()), r.length); }
        std::vector<Rect> rects(access::Range r) override {
            std::vector<Rect> all;
            const float low = n.port(), high = low + n.showing;
            for (Rect b : n.boxes(r.at, r.end())) {
                const float y = std::max(b.y + n.shift(), low), end = std::min(b.y + n.shift() + b.h, high);
                if (end > y) all.push_back({b.x, y, b.w, end - y});
            }
            return all;
        }
        uint32_t at(Point p) override { return n.placeAt(n.inRows(p)); }
        access::Range line(uint32_t at) override { return n.rangeOf(n.lineAt(at)); }
        access::Range type(uint32_t at, access::Type &t) override { return n.typeAt(at, t); }
        access::Range seen() override {
            const uint32_t a = n.placeAt({0, n.scroll + 1}), b = n.placeAt({1e6f, n.scroll + n.showing - 1});
            return {a, b - std::min(a, b)};
        }
        void show(access::Range r) override { n.showLine(n.lineAt(r.at)); }
        bool selects() override { return true; }
        access::Range selection() override {
            if (!n.selects()) return {caret(), 0};
            const uint32_t a = n.placeOf(n.now.fromLine, n.now.fromCol), b = n.placeOf(n.now.toLine, n.now.toCol);
            return {a, b - std::min(a, b)};
        }
        uint32_t caret() override { return n.placeOf(n.now.line, n.now.col); }
        bool select(access::Range r) override {
            const uint32_t a = n.lineAt(r.at), b = n.lineAt(r.end());
            n.pick(n.now.first + a, n.colOf(r.at, a), n.now.first + b, n.colOf(r.end(), b));
            return true;
        }
    } reads;
    text::Typing typing;

    // ---- Telling Blood

    /// The app may take the terminal away while it hears of something: false when it did.
    bool tell(uint32_t code, std::string_view body = {}) {
        if (leaves_ || !live()) return false;
        const Ref me(this);
        emit(slot, code, 0, body);
        return me.get() == this;
    }
    bool say(uint32_t code, std::string_view words) { return words.empty() || tell(code, words); }
    bool pick(uint32_t line, uint32_t col, uint32_t toLine, uint32_t toCol) {
        Bytes b;
        b.u32(now.gone); b.u32(line); b.u32(col); b.u32(toLine); b.u32(toCol);
        return tell(PICKED, b);
    }
    /// Tells what shows when Blood has to know: whether that is the end, and before rows come in sight that are not there.
    bool tellSeen(bool always) {
        if (pending || !high || showing <= 0) return true;
        const uint32_t first = uint32_t(std::max(scroll / row + 0.001f, 0.f)), near_ = high / 2, end = now.first + uint32_t(rows.size());
        const bool out = !follows && ((now.first && first < now.first + near_) || (end < now.lines && first + high + near_ > end));
        if (!out && !(always && !follows) && told && toldFollows == follows && toldRows == high) return true;
        told = true; toldFollows = follows; toldRows = high;
        Bytes b;
        b.u32(follows); b.u32(first); b.u32(now.gone); b.u32(high);
        return tell(SEEN, b);
    }

    // ---- What came

    void later() {
        if (std::exchange(waits, true)) return;
        afterCommit([me = Ref(this)] { if (auto *n = static_cast<TermNode *>(me.get())) { n->waits = false; n->settle(); } });
    }
    /// Shows what came with the last batch.
    void settle() {
        const uint32_t line = now.line, col = now.col, gone = now.gone;
        bool words = false, picked = false;
        if (pending) build(words, picked);
        if (!fit()) return;
        redraw();
        if (words) access::wordsChanged(this);
        if (words || picked || line != now.line || col != now.col || gone != now.gone) access::selectionChanged(this);
        if (active) typing.placed();
    }
    std::shared_ptr<Row> rowOf(uint32_t line) const { return line >= now.first && line - now.first < rows.size() ? rows[line - now.first] : nullptr; }
    void build(bool &words, bool &picked) {
        pending = false;
        const auto *from = reinterpret_cast<const uint8_t *>(coming.data());
        if (coming.size() < sizeof(Frame)) return;
        const Frame was = now;
        memcpy(&now, from, sizeof now);
        picked = was.fromLine - was.gone != now.fromLine - now.gone || was.toLine - was.gone != now.toLine - now.gone || was.fromCol != now.fromCol || was.toCol != now.toCol;
        // Rows that look the same keep what they are drawn with, wherever they went.
        std::unordered_map<std::string_view, std::shared_ptr<Row>> known;
        for (auto &r : rows) known.emplace(r->body, r);
        std::vector<std::shared_ptr<Row>> next;
        Reader r{from + sizeof now, from + coming.size()};
        for (uint32_t i = 0; i < now.count && r.at < r.end; i++) {
            const std::string_view body = r.data();
            auto had = known.find(body);
            if (had == known.end()) {
                auto fresh = std::make_shared<Row>(std::string(body));
                had = known.emplace(fresh->body, fresh).first;
            }
            next.push_back(had->second);
        }
        words = next != rows;
        rows = std::move(next);
        if (words) textKnown = false;
    }
    /// How many cells fit, and what shows of the rows. Whole rows only, so that a full screen has no piece of another line above it: what
    /// is left over is at the top. False when the terminal is gone.
    bool fit() {
        const Window *w = window();
        const float dots = w ? w->scale() : faces.scale > 0 ? faces.scale : 1;
        if (size <= 0 || frame.w <= 0 || frame.h <= 0 || !faces.make(families, size, dots)) return true;
        base = std::round(((row - faces.ascent - faces.descent) / 2 + faces.ascent) * dots) / dots;
        thick = std::max(1.f, std::round(size / 13 * dots) / dots);
        const uint32_t c = uint32_t(std::clamp((frame.w - left - right) / faces.cell + 0.001f, 1.f, 2000.f));
        const uint32_t h = uint32_t(std::clamp((frame.h - top - bottom) / row + 0.001f, 1.f, 1000.f));
        if (c != cols || h != high) {
            // Where it is scrolled to has to be known before the lines wrap anew.
            if (cols && !tellSeen(true)) return false;
            cols = c; high = h;
            Bytes b;
            b.u32(c); b.u32(h);
            if (!tell(SIZED, b)) return false;
        }
        showing = float(high) * row;
        wants();
        return tellSeen(false);
    }
    float most() const { return std::max(float(now.lines) * row - showing, 0.f); }
    /// Scrolls so that what is seen stays in sight.
    void wants() {
        const float end = most();
        const bool turned = now.turn != lastTurn;
        if (turned) follows = now.flags & FOLLOWS;
        if (follows || turned) stopGliding();
        if (follows) scroll = end;
        else if (turned) scroll = float(now.top) * row;
        // Lines that went leave the others where they are.
        else if (now.gone != lastGone) { const float by = float(now.gone - lastGone) * row; scroll -= by; goal -= by; }
        lastTurn = now.turn; lastGone = now.gone;
        scroll = std::clamp(scroll, 0.f, end);
        goal = std::clamp(goal, 0.f, end);
    }

    // ---- Scrolling

    void stopGliding() { stopFrames(gliding); gliding = 0; }
    /// The user scrolls there.
    bool scrollTo(float to, bool glides) {
        goal = std::clamp(to, 0.f, most());
        follows = goal >= most() - 1;
        flash();
        if (glides && !reduceMotion()) {
            if (!gliding) gliding = frames([me = Ref(this), last = vein::now()](double t) mutable {
                auto *n = static_cast<TermNode *>(me.get());
                if (!n) return false;
                const float share = 1 - std::exp(-float(t - last) / 45), rest = n->goal - n->scroll;
                last = t;
                const bool there = std::abs(rest) < 0.5f;
                n->scroll = there ? n->goal : n->scroll + rest * share;
                if (there) n->gliding = 0;
                n->moved();
                return !there;
            });
            return tellSeen(false);
        }
        stopGliding();
        scroll = goal;
        return moved();
    }
    bool moved() {
        redraw();
        if (active) typing.placed();
        return tellSeen(false);
    }
    void showLine(uint32_t known) {
        const float y = float(now.first + known) * row;
        if (y < scroll) scrollTo(y, false); else if (y + row > scroll + showing) scrollTo(y + row - showing, false);
    }
    bool barShows() const { return overIt || held == BARS || vein::now() < barUntil; }
    bool overBar(Point p) const { return most() > 0.5f && barShows() && inTrack(p); }
    bool inTrack(Point p) const { return p.x >= frame.w - BAR && p.x < frame.w && p.y >= port() && p.y < port() + showing; }
    Rect thumb() const {
        const float all = most(), way = showing - 4, h = std::min(std::max(way * showing / (showing + all), 24.f), way), w = overIt || held == BARS ? FAT : THIN;
        return {frame.w - w - 3, port() + 2 + (way - h) * (all > 0 ? scroll / all : 0), w, h};
    }
    /// The bar shows for a while.
    void flash() {
        barUntil = vein::now() + 850;
        vein::cancel(fading);
        fading = after(900, [me = Ref(this)] { if (auto *n = static_cast<TermNode *>(me.get())) { n->fading = 0; n->redraw(); } });
    }

    // ---- Where things are

    /// Where the rows that show begin, and what to add to a height among all rows, in the node's points.
    float port() const { return std::max(frame.h - bottom - showing, 0.f); }
    float shift() const { return port() - scroll; }
    Point inRows(Point p) const { return {p.x, p.y - shift()}; }
    float x(uint32_t col) const { return left + nudge + float(col) * faces.cell; }
    Rect box(uint32_t line, uint32_t from, uint32_t to) const { return {x(from), float(line) * row, x(to) - x(from), row}; }
    Rect inWindow(Rect r) const {
        const Matrix m = toWindow();
        const Point a = through(m, {r.x, r.y}), b = through(m, {r.x + r.w, r.y + r.h});
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)};
    }
    bool selects() const { return now.fromLine != now.toLine || now.fromCol != now.toCol; }

    const std::wstring &text() {
        if (std::exchange(textKnown, true)) return words;
        words.clear();
        starts.clear();
        for (size_t i = 0; i < rows.size(); i++) {
            if (i) words += L'\n';
            starts.push_back(uint32_t(words.size()));
            words += rows[i]->text;
        }
        return words;
    }
    uint32_t placeOf(uint32_t line, uint32_t col) {
        text();
        if (rows.empty() || line < now.first) return 0;
        const uint32_t i = line - now.first;
        return i >= rows.size() ? uint32_t(words.size()) : starts[i] + rows[i]->unitsAt(col);
    }
    /// The row of the text a place is in, from 0.
    uint32_t lineAt(uint32_t place) {
        text();
        return starts.empty() ? 0 : uint32_t(std::upper_bound(starts.begin(), starts.end(), place) - starts.begin()) - 1;
    }
    access::Range rangeOf(uint32_t line) {
        text();
        if (line >= starts.size()) return {uint32_t(words.size()), 0};
        return {starts[line], (line + 1 < starts.size() ? starts[line + 1] : uint32_t(words.size())) - starts[line]};
    }
    uint32_t colOf(uint32_t place, uint32_t line) { text(); return line < rows.size() ? rows[line]->colAt(place - std::min(starts[line], place)) : 0; }
    uint32_t placeAt(Point p) {
        return placeOf(uint32_t(std::clamp(std::floor(p.y / row), 0.f, 1e9f)), uint32_t(std::clamp(std::round((p.x - left) / std::max(faces.cell, 0.1f)), 0.f, 1e6f)));
    }
    std::vector<Rect> boxes(uint32_t from, uint32_t to) {
        std::vector<Rect> all;
        if (rows.empty()) return all;
        const uint32_t first = lineAt(from), last = lineAt(to);
        for (uint32_t i = first; i <= last; i++) {
            const uint32_t a = i == first ? colOf(from, i) : 0, b = i == last ? colOf(to, i) : now.cols;
            if (b > a) all.push_back(box(now.first + i, a, b));
        }
        return all;
    }
    /// How the text looks at a place, and how far that goes on.
    access::Range typeAt(uint32_t place, access::Type &t) {
        t.family = faces.name; t.size = size; t.weight = 400; t.fg = colors[TEXT]; t.bg = colors[BACK];
        const uint32_t line = lineAt(place);
        if (line >= rows.size()) return {0, uint32_t(words.size())};
        const Row &r = *rows[line];
        const uint32_t col = colOf(place, line), from = starts[line], in = place - std::min(from, place);
        const access::Range all = rangeOf(line);
        uint32_t end = 0;
        for (const Cells &c : r.runs) {
            const uint32_t a = r.unitsAt(c.at), b = r.unitsAt(c.at + c.count);
            end = std::max(end, b);
            if (col < c.at || col >= c.at + c.count || in >= b) continue;
            const bool turned = c.style & INVERSE;
            t.weight = c.style & BOLD ? 700 : 400;
            t.italic = c.style & ITALIC; t.underlined = c.style & UNDER; t.struck = c.style & STRIKE;
            t.fg = named(turned ? c.bg : c.fg, turned ? BACK : TEXT, colors);
            t.bg = named(turned ? c.fg : c.bg, turned ? TEXT : BACK, colors);
            return {from + a, b - a};
        }
        return {from + std::min(end, in), all.end() - from - std::min(end, in)};
    }

    // ---- Input methods. What is composed stays here, over the rows at the cursor, until it is typed

    void compose(const text::Composed &c) {
        const uint32_t n = uint32_t(composed.size()), at = std::min(c.at, n);
        composed.replace(at, std::min(c.length, n - at), c.text);
        const uint32_t all = uint32_t(composed.size());
        composedFrom = std::min(c.from, all); composedTo = std::min(c.to, all);
        clauses = c.clauses;
        composedLine.Reset();
        sent = std::min(sent, all);
        // What comes before the part that is still open is final.
        const uint32_t open = c.composing ? std::clamp(c.start, sent, all) : all;
        const std::wstring final = composed.substr(sent, open - sent);
        sent = open;
        if (!c.composing) { composed.clear(); clauses.clear(); composedFrom = composedTo = sent = 0; }
        redraw();
        say(TYPED, narrow(final));
    }
    /// The part of it that is not typed yet.
    std::wstring openPart() const { return composed.substr(std::min<size_t>(sent, composed.size())); }
    IDWriteTextLayout *openLine() {
        if (!composedLine && faces) composedLine = term::line(faces, openPart());
        return composedLine.Get();
    }
    /// At the cursor, or as far before it as it takes to fit.
    Rect openBox() {
        DWRITE_TEXT_METRICS m{};
        if (auto *l = openLine()) l->GetMetrics(&m);
        const float w = std::ceil(m.widthIncludingTrailingWhitespace);
        return {std::max(std::min(x(now.col), frame.w - right - w), left), float(now.line) * row, w, row};
    }
    float openX(uint32_t place) {
        FLOAT px = 0, py = 0;
        DWRITE_HIT_TEST_METRICS m{};
        if (auto *l = openLine()) l->HitTestTextPosition(place - std::min(place, sent), FALSE, &px, &py, &m);
        return px;
    }
    Rect composedBox(uint32_t from, uint32_t to) {
        Rect r;
        if (composed.size() <= sent) r = box(now.line, now.col, now.col + 1);
        else {
            const float a = openX(from), b = openX(to);
            r = openBox();
            r = {r.x + std::min(a, b), r.y, std::max(std::abs(b - a), 1.f), r.h};
        }
        r.y += shift();
        return r;
    }
    uint32_t composedAt(Point p) {
        BOOL after = FALSE, inside = FALSE;
        DWRITE_HIT_TEST_METRICS m{};
        if (composed.size() <= sent || !openLine()) return uint32_t(composed.size());
        openLine()->HitTestPoint(p.x - openBox().x, base, &after, &inside, &m);
        return sent + m.textPosition + (after ? m.length : 0);
    }

    // ---- The clipboard and drops

    void copy() { if (selects()) tell(COPIED); }
    void paste() {
        if (auto s = board::text(); s && !s->empty()) { tell(PASTED, *s); return; }
        std::vector<std::wstring> files;
        if (board::Now b; b) files = b.files();
        say(PASTED, pathsOf(files));
    }
    /// Paths as they are written in a shell, those with a blank or another mark in quotes.
    static std::string pathsOf(const std::vector<std::wstring> &files) {
        std::string all;
        for (auto &f : files) {
            if (!all.empty()) all += ' ';
            const bool marks = f.find_first_of(L" &()[]{}^=;!'+,`~%$@#") != f.npos;
            all += marks ? "\"" + narrow(f) + "\"" : narrow(f);
        }
        return all;
    }
    void takeDrops() {
        const auto how = [](Node &n, const drag::Over &o) -> uint32_t {
            // Files are for the app where it takes them itself.
            if (o.what.has("public.file-url") ? drag::wantsFiles(&n) : !o.what.has("public.utf8-plain-text")) return drag::NONE;
            return o.allowed & drag::COPY ? drag::COPY : o.allowed & drag::LINK;
        };
        drag::takes(this, {how, nullptr, [how](Node &node, const drag::Over &o) -> uint32_t {
            const uint32_t does = how(node, o);
            if (!does) return does;
            auto &n = static_cast<TermNode &>(node);
            std::string s = pathsOf(o.what.files());
            if (s.empty()) if (auto words = o.what.text()) s = *words;
            if (s.empty()) return drag::NONE;
            n.typing.finish();
            const Ref me(&n);
            n.tell(PASTED, s);
            if (Node *still = me.get()) if (Window *w = still->window()) w->focus(still);
            return does;
        }});
    }
    void menuAt(Point p, bool byKey) {
        Window *w = window();
        if (!w) return;
        const Point q = through(toWindow(), p);
        const POINT at = w->screen(q);
        menu::Where where;
        where.over = w;
        where.anchor = {at.x, at.y, at.x, at.y};
        where.byKey = byKey;
        std::vector<menu::Item> items;
        auto add = [&](text::Act a, const char *symbol, words::Own word, const char *chord) {
            items.push_back(menu::item(std::string(symbol) + words::own(word), chord, [me = Ref(this), a] { if (auto *n = static_cast<TermNode *>(me.get())) n->act(a); }));
            items.back().off = !can(a);
        };
        add(text::Act::Copy, "doc.on.doc|", words::Copy, "ctrl+c");
        add(text::Act::Paste, "doc.on.clipboard|", words::Paste, "ctrl+v");
        items.push_back(menu::line());
        add(text::Act::SelectAll, "", words::SelectAll, "ctrl+shift+a");
        menu::open(std::move(items), std::move(where));
    }

    // ---- The pointer

    bool pointed(uint32_t phase, Point p, uint32_t clicks, bool extends) {
        const Point q = inRows(p);
        Bytes b;
        b.u32(phase);
        b.u32(uint32_t(std::clamp(std::floor(q.y / row), 0.f, float(std::max(now.lines, 1u) - 1))));
        b.u32(now.gone);
        b.f32(std::clamp((q.x - left) / std::max(faces.cell, 0.1f), 0.f, 1e6f));
        b.u32(std::max(clicks, 1u));
        b.u32(extends);
        return tell(POINTED, b);
    }
    /// Beyond an edge it scrolls on while the pointer rests.
    void pull() {
        const float over = pointer.y < port() ? pointer.y - port() : pointer.y > port() + showing ? pointer.y - port() - showing : 0;
        if (held != SELECTS || over == 0) { vein::cancel(pulling); pulling = 0; return; }
        const float by = (over < 0 ? -1.f : 1.f) * row * (1 + std::floor(std::abs(over) / (2 * row)));
        if (scrollTo(scroll + by, false)) pointed(MOVED, pointer, 1, false);
    }

    /// A caret of Windows' own that nobody sees, for the magnifier and others that follow it.
    void mirrorCaret() {
        Window *w = active ? window() : nullptr;
        const HWND h = w ? w->hwnd() : nullptr;
        if (!h || GetFocus() != h) return;
        const Rect r = inWindow(composedBox(composedTo, composedTo));
        const RECT px{LONG(std::lround(r.x * w->scale())), LONG(std::lround(r.y * w->scale())), 0, std::max(LONG(std::lround(r.h * w->scale())), 1l)};
        if (caretOf != h || caretAt.bottom != px.bottom) { CreateCaret(h, nullptr, 1, int(px.bottom)); caretOf = h; caretAt = {-1, -1, 0, px.bottom}; }
        if (caretAt.left != px.left || caretAt.top != px.top) { SetCaretPos(int(px.left), int(px.top)); caretAt = px; }
    }
    void drawRow(Draw &d, Row &r, uint32_t line, float y, float end);
    void drawCursor(Draw &d);
    void drawComposed(Draw &d);

    // What Blood said
    std::string coming, families;
    bool pending = false, waits = false, drops = false, leaves_ = false;
    Frame now{};
    std::vector<std::shared_ptr<Row>> rows; // those that are known, from `now.first` on
    float size = 0, row = 18, left = 0, top = 0, right = 0, bottom = 0;
    uint32_t shape = 0;
    VeinColor colors[20]{};
    // How it is drawn
    Faces faces;
    float base = 0, thick = 1;
    // From the node's own places to whole pixels of the window, so that the cells meet without a seam
    float nudge = 0, sink = 0;
    // What shows: from `scroll` on, `showing` high. `follows`: that is the end, and it stays there
    float scroll = 0, showing = 0, goal = 0;
    bool follows = true;
    uint32_t cols = 0, high = 0, lastTurn = 0, lastGone = 0;
    bool told = false, toldFollows = false;
    uint32_t toldRows = 0;
    Ticket gliding = 0;
    double barUntil = 0;
    Timer fading = 0, pulling = 0;
    // The text of the rows, and where each begins
    std::wstring words;
    std::vector<uint32_t> starts;
    bool textKnown = false;
    // What is composed, and how much of it was typed already
    std::wstring composed;
    uint32_t composedFrom = 0, composedTo = 0, sent = 0;
    std::vector<text::Clause> clauses;
    Com<IDWriteTextLayout> composedLine;
    wchar_t half = 0; // the first half of a character that comes in two
    bool active = false; // it has the keyboard
    enum { NOT, SELECTS, BARS, MENU } held = NOT;
    Point pointer;
    float grab = 0;
    bool overIt = false;
    HWND caretOf = nullptr;
    RECT caretAt{};
};

// ---- Drawing

void TermNode::drawRow(Draw &d, Row &r, uint32_t line, float y, float end) {
    auto block = [&](float a, float b, D2D1_COLOR_F c) { d.dc->FillRectangle({a, y, b, end}, brush(c)); };
    for (const Cells &c : r.runs) {
        const bool turned = c.style & INVERSE;
        if (!turned && !c.bg) continue;
        if (auto fill = shade(turned ? c.fg : c.bg, TEXT, colors)) block(x(c.at), x(c.at + c.count), *fill);
    }
    if (selects() && !d.paper && line >= now.fromLine && line <= now.toLine) {
        const uint32_t a = line == now.fromLine ? now.fromCol : 0, b = line == now.toLine ? now.toCol : now.cols;
        if (b > a) if (auto fill = shade(0, SELECTION, colors)) block(x(a), x(b), *fill);
    }
    const float on = y + base;
    const auto inkOf = [&](const Cells &c) {
        const bool turned = c.style & INVERSE;
        auto ink = shade(turned ? c.bg : c.fg, turned ? BACK : TEXT, colors);
        if (ink && c.style & DIM) ink->a *= 0.6f;
        return ink;
    };
    for (const Ink &i : r.inks(faces)) if (auto ink = inkOf(r.runs[i.run])) term::draw(d, i, {left + nudge, on}, brush(*ink));
    for (const Cells &c : r.runs) {
        if (c.style & HIDDEN || !(c.style & (UNDER | STRIKE))) continue;
        const auto ink = inkOf(c);
        if (!ink) continue;
        const float middle = std::round((on - faces.middle + sink) * d.scale) / d.scale - sink, low = std::round((on + 2 + sink) * d.scale) / d.scale - sink;
        if (c.style & UNDER) d.dc->FillRectangle({x(c.at), low, x(c.at + c.count), low + thick}, brush(*ink));
        if (c.style & STRIKE) d.dc->FillRectangle({x(c.at), middle - thick, x(c.at + c.count), middle}, brush(*ink));
    }
}
void TermNode::drawCursor(Draw &d) {
    if (!(now.flags & HAS_CURSOR) || clear(colors[CURSOR])) return;
    const auto at = rowOf(now.line);
    Rect r = box(now.line, now.col, now.col + (at ? at->wideAt(now.col) : 1));
    const float y = std::round((r.y + shift() + sink) * d.scale) / d.scale - sink, end = std::round((r.y + r.h + shift() + sink) * d.scale) / d.scale - sink;
    auto *b = brush(colors[CURSOR]);
    const uint32_t s = now.shape ? (now.shape - 1) / 2 : shape;
    const float heavy = std::max(2.f, thick * 2), half_ = 0.5f / d.scale;
    if (!active) d.dc->DrawRectangle({r.x + half_, y + half_, r.x + r.w - half_, end - half_}, b, 1 / d.scale);
    else if (s == 0) d.dc->FillRectangle({r.x, y, r.x + r.w, end}, b);
    else if (s == 1) d.dc->FillRectangle({r.x, end - heavy, r.x + r.w, end}, b);
    else d.dc->FillRectangle({r.x, y, r.x + heavy, end}, b);
}
void TermNode::drawComposed(Draw &d) {
    Rect r = openBox();
    r.y = std::round((r.y + shift() + sink) * d.scale) / d.scale - sink;
    if (auto back = shade(0, BACK, colors)) d.dc->FillRectangle(r.d2d(), brush(*back));
    const auto ink = shade(0, TEXT, colors);
    auto *l = openLine();
    if (!ink || !l) return;
    DWRITE_LINE_METRICS m{};
    UINT32 n = 0;
    l->GetLineMetrics(&m, 1, &n);
    auto *b = brush(*ink);
    d.dc->DrawTextLayout({r.x, r.y + base - m.baseline}, l, b, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    const float y = r.y + base + 2;
    d.dc->FillRectangle({r.x, y, r.x + r.w, y + thick}, b);
    // The part that is being converted has a stronger line.
    for (const text::Clause &c : clauses) if (c.bold && c.at + c.length > sent) d.dc->FillRectangle({r.x + openX(c.at) + 1, y, r.x + openX(c.at + c.length) - 1, y + 2 * thick}, b);
    if (!active) return;
    const float from = openX(std::min(composedFrom, composedTo)), to = openX(std::max(composedFrom, composedTo));
    if (to > from) d.dc->FillRectangle({r.x + from, y, r.x + to, y + 2 * thick}, b);
    else d.dc->FillRectangle({r.x + from, r.y, r.x + from + thick, r.y + r.h}, b);
}
void TermNode::draw(Draw &d) {
    if (!faces || showing <= 0) return;
    // Its window is on a screen of another scale.
    if (const Window *w = window(); w && !d.picture && !d.paper && w->scale() != faces.scale) post([me = Ref(this)] { if (auto *n = static_cast<TermNode *>(me.get())) n->later(); });
    const float start = port();
    d.dc->PushAxisAlignedClip({0, start, frame.w, start + showing}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    auto whole = [&](float v, float by) { return std::round((v + by) * d.scale) / d.scale - by; };
    nudge = whole(left, d.at.dx) - left;
    sink = d.at.dy;
    auto pixel = [&](float y) { return whole(y, sink); };
    const int64_t first = now.first, from = std::max<int64_t>(int64_t(std::floor(scroll / row)) - first, 0);
    const int64_t to = std::min<int64_t>(int64_t(std::ceil((scroll + showing) / row)) - first, int64_t(rows.size()));
    for (int64_t i = from; i < to; i++) {
        const float y = float(first + i) * row + shift();
        drawRow(d, *rows[size_t(i)], uint32_t(first + i), pixel(y), pixel(y + row));
    }
    if (!d.paper) { if (composed.size() > sent) drawComposed(d); else drawCursor(d); }
    d.dc->PopAxisAlignedClip();
    if (d.paper) return;
    if (!d.picture) mirrorCaret();
    if (most() > 0.5f && barShows()) {
        const Rect t = thumb();
        d.dc->FillRoundedRectangle(D2D1::RoundedRect(t.d2d(), t.w / 2, t.w / 2), brush(dark() ? D2D1::ColorF(0xFFFFFF, 0.54f) : D2D1::ColorF(0, 0.45f)));
    }
}

// ---- The focus and the keys

void TermNode::focus(bool on, Focused) {
    const Ref me(this);
    active = on;
    redraw();
    if (!on && std::exchange(caretOf, nullptr)) DestroyCaret();
    // Without the keyboard what was composed is typed as it is.
    typing.focus(on);
    if (me.get() == this && !on) half = 0;
}

/// What to send for a key, by the names of `View.keys`; empty for one that types, or belongs to the app or to Windows.
static std::string chordOf(const Key &k) {
    if (k.mods & M_WIN) return {};
    const bool ctrl = k.mods & M_CTRL, alt = k.mods & M_ALT, shift = k.mods & M_SHIFT;
    const std::string held = std::string(ctrl ? "ctrl+" : "") + (alt ? "alt+" : "") + (shift ? "shift+" : "");
    switch (k.vk) {
        // Between tabs and windows.
        case VK_TAB: return ctrl || alt ? std::string() : k.chord;
        case VK_SPACE: return ctrl && !alt ? "ctrl+space" : std::string();
        case VK_F4: return alt ? std::string() : k.chord;
        case VK_RETURN: case VK_BACK: case VK_DELETE: case VK_ESCAPE: case VK_PRIOR: case VK_NEXT: case VK_HOME: case VK_END:
        case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: return k.chord;
    }
    if (k.vk >= VK_F1 && k.vk <= VK_F12) return k.chord;
    if (!ctrl && !alt) return {};
    // By what the key writes on this keyboard, or its place on one of another script. With the right Alt key it types.
    std::string one = "a";
    for (; one[0] <= 'z'; one[0]++) if (k.is(held + one)) return ctrl && !alt ? "ctrl+" + one : held + one;
    if (ctrl && !alt) {
        for (char c : std::string_view("@[\\]^_26-/")) if (k.is(std::string("ctrl+") + c)) return std::string("ctrl+") + c;
        return {};
    }
    // A mark that needs Shift is that mark.
    const std::string rest = held.substr(0, held.size() - (shift ? 6 : 0));
    for (char c = '!'; c <= '~'; c++) if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && k.is(rest + c)) return rest + c;
    return {};
}
bool TermNode::key(const Key &k) {
    if (!k.down) return false;
    if (k.vk == VK_APPS) {
        const Rect c = composedBox(composedTo, composedTo);
        post([me = Ref(this), p = Point{std::clamp(c.x, 0.f, frame.w), std::clamp(c.y + c.h, 0.f, frame.h)}] { if (auto *n = static_cast<TermNode *>(me.get())) n->menuAt(p, true); });
        return true;
    }
    const bool ctrl = k.mods == M_CTRL, both = k.mods == (M_CTRL | M_SHIFT), shift = k.mods == M_SHIFT;
    const bool c = k.is("ctrl+c"), copies = (ctrl && c && selects()) || (both && k.is("ctrl+shift+c")) || (ctrl && k.vk == VK_INSERT);
    const bool pastes = (ctrl && k.is("ctrl+v")) || (both && k.is("ctrl+shift+v")) || (shift && k.vk == VK_INSERT);
    const bool all = both && k.is("ctrl+shift+a");
    const std::string chord = copies || pastes || all ? std::string() : chordOf(k);
    if (!copies && !pastes && !all && chord.empty()) return false;
    const Ref me(this);
    typing.finish();
    if (me.get() != this) return true;
    if (!all && !copies) text::hidePointer();
    if (copies) {
        const bool once = ctrl && c;
        copy();
        // Then the next one interrupts.
        if (once && me.get() == this) pick(now.line, now.col, now.line, now.col);
    } else if (pastes) paste();
    else if (all) tell(PICKED_ALL);
    else tell(KEY, chord);
    return true;
}
bool TermNode::message(UINT msg, WPARAM w, LPARAM, LRESULT &result) {
    std::wstring s;
    switch (msg) {
        case WM_CHAR: {
            const wchar_t c = wchar_t(w);
            if (IS_HIGH_SURROGATE(c)) { half = c; return true; }
            if (IS_LOW_SURROGATE(c)) { if (!half) return true; s += half; }
            half = 0;
            // Return and Tab were keys before, unless a tool typed them.
            if ((c == '\r' || c == '\n' || c == '\t') && !(mods() & (M_CTRL | M_ALT))) { typing.finish(); tell(KEY, c == '\t' ? "tab" : "return"); return true; }
            if (c < ' ' || c == 0x7F) return true;
            s += c;
            break;
        }
        case WM_UNICHAR:
            result = TRUE;
            if (w == UNICODE_NOCHAR) return true;
            if (w >= 0x10000) { s += wchar_t(0xD7C0 + (w >> 10)); s += wchar_t(0xDC00 + (w & 0x3FF)); } else if (w >= ' ' && w != 0x7F) s += wchar_t(w);
            break;
        default:
            typing.message(msg);
            return false;
    }
    const Ref me(this);
    typing.finish();
    text::hidePointer();
    if (me.get() == this) say(TYPED, narrow(s));
    return true;
}

// ---- The pointer

bool TermNode::press(const Press &p) {
    pointer = p.at;
    switch (p.phase) {
        case P_HOVER: case P_LEAVE: {
            const bool over = p.phase == P_HOVER && most() > 0.5f && inTrack(p.at) && (overIt || barShows());
            if (over != overIt) { overIt = over; if (!over) flash(); redraw(); }
            return p.phase == P_HOVER;
        }
        case P_WHEEL: {
            // With nothing to scroll the wheel is for what is around the terminal, and with Ctrl it is no scrolling.
            if (most() <= 0.5f || p.mods & M_CTRL || p.delta.y == 0) return false;
            const int raw = p.wheel[1];
            if (p.hand || !raw || raw % WHEEL_DELTA) { scrollTo(scroll - p.delta.y, false); return true; }
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            const float by = float(raw) / WHEEL_DELTA * (lines == WHEEL_PAGESCROLL ? float(std::max(high, 2u) - 1) : float(std::min<UINT>(lines, 100)));
            // To whole rows again.
            scrollTo((std::round((gliding ? goal : scroll) / row) - by) * row, true);
            return true;
        }
        case P_DOWN: {
            if (p.button > 1) return false;
            if (p.button == 0 && overBar(p.at)) {
                const Rect t = thumb();
                held = BARS;
                // Beside the thumb it jumps there.
                grab = p.at.y >= t.y && p.at.y < t.y + t.h ? p.at.y - t.y : t.h / 2;
                press({P_MOVE, p.at, {}, 0, 0, 0});
                return true;
            }
            // The app's own menu, where it gave the terminal one.
            if (p.button == 1 && paint.flags & F_MENU) return false;
            const Ref me(this);
            typing.finish();
            if (me.get() != this) return true;
            held = p.button ? MENU : SELECTS;
            if (!p.button) pointed(DOWN, p.at, p.clicks, p.mods & M_SHIFT);
            return true;
        }
        case P_MOVE:
            if (held == BARS) {
                const float way = showing - 4 - thumb().h;
                scrollTo(way > 0 ? std::clamp((p.at.y - grab - port() - 2) / way, 0.f, 1.f) * most() : 0, false);
            } else if (held == SELECTS) {
                if (!pointed(MOVED, p.at, 1, false)) return true;
                const bool out = p.at.y < port() || p.at.y > port() + showing;
                if (out && !pulling) pulling = every(40, [me = Ref(this)] { if (auto *n = static_cast<TermNode *>(me.get())) n->pull(); });
                else if (!out) { vein::cancel(pulling); pulling = 0; }
            }
            return true;
        case P_UP: case P_CANCEL: {
            const auto was = std::exchange(held, NOT);
            vein::cancel(pulling); pulling = 0;
            if (was == BARS) { flash(); redraw(); }
            if (was == SELECTS) pointed(UP, p.at, 1, false);
            if (was == MENU && p.phase == P_UP) post([me = Ref(this), at = p.at] { if (auto *n = static_cast<TermNode *>(me.get())) n->menuAt(at, false); });
            return true;
        }
    }
    return false;
}

}

VEIN_LOAD {
    onNative("term", [] { return new TermNode; });
    onFacet(570, [](uint32_t, Node *n, Reader r) { if (auto *t = dynamic_cast<TermNode *>(n)) t->look(r); });
}

}
