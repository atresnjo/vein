// Buttons: `button`, `button_menu`, `pulldown`, `popup`, `share` and K_BUTTON.
#include "button.h"
#include "../overlay/words.h"
#include "../system/dialogs.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace vein::controls {

Said readButton(Reader &r) {
    Said s;
    s.look = r.u32(); s.size = r.u32(); s.flags = r.u32(); s.tint = r.color(); s.title = std::string(r.str());
    return s;
}
static bool roundOne(uint32_t look) { return look == HELP || look == CIRCLE; }
/// A mark in place of words: such a button is as wide as it is high.
static bool marked(uint32_t look) { return look == HELP || look == TRIANGLE; }

Type Button::font() const { return {.size = metrics(said.size).font}; }
void Button::set(Said s) {
    said = std::move(s);
    off = said.flags & (B_DISABLED | B_LOADING);
    caption.set(marked(said.look) ? "" : said.title, font(), metrics(said.size).icon);
    tip = bare() ? titleOf(said.title).name() : "";
    if (said.look == HELP && tip.empty()) tip = words::own(words::Help);
    answersReturn(*this, said.flags & B_MAIN);
    answersEscape(*this, said.flags & B_CANCEL);
    redraw();
}
Look Button::face(State s) const {
    const Argb tint = palette().plain ? 0 : argb(said.tint);
    const bool danger = said.flags & B_DESTRUCTIVE;
    // One that works on something is off, but does not look it.
    if (said.flags & B_LOADING && !(said.flags & B_DISABLED)) s = REST;
    if (said.flags & B_ON && !marked(said.look)) return controls::look(ACCENT, s, tint, danger);
    switch (said.look) {
        case PROMINENT: return controls::look(ACCENT, s, tint, danger);
        case SOFT: return controls::look(TINTED, s, tint, danger);
        case GLASS: return controls::look(tint ? TINTED : STANDARD, s, tint, danger);
        case PLAIN: return danger ? controls::look(SUBTLE, s, 0, true) : controls::look(LINK, s, tint);
        case TOOLBAR: return controls::look(SUBTLE, s, tint, danger);
    }
    return said.flags & B_MAIN ? controls::look(ACCENT, s, 0, danger) : controls::look(STANDARD, s, 0, danger);
}
Rect Button::body() const {
    if (!roundOne(said.look) || !(bare() || marked(said.look))) return all();
    const float a = std::min(drawn.w, drawn.h);
    return {(drawn.w - a) / 2, (drawn.h - a) / 2, a, a};
}
float Button::round() { return palette().plain && !roundOne(said.look) ? 4 : roundOne(said.look) ? body().h / 2 : said.size == 0 ? 3 : 4; }
int Button::partAt(Point p) { return body().contains(p) ? 0 : -1; }
void Button::draw(Draw &d) {
    const Look l = face(how());
    const Metrics m = metrics(said.size);
    plate(d, body(), round(), l, fade(0, l.fill));
    if (marked(said.look)) { glyph(d, said.look == HELP ? glyphs::HELP : said.flags & B_ON ? glyphs::UP : glyphs::DOWN, all(), m.icon * (said.look == HELP ? 1 : 0.75f), l.ink); return; }
    const float pad = bare() ? 0 : m.pad;
    Rect in = turned({pad, 0, drawn.w - 2 * pad - tail(), drawn.h});
    caption.draw(d, in, l.ink, MIDDLE, rtl(), said.flags & B_LOADING ? now() : -1);
}
Size Button::natural(const Said &s, float room, float more) {
    const Metrics m = metrics(s.size);
    if (marked(s.look)) return {m.height, m.height};
    Caption c;
    c.set(s.title, {.size = m.font}, m.icon);
    if (c.title().text.empty()) return {m.height + more, m.height};
    const bool busy = s.flags & B_LOADING && c.title().symbol.empty();
    return {std::min(std::ceil(c.size().w + 2 * m.pad + more + (busy ? m.icon * textScale() + c.gap : 0)), std::max(room, m.height)), m.height};
}
void Button::act(int, uint32_t) { emit(slot, ON_PRESS, said.flags & B_ON ? 0 : 1); }
void Button::axAbout(uint32_t, access::About &a) {
    a.role = access::R_BUTTON;
    a.name = titleOf(said.title).name();
    if (a.name.empty()) a.name = tip;
    if (said.flags & B_TOGGLE) a.checked = said.flags & B_ON ? 2 : 1;
    a.busy = said.flags & B_LOADING;
    a.disabled = off;
    a.presses = true;
}

struct Plain final : Button { void args(Reader r) override { set(readButton(r)); } };

/// K_BUTTON: the same with its words from the node itself.
struct Old final : Button {
    Type own;
    void put() {
        // A bare symbol is a toolbar's, as on the Mac.
        const Title t = titleOf(said.title);
        said.look = !t.symbol.empty() && t.text.empty() ? TOOLBAR : paint.flags & F_PRIMARY ? PROMINENT : PUSH;
        said.flags = (off ? B_DISABLED : 0) | (paint.flags & F_PRIMARY ? B_MAIN : 0);
        set(said);
        if (!bare()) caption.set(said.title, own, metrics(2).icon);
    }
    void setText(const VeinText &t) override {
        said.title.assign(t.text, t.textLen);
        own = {.size = t.size > 0 ? t.size : 14, .weight = t.weight ? t.weight : 400};
        put();
    }
    void setValue(uint32_t, bool disabled) override { off = disabled; put(); }
    void setPaint(const VeinPaint &p) override { Button::setPaint(p); put(); }
    void act(int, uint32_t mods) override { event(EV_TAP, slot, float(mods)); }
};

// ---- Menus

static menu::Item entry(std::string_view title, uint32_t flags, bool one) {
    const Title t = titleOf(title);
    menu::Item i;
    i.title = t.name();
    i.symbol = t.symbol;
    i.mark = flags & 1 ? one ? menu::DOT : menu::CHECK : flags & 2 ? menu::DASH : menu::UNMARKED;
    i.off = flags & 4;
    i.danger = flags & 8;
    return i;
}
static std::vector<menu::Item> level(Reader &r, const std::function<void(uint32_t)> &chose, std::optional<uint32_t> on, bool one, int depth) {
    std::vector<menu::Item> out;
    while (r.at && r.at < r.end) {
        const uint32_t kind = r.u32(), id = r.u32(), flags = r.u32();
        const std::string_view title = r.str();
        const std::string more(r.str());
        if (kind == 3) break;
        if (kind == 4) { out.push_back(menu::line()); continue; }
        if (kind == 5) {
            out.push_back(menu::line());
            if (!title.empty()) { menu::Item h; h.kind = menu::HEADER; h.title = titleOf(title).name(); out.push_back(std::move(h)); }
            for (auto &i : level(r, chose, on, flags & 16, depth)) out.push_back(std::move(i));
            out.push_back(menu::line());
            continue;
        }
        menu::Item i = entry(title, flags, one);
        if (on && kind == 1 && id == *on) i.mark = menu::CHECK;
        if (!more.empty()) i.title += " \u2013 " + more;
        if (kind == 2) { i.opens = true; i.items = level(r, chose, on, flags & 16, depth + 1); menu::tidy(i.items); }
        else i.run = [chose, id] { chose(id); };
        out.push_back(std::move(i));
    }
    return out;
}
std::vector<menu::Item> entries(Reader r, std::function<void(uint32_t)> chose, std::optional<uint32_t> on) {
    auto out = level(r, chose, on, false, 0);
    menu::tidy(out);
    return out;
}
std::vector<Choice> choices(Reader r) {
    std::vector<Choice> out;
    while (r.at && r.at < r.end) {
        const uint32_t kind = r.u32(), id = r.u32(), flags = r.u32();
        const std::string title(r.str());
        r.str();
        if (kind == 1) out.push_back({id, title, (flags & 4) != 0});
    }
    return out;
}
void openMenu(Control &c, std::vector<menu::Item> items, uint32_t side, int on, Rect place) {
    Window *w = c.window();
    if (!w || items.empty()) return;
    menu::Where at;
    at.over = w;
    at.anchor = place.w > 0 ? screenOf(c, place) : menu::anchorOf(c);
    at.side = side;
    at.on = on;
    at.rtl = c.rtl();
    at.byKey = c.viaKey || access::asked();
    at.width = place.w > 0 ? 0 : c.drawn.w;
    c.opened(true);
    at.closed = [r = Ref(&c)] { if (Node *n = r.get()) static_cast<Control *>(n)->opened(false); };
    menu::open(std::move(items), std::move(at));
}

/// Its bytes are kept until the menu opens, when they are read.
struct Blob {
    std::string bytes;
    void read(Reader &r) { bytes = std::string(r.data()); }
    operator Reader() const { return {(const uint8_t *)bytes.data(), (const uint8_t *)bytes.data() + bytes.size()}; }
};
static std::function<void(uint32_t)> telling(Node &of) { return [of = Ref(&of)](uint32_t id) { if (Node *n = of.get()) emit(n->slot, ON_CHOOSE, float(id)); }; }

static const float ARROW = 32; // the end of a button that opens its menu
/// `button_menu`: its own action, and more behind the arrow at its end.
struct Split final : Button {
    Blob menu;
    void args(Reader r) override { set(readButton(r)); menu.read(r); }
    float tail() override { return ARROW; }
    int partAt(Point p) override { return !all().contains(p) ? -1 : turned({0, 0, drawn.w - ARROW, drawn.h}).contains(p) ? 0 : 1; }
    void act(int part, uint32_t mods) override {
        if (part == 0) { emit(slot, ON_PRESS, 1); return; }
        openMenu(*this, entries(menu, telling(*this)));
    }
    bool key(const Key &k) override {
        if (k.down && !off && ((k.vk == VK_DOWN && k.mods == M_ALT) || (k.vk == VK_F4 && !k.mods))) { viaKey = true; act(1, 0); viaKey = false; return true; }
        return Button::key(k);
    }
    void draw(Draw &d) override {
        const Look rest = face(off ? OFF : REST), a = face(how(0)), b = face(how(1));
        const float cut = drawn.w - ARROW, r = round();
        // Two halves of one plate; its edge goes over them, as they cover it in a contrast theme.
        for (int i = 0; i < 2; i++) {
            const Rect half = turned(i ? Rect{cut, 0, ARROW, drawn.h} : Rect{0, 0, cut, drawn.h});
            d.dc->PushAxisAlignedClip(half.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
            fill(d, all(), r, fade(i, i ? b.fill : a.fill));
            d.dc->PopAxisAlignedClip();
        }
        plate(d, all(), r, rest, 0);
        const Rect rule = turned({cut, 0, 1, drawn.h});
        fill(d, rule, 0, rest.edge >> 24 ? rest.edge : palette().rule);
        const Metrics m = metrics(said.size);
        caption.draw(d, turned({m.pad, 0, cut - 2 * m.pad, drawn.h}), a.ink, MIDDLE, rtl(), said.flags & B_LOADING ? now() : -1);
        glyph(d, glyphs::DOWN, turned({cut, 0, ARROW, drawn.h}), m.icon * 0.7f, b.ink);
    }
    void axAbout(uint32_t part, access::About &a) override {
        if (part) { a.role = access::R_BUTTON; a.name = words::own(words::More); a.popup = true; a.expanded = open ? 2 : 1; a.disabled = off; a.presses = true; return; }
        Button::axAbout(0, a);
        a.role = access::R_SPLIT_BUTTON;
        a.popup = true;
        a.expanded = open ? 2 : 1;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override { return part ? std::vector<access::Piece>() : std::vector<access::Piece>{{1}}; }
    Rect axPlace(uint32_t) override { return turned({drawn.w - ARROW, 0, ARROW, drawn.h}); }
    bool axPress(uint32_t part) override { return part ? axExpand(0, true) : Button::axPress(0); }
    bool axExpand(uint32_t, bool on) override {
        if (off) return false;
        if (on) { viaKey = true; act(1, 0); viaKey = false; } else menu::close();
        return true;
    }
};
/// `pulldown`: a button that is all menu.
struct Pulldown final : Button {
    Blob menu;
    static float room(const Said &s) { return metrics(s.size).icon * 0.7f * textScale() + 8; }
    void args(Reader r) override { set(readButton(r)); menu.read(r); }
    float tail() override { return room(said); }
    void act(int, uint32_t) override { openMenu(*this, entries(menu, telling(*this))); }
    bool key(const Key &k) override {
        if (k.down && !off && ((k.vk == VK_DOWN && !(k.mods & ~uint32_t(M_ALT))) || (k.vk == VK_F4 && !k.mods))) { viaKey = true; act(0, 0); viaKey = false; return true; }
        return Button::key(k);
    }
    void draw(Draw &d) override {
        Button::draw(d);
        const Metrics m = metrics(said.size);
        const float w = m.icon * 0.7f, pad = bare() ? (drawn.w - tail() - m.icon) / 3 : m.pad;
        glyph(d, glyphs::DOWN, turned({drawn.w - pad - w, 0, w, drawn.h}), w, faint(face(how()).ink, 0.8f));
    }
    void axAbout(uint32_t part, access::About &a) override { Button::axAbout(part, a); a.popup = true; a.expanded = open ? 2 : 1; }
    bool axExpand(uint32_t, bool on) override { if (on) return axPress(0); menu::close(); return true; }
};
/// `share`: the system's share sheet with a text, a link or both.
struct Share final : Button {
    sys::Sharing what;
    static Said said_(Reader &r) { Said s = readButton(r); if (s.title.empty()) s.title = std::string("square.and.arrow.up#") + words::own(words::Share) + "|"; return s; }
    void args(Reader r) override { set(said_(r)); what.text = std::string(r.str()); what.link = std::string(r.str()); }
    bool empty() const { return caption.empty(); }
    void act(int, uint32_t) override {
        Window *w = hostOf(window());
        sys::share(w ? w->hwnd() : nullptr, what, [](int32_t, const std::string &) {});
    }
};

// ---- One of several

void Chooser::show() {
    const Metrics m = metrics(size);
    caption.set(at >= 0 && at < int(all.size()) ? all[at].title : "", {.size = m.font}, m.icon);
    redraw();
}
Size chooserSize(const std::vector<Choice> &all, uint32_t size, float room) {
    const Metrics m = metrics(size);
    float wide = 0;
    Caption c;
    for (const Choice &e : all) { c.set(e.title, {.size = m.font}, m.icon); wide = std::max(wide, c.size().w); }
    return {std::min(std::max(std::ceil(wide + m.pad + ARROW + 6), 64.f), room), m.height};
}
void Chooser::draw(Draw &d) {
    const Look l = look(STANDARD, how());
    const Metrics m = metrics(size);
    plate(d, Control::all(), 4, l, fade(0, l.fill));
    caption.draw(d, turned({m.pad, 0, drawn.w - m.pad - ARROW, drawn.h}), l.ink, START, rtl());
    glyph(d, glyphs::DOWN, turned({drawn.w - ARROW, 0, ARROW, drawn.h}), 12, off ? palette().off : palette().second);
}
bool Chooser::step(int by) {
    for (int i = at + by; i >= 0 && i < int(all.size()); i += by) if (!all[i].off) { choose(i); return true; }
    return false;
}
bool Chooser::key(const Key &k) {
    if (off) return false;
    if (k.down && ((k.vk == VK_F4 && !k.mods) || ((k.vk == VK_DOWN || k.vk == VK_UP) && k.mods == M_ALT))) { viaKey = true; drop(); viaKey = false; return true; }
    if (k.down && !k.mods) switch (k.vk) {
        case VK_UP: case VK_LEFT: case VK_DOWN: case VK_RIGHT: {
            const bool back = k.vk == VK_UP || k.vk == (rtl() ? VK_RIGHT : VK_LEFT);
            step(back ? -1 : 1);
            return true;
        }
        case VK_HOME: case VK_END: {
            const int by = k.vk == VK_HOME ? 1 : -1;
            for (int i = by > 0 ? 0 : int(all.size()) - 1; i >= 0 && i < int(all.size()); i += by) if (!all[i].off) { if (i != at) choose(i); break; }
            return true;
        }
    }
    return Control::key(k);
}
bool Chooser::message(UINT msg, WPARAM w, LPARAM, LRESULT &) {
    if (msg != WM_CHAR || off || w <= ' ' || w == 0x7F) return false;
    const double t = now();
    if (t - when > 1000) typed.clear();
    when = t;
    // The same letter again goes on to the next with it.
    const bool again = typed.size() == 1 && typed[0] == wchar_t(w);
    if (!again) typed.push_back(wchar_t(w));
    const int n = int(all.size()), from = typed.size() == 1 ? at + 1 : std::max(at, 0);
    for (int i = 0; i < n; i++) {
        const int j = (from + i) % n;
        const std::wstring title = wide(titleOf(all[j].title).name());
        if (all[j].off || title.size() < typed.size()) continue;
        if (CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, title.c_str(), int(typed.size()), typed.c_str(), int(typed.size()), nullptr, nullptr, 0) != CSTR_EQUAL) continue;
        if (j != at) choose(j);
        break;
    }
    return true;
}
void Chooser::axAbout(uint32_t, access::About &a) {
    a.role = access::R_COMBO;
    a.value = caption.title().name();
    a.expanded = open ? 2 : 1;
    a.disabled = off;
    a.popup = a.presses = true;
}

/// `popup`: a menu of which one entry is shown.
struct Popup final : Chooser {
    Blob menu;
    uint32_t chosen = 0;
    void args(Reader r) override {
        chosen = r.u32();
        const Said s = readButton(r);
        menu.read(r);
        size = s.size;
        off = s.flags & (B_DISABLED | B_LOADING);
        all = choices(menu);
        at = -1;
        for (int i = 0; i < int(all.size()); i++) if (all[i].id == chosen) at = i;
        show();
    }
    void choose(int which) override { emit(slot, ON_CHOOSE, float(all[which].id)); }
    void drop() override {
        auto items = entries(menu, telling(*this), at >= 0 ? std::optional(chosen) : std::nullopt);
        int on = -1;
        for (size_t i = 0; i < items.size() && at >= 0; i++) if (items[i].kind == menu::ITEM && items[i].mark == menu::CHECK) { on = int(i); break; }
        openMenu(*this, std::move(items), on >= 0 ? menu::ON : menu::BELOW, std::max(on, 0));
    }
};

VEIN_LOAD {
    onNative("button", [] { return new Plain; }, [](Reader r, float w) { return Button::natural(readButton(r), w); });
    onNative("button_menu", [] { return new Split; }, [](Reader r, float w) { return Button::natural(readButton(r), w, ARROW); });
    onNative("pulldown", [] { return new Pulldown; }, [](Reader r, float w) { const Said s = readButton(r); return Button::natural(s, w, Pulldown::room(s)); });
    onNative("popup", [] { return new Popup; }, [](Reader r, float w) {
        r.u32();
        const Said s = readButton(r);
        const std::string_view m = r.data();
        return chooserSize(choices({(const uint8_t *)m.data(), (const uint8_t *)m.data() + m.size()}), s.size, w);
    });
    onNative("share", [] { return new Share; }, [](Reader r, float w) { return Button::natural(Share::said_(r), w); });
    onKind(K_BUTTON, [](uint32_t, uint32_t) -> Node * { return new Old; });
}
}
