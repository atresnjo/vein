// What fields with more to them than text have in common, and the search field, which toolbars have too.
#pragma once
#include "entry.h"
#include "flyout.h"
#include "../overlay/words.h"
#include <algorithm>

namespace vein::controls {

/// What `field_args` of native/combo.blood wrote.
struct FieldArgs { uint32_t size; bool off; VeinColor tint; std::string text, hint; };
inline FieldArgs readField(Reader &r) { FieldArgs f; f.size = std::min(r.u32(), 4u); f.off = r.flag(); f.tint = r.color(); f.text = std::string(r.str()); f.hint = std::string(r.str()); return f; }
inline constexpr float SPOT = 28; // the room of a button in a field

class Field : public Control, public text::Acts {
public:
    static constexpr int TEXT = 0;
    Field() : entry(*this) {}
    void take(const FieldArgs &f) {
        size = f.size; tint = f.tint;
        if (f.off && !off) flyout::gone(*this);
        off = f.off;
        entry.hint = f.hint;
        entry.style(metrics(size).font, !off);
        redraw();
    }
    int chosen() override { return -1; }
    Rect ringed() override { return {}; } // the line below shows the focus
    bool types() override { return !off; }
    uint32_t cursor(Point p) override { return !off && partAt(p) == TEXT ? 2 : 0; }
    bool down(const Press &p) override { if (over != TEXT) return false; entry.down(p); return true; }
    void moved(const Press &p) override { entry.moved(p); }
    void up(const Press &, bool) override { entry.up(); }
    bool press(const Press &p) override {
        if (p.phase == P_DOWN && p.button == 1 && !off) { entry.down(p); return asks = true; }
        if (asks && p.phase & (P_MOVE | P_UP | P_CANCEL)) {
            if (p.phase == P_MOVE) return true;
            asks = false;
            if (p.phase == P_UP) later([this, at = p.at] { text::actMenu(*this, *this, at, false); });
            return true;
        }
        return Control::press(p);
    }
    void focus(bool on, Focused how) override { inside_ = on; Control::focus(on, how); entry.focus(on, how); }
    bool key(const Key &k) override {
        if (off || !k.down) return false;
        if (k.vk == VK_APPS || (k.vk == VK_F10 && k.mods == M_SHIFT)) { later([this] { text::actMenu(*this, *this, entry.below(), true); }); return true; }
        return entry.key(k);
    }
    bool can(text::Act a) override { return !off && entry.can(a); }
    void act(text::Act a) override { entry.act(a); }
    void act(int, uint32_t) override {}
    bool insert(std::wstring_view s, const Point *at) override { return !off && entry.insert(s, at); }
    bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result) override { return !off && entry.message(msg, w, l, result); }
    access::Words *axWords() override { return entry.words(); }
    bool axPress(uint32_t) override { return false; }
    void axAbout(uint32_t, access::About &a) override { a.role = access::R_FIELD; a.name = entry.hint; a.disabled = off; }
protected:
    void box(Draw &d) {
        const State s = off ? OFF : inside_ ? PRESSED : over >= 0 ? HOVER : REST;
        fieldPlate(d, all(), s, inside_, accentOr(tint), fade(0, palette().field[s]));
    }
    /// A button in the field.
    void spot(Draw &d, int part, Rect r, wchar_t mark, float degrees = 0) {
        const Look l = look(SUBTLE, how(part));
        fill(d, inset(r, 3), 4, fade(part, l.fill));
        glyph(d, mark, r, 12, off ? palette().off : how(part) == REST && !palette().plain ? palette().second : l.ink, degrees);
    }
    Entry entry;
    uint32_t size = 2;
    VeinColor tint{};
    bool inside_ = false; // it has the focus
private:
    bool asks = false;    // the right button is held on it
};

/// `search`: with a cross to empty it, and its magnifier at the end.
struct Search : Field {
    static constexpr int CLEAR = 1, GO = 2;
    Search() { entry.changed = [this] { place(); tell(false); }; entry.scoped = 50; } // IS_SEARCH
    void args(Reader r) override {
        FieldArgs f = readField(r);
        if (f.hint.empty()) f.hint = words::own(words::Search);
        take(f);
        entry.give(f.text);
        place();
    }
    /// The text is another one, or the user is done with it.
    virtual void tell(bool submits) { if (submits) emit(slot, ON_SUBMIT); else entry.tell(ON_TEXT); }
    void setFrame(Rect r, bool animate) override { Field::setFrame(r, animate); place(); }
    bool clears() const { return !off && !entry.empty(); }
    void place() {
        const float pad = metrics(size).pad;
        entry.room = turned({pad, 0, std::max(drawn.w - pad - SPOT * (clears() ? 2 : 1) - 4, 1.f), drawn.h});
    }
    Rect at(int part) const { return turned({drawn.w - 2 - SPOT * (part == GO ? 1 : 2), 0, SPOT, drawn.h}); }
    int partAt(Point p) override { return !all().contains(p) ? -1 : at(GO).contains(p) ? GO : clears() && at(CLEAR).contains(p) ? CLEAR : TEXT; }
    using Field::act;
    void act(int part, uint32_t) override {
        if (part == GO) { tell(true); return; }
        if (part != CLEAR) return;
        entry.put("");
        place();
        tell(false);
    }
    bool key(const Key &k) override {
        if (off) return false;
        if (k.down && k.vk == VK_RETURN && !k.mods) { if (!k.repeat) tell(true); return true; }
        if (k.down && k.vk == VK_ESCAPE && !k.mods && clears()) { act(CLEAR, 0); return true; }
        return Field::key(k);
    }
    void draw(Draw &d) override {
        box(d);
        entry.draw(d);
        if (clears()) spot(d, CLEAR, at(CLEAR), glyphs::CLOSE);
        spot(d, GO, at(GO), glyphs::SEARCH, 0);
    }
    void axAbout(uint32_t part, access::About &a) override {
        if (part) { a.role = access::R_BUTTON; a.name = words::own(part == CLEAR ? words::Clear : words::Search); a.disabled = off; a.presses = true; return; }
        Field::axAbout(part, a);
        a.role = access::R_SEARCH;
    }
    std::vector<access::Piece> axPieces(uint32_t part) override {
        if (part) return {};
        if (clears()) return {{CLEAR}, {GO}};
        return {{GO}};
    }
    Rect axPlace(uint32_t part) override { return at(int(part)); }
    bool axPress(uint32_t part) override { if (off || !part) return false; act(int(part), 0); return true; }
};

}
