// Fields with more to them than text: `combo`, `search` and `tokens`.
#include "fields.h"
#include "button.h"
#include <algorithm>
#include <cmath>

namespace vein::controls {

// ---- Suggestions

/// The list under a combo box.
class Suggestions final : public Control {
public:
    static constexpr float ROW = 32, EDGE = 4;
    std::vector<std::string> rows;
    int hot = -1;
    std::function<void(std::string)> chose;
    void set(std::vector<std::string> to, int lit) {
        rows = std::move(to);
        labels.clear();
        for (auto &r : rows) labels.emplace_back(r);
        hot = lit;
        over = -1;
        show();
        access::changed(this);
    }
    float high() const { return ROW * float(std::min<size_t>(rows.size(), 9)) + 2 * EDGE; }
    void light(int to) { hot = to; show(); access::highlighted(this, uint32_t(to + 1)); }
    void show() {
        if (hot >= 0 && drawn.h > 0) scroll = std::clamp(scroll, float(hot + 1) * ROW + 2 * EDGE - drawn.h, float(hot) * ROW);
        keep();
        redraw();
    }
    void setFrame(Rect r, bool animate) override { Control::setFrame(r, animate); show(); }
    Rect row(int i) const { return {EDGE, EDGE + float(i) * ROW - scroll, drawn.w - 2 * EDGE, ROW}; }
    int partAt(Point p) override { const int i = int(std::floor((p.y + scroll - EDGE) / ROW)); return all().contains(p) && i >= 0 && i < int(rows.size()) ? i : -1; }
    bool takesKeys() override { return false; }
    bool press(const Press &p) override {
        if (p.phase != P_WHEEL) return Control::press(p);
        scroll -= p.delta.y;
        keep();
        over = p.hand ? -1 : partAt(p.at);
        redraw();
        return true;
    }
    uint32_t rolls() override { return float(rows.size()) * ROW + 2 * EDGE > drawn.h + 1 ? 2 : 0; }
    void act(int part, uint32_t) override { auto to = chose; auto s = rows[size_t(part)]; to(s); }
    void draw(Draw &d) override {
        const Palette &p = palette();
        d.dc->PushAxisAlignedClip({0, EDGE, drawn.w, drawn.h - EDGE}, D2D1_ANTIALIAS_MODE_ALIASED);
        for (int i = std::max(int(scroll / ROW), 0); i < int(rows.size()); i++) {
            const Rect r = row(i);
            if (r.y > drawn.h) break;
            const State s = i == hot && how(i) == REST ? HOVER : how(i);
            const Look l = look(SUBTLE, s);
            fill(d, inset(r, 1), 4, l.fill);
            if (i == hot && !p.plain) fill(d, turned({EDGE + 1, r.y + 8, 3, ROW - 16}), 1.5f, p.accent);
            labels[size_t(i)].draw(d, inset({r.x + 11, r.y, r.w - 22, r.h}, 0), l.ink, START, rtl());
        }
        d.dc->PopAxisAlignedClip();
        // Where it is in a long list.
        if (const float full = float(rows.size()) * ROW + 2 * EDGE; full > drawn.h + 1) {
            const float h = std::max(drawn.h * drawn.h / full, 24.f);
            fill(d, turned({drawn.w - 4, (drawn.h - h) * scroll / (full - drawn.h), 2, h}), 1, p.rail);
        }
    }
    void axAbout(uint32_t part, access::About &a) override {
        if (!part) { a.role = access::R_LIST_BOX; a.rows = int64_t(rows.size()); return; }
        if (part > rows.size()) return;
        a.role = access::R_OPTION; a.name = rows[part - 1]; a.selected = int(part) - 1 == hot; a.row = part - 1; a.presses = true;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        if (!part) for (size_t i = 0; i < rows.size(); i++) out.push_back({uint32_t(i + 1)});
        return out;
    }
    Rect axPlace(uint32_t part) override { return row(int(part) - 1); }
    bool axPress(uint32_t part) override { if (!part || part > rows.size()) return false; act(int(part) - 1, 0); return true; }
private:
    void keep() { scroll = std::clamp(scroll, 0.f, std::max(float(rows.size()) * ROW + 2 * EDGE - drawn.h, 0.f)); }
    std::vector<Label> labels;
    float scroll = 0;
};

/// `combo`: a field with suggestions behind the arrow, and the fitting ones while one types.
struct Combo final : Field {
    static constexpr int ARROW = 1;
    std::vector<std::string> choices;
    Combo() { entry.changed = [this] { suggest(true); entry.tell(ON_TEXT); }; }
    void args(Reader r) override {
        const FieldArgs f = readField(r);
        take(f);
        choices = strings(r);
        entry.give(f.text);
        place();
    }
    void setFrame(Rect r, bool animate) override { Field::setFrame(r, animate); place(); }
    void place() { const float pad = metrics(size).pad; entry.room = turned({pad, 0, std::max(drawn.w - pad - SPOT - 4, 1.f), drawn.h}); }
    Rect arrow() const { return turned({drawn.w - SPOT - 2, 0, SPOT, drawn.h}); }
    int partAt(Point p) override { return !all().contains(p) ? -1 : arrow().contains(p) ? ARROW : TEXT; }
    Suggestions *list() const { return static_cast<Suggestions *>(flyout::on(*this)); }
    static bool begins(const std::string &s, const std::string &with) {
        const std::wstring a = wide(s), b = wide(with);
        return a.size() >= b.size() && CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, a.c_str(), int(b.size()), b.c_str(), int(b.size()), nullptr, nullptr, 0) == CSTR_EQUAL;
    }
    void suggest(bool fitting) {
        const std::string now = entry.said();
        std::vector<std::string> rows;
        for (auto &c : choices) if (!fitting || (!now.empty() && begins(c, now))) rows.push_back(c);
        // What is typed out needs no suggestion.
        if (rows.empty() || (fitting && rows.size() == 1 && rows[0] == now)) { if (list()) flyout::close(); return; }
        const auto at = std::find(rows.begin(), rows.end(), now);
        const int lit = at == rows.end() ? -1 : int(at - rows.begin());
        if (Suggestions *s = list()) { s->set(std::move(rows), lit); flyout::resize({drawn.w, s->high()}); return; }
        auto *s = new Suggestions;
        s->dir = rtl() ? 2 : 1;
        s->chose = [this, me = Ref(this)](std::string to) { if (me) { flyout::close(); pick(std::move(to)); } };
        s->set(std::move(rows), lit);
        flyout::open(*this, s, {drawn.w, s->high()}, false);
    }
    void pick(std::string to) { entry.put(to, true); entry.tell(ON_TEXT); }
    using Field::act;
    void act(int part, uint32_t) override {
        if (part != ARROW) return;
        if (list()) flyout::close(); else suggest(false);
    }
    bool key(const Key &k) override {
        if (off || !k.down) return false;
        if ((k.vk == VK_F4 && !k.mods) || ((k.vk == VK_DOWN || k.vk == VK_UP) && k.mods == M_ALT)) { act(ARROW, 0); return true; }
        if (!k.mods && (k.vk == VK_DOWN || k.vk == VK_UP)) {
            Suggestions *s = list();
            const auto &rows = s ? s->rows : choices;
            if (rows.empty()) return true;
            const int n = int(rows.size()), by = k.vk == VK_DOWN ? 1 : -1;
            const auto found = std::find(rows.begin(), rows.end(), entry.said());
            const int from = s ? s->hot : found == rows.end() ? -1 : int(found - rows.begin());
            const int to = from < 0 ? by > 0 ? 0 : n - 1 : std::clamp(from + by, 0, n - 1);
            if (to == from) return true;
            const std::string said = rows[size_t(to)];
            if (s) s->light(to);
            pick(said);
            return true;
        }
        if (k.vk == VK_RETURN && !k.mods && list()) { flyout::close(); return true; }
        return Field::key(k);
    }
    void focus(bool on, Focused how) override { if (!on) flyout::gone(*this); Field::focus(on, how); }
    void draw(Draw &d) override { box(d); entry.draw(d); spot(d, ARROW, arrow(), glyphs::DOWN); }
    void axAbout(uint32_t part, access::About &a) override {
        Field::axAbout(part, a);
        a.role = access::R_COMBO; a.expanded = open ? 2 : 1; a.popup = true;
    }
    bool axExpand(uint32_t, bool on) override { if (off) return false; if (on != (list() != nullptr)) act(ARROW, 0); return true; }
};

/// `tokens`: finished texts as chips, with room to type the next. Return, a comma or leaving the field finishes one.
struct Tokens final : Field {
    static constexpr float GAP = 4, LEAST = 60, CROSS = 20;
    struct Chip { Label label; Rect at; };
    std::vector<std::string> items;
    std::vector<Chip> chips;
    int lit = -1; // the chip the keys are on

    Tokens() { entry.changed = [this] { typed(); }; }
    static float line(uint32_t size) { return metrics(size).height; }
    /// Sets the chips one after the other, and what is typed behind them. How high all of it is.
    static float lay(std::vector<Chip> &chips, uint32_t size, float width, Rect &rest) {
        const float row = line(size), high = row - 2 * GAP;
        float x = GAP, y = GAP;
        for (Chip &c : chips) {
            const float w = std::min(std::ceil(c.label.size().w) + 8 + CROSS, std::max(width - 2 * GAP, 1.f));
            if (x > GAP && x + w > width - GAP) { x = GAP; y += high + GAP; }
            c.at = {x, y, w, high};
            x += w + GAP;
        }
        const float pad = chips.empty() ? metrics(size).pad - GAP : 4;
        if (!chips.empty() && x + pad + LEAST > width) { x = GAP; y += high + GAP; }
        rest = {x + pad, y, std::max(width - x - pad - 2 * GAP, 1.f), high};
        return y + high + GAP;
    }
    static std::vector<Chip> chipsOf(const std::vector<std::string> &items, uint32_t size) {
        std::vector<Chip> all;
        for (auto &t : items) all.push_back({Label(t, {.size = metrics(size).font - 1}), {}});
        return all;
    }
    static Size natural(Reader r, float room) {
        const FieldArgs f = readField(r);
        auto chips = chipsOf(strings(r), f.size);
        const float w = std::min(room, 240.f);
        Rect rest;
        return {w, lay(chips, f.size, w, rest)};
    }
    void args(Reader r) override {
        const FieldArgs f = readField(r);
        take(f);
        hint = f.hint;
        items = strings(r);
        chips = chipsOf(items, size);
        lit = std::min(lit, int(items.size()) - 1);
        place();
    }
    void setFrame(Rect r, bool animate) override { Field::setFrame(r, animate); place(); }
    void place() {
        lay(chips, size, drawn.w, entry.room);
        entry.hint = items.empty() ? hint : "";
        entry.room = turned(entry.room);
        redraw();
    }
    /// Parts from 1 on are the crosses of the chips.
    Rect cross(int i) const { const Rect c = chips[size_t(i)].at; return turned({c.x + c.w - CROSS, c.y, CROSS, c.h}); }
    int partAt(Point p) override {
        if (!all().contains(p)) return -1;
        for (int i = 0; i < int(chips.size()); i++) if (cross(i).contains(p)) return i + 1;
        return TEXT;
    }
    bool down(const Press &p) override {
        lit = -1;
        for (int i = 0; i < int(chips.size()) && over == TEXT; i++) if (turned(chips[size_t(i)].at).contains(p.at)) lit = i;
        redraw();
        return Field::down(p);
    }
    void tell(const std::vector<std::string> &now) {
        if (!live()) return;
        Bytes b;
        b.u32(uint32_t(now.size()));
        for (auto &t : now) b.str(t);
        emit(slot, ON_TOKENS, float(now.size()), b);
    }
    static std::string trimmed(std::string_view s) {
        const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
        return a == s.npos ? "" : std::string(s.substr(a, b - a + 1));
    }
    void remove(int i) {
        if (i < 0 || i >= int(items.size())) return;
        auto now = items;
        now.erase(now.begin() + i);
        lit = lit < 0 ? -1 : std::min(i, int(now.size()) - 1);
        tell(now);
    }
    /// What stands before a comma becomes chips; with `all`, the rest too.
    bool finish(bool all) {
        const std::string s = entry.said();
        auto now = items;
        size_t from = 0;
        for (size_t at; (at = s.find_first_of(",;", from)) != s.npos; from = at + 1) if (auto t = trimmed(std::string_view(s).substr(from, at - from)); !t.empty()) now.push_back(t);
        std::string rest = from ? s.substr(from) : s;
        if (all) { if (auto t = trimmed(rest); !t.empty()) now.push_back(t); rest.clear(); }
        if (rest != s) entry.put(rest);
        if (now.size() == items.size()) return false;
        tell(now);
        return true;
    }
    void typed() { lit = -1; if (!entry.composes()) finish(false); }
    using Field::act;
    void act(int part, uint32_t) override { if (part > 0) remove(part - 1); }
    bool key(const Key &k) override {
        if (off || !k.down) return false;
        const int n = int(items.size());
        const UINT back = rtl() ? VK_RIGHT : VK_LEFT, on = rtl() ? VK_LEFT : VK_RIGHT;
        if (k.vk == VK_RETURN && !k.mods) { if (trimmed(entry.said()).empty()) return false; finish(true); return true; }
        if (!k.mods && lit >= 0) {
            if (k.vk == VK_BACK || k.vk == VK_DELETE) { remove(lit); return true; }
            if (k.vk == back || k.vk == on || k.vk == VK_ESCAPE) {
                lit = k.vk == back ? std::max(lit - 1, 0) : k.vk == on && lit + 1 < n ? lit + 1 : -1;
                redraw();
                access::focusMoved(this);
                return true;
            }
        }
        // From the start of the text the keys go on into the chips.
        if (!k.mods && lit < 0 && n && entry.atStart() && (k.vk == VK_BACK || k.vk == back)) { lit = n - 1; redraw(); access::focusMoved(this); return true; }
        return Field::key(k);
    }
    void focus(bool on, Focused how) override {
        Field::focus(on, how);
        Window *w = window();
        if (on || (w && w->focused() == this)) return;
        lit = -1;
        finish(true);
    }
    void draw(Draw &d) override {
        box(d);
        const Palette &p = palette();
        for (int i = 0; i < int(chips.size()); i++) {
            const Rect c = turned(chips[size_t(i)].at);
            const Look l = look(i == lit ? ACCENT : STANDARD, off ? OFF : REST, i == lit && !p.plain ? argb(tint) : 0);
            plate(d, c, 4, l);
            chips[size_t(i)].label.draw(d, turned({chips[size_t(i)].at.x + 8, c.y, c.w - 8 - CROSS, c.h}), l.ink, START, rtl());
            const State s = how(i + 1);
            if (s == HOVER || s == PRESSED) fill(d, inset(cross(i), 2), 3, p.plain ? p.onAccent : p.subtle[s]);
            glyph(d, glyphs::CLOSE, cross(i), 9, off ? p.off : i == lit ? l.ink : p.plain && s != REST ? p.accent : p.second);
        }
        entry.draw(d);
    }
    void axAbout(uint32_t part, access::About &a) override {
        if (part) {
            if (part > items.size()) return;
            a.role = access::R_BUTTON; a.name = items[part - 1]; a.hint = words::own(words::Remove); a.selected = int(part) - 1 == lit; a.disabled = off; a.presses = true;
            return;
        }
        Field::axAbout(part, a);
        a.name = hint;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        std::vector<access::Piece> out;
        if (!part) for (size_t i = 0; i < items.size(); i++) out.push_back({uint32_t(i + 1)});
        return out;
    }
    Rect axPlace(uint32_t part) override { return part && part <= chips.size() ? turned(chips[part - 1].at) : Rect{}; }
    uint32_t axFocus() override { return uint32_t(lit + 1); }
    bool axPress(uint32_t part) override { if (off || !part) return false; remove(int(part) - 1); return true; }
private:
    std::string hint;
};

VEIN_LOAD {
    const auto size = [](Reader r, float w) { return Size{std::min(w, 200.f), metrics(r.u32()).height}; };
    onNative("combo", [] { return new Combo; }, size);
    onNative("search", [] { return new Search; }, size);
    onNative("tokens", [] { return new Tokens; }, Tokens::natural);
}
}
