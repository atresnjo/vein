// A line that is typed in, inside of a control: what a combo box, a search field, a field of tokens and the color picker have.
// The control gives it its room and hands on what it hears; the look around it is the control's (`fieldPlate`).
#pragma once
#include "control.h"
#include "../text/edit.h"
#include "../text/field.h"
#include "../text/input.h"
#include "../text/layout.h"

namespace vein::controls {

class Entry final : text::Editor, text::Typed {
public:
    explicit Entry(Control &of);
    ~Entry() override;

    std::string hint;                       // shows while it is empty
    Rect room;                              // where the text is, in the control's points
    int scoped = 0;                         // an `InputScope`
    uint32_t sends = 0;                     // the slot the app hears it from, when that is not the control's
    /// The user changed the text. It comes last, for it may be the end of the control.
    std::function<void()> changed;
    /// The app's value: what is typed goes back to it when the app, having heard of it, stays with the old one.
    void give(std::string_view s);
    /// Another text, without the app.
    void put(std::string_view s, bool all = false);
    std::string said() const { return narrow(value()); }
    bool empty() const { return value().empty(); }
    bool atStart() const { return !selects() && caret() == 0; }
    void style(float size, bool enabled);
    void selectAll();

    void draw(Draw &d);
    void focus(bool on, Focused how);
    bool key(const Key &k);
    bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result);
    void down(const Press &p);
    void moved(const Press &p) { drag(local(p.at)); }
    void up() { pulls = false; }
    // For `text::Acts` of the control, which has the app's Edit menu work on it, and its own menu.
    bool can(text::Act a) const;
    void act(text::Act a);
    bool insert(std::wstring_view s, const Point *at);
    /// Where the menu opens that a key asks for.
    Point below();
    bool composes() const { return composing; }
    /// Sends the text to the app with this and goes back to the app's value where it stays with that.
    void tell(uint32_t code);

    /// For `axWords` of the control.
    access::Words *words() { return &reads; }
private:
    uint32_t placeAt(Point p, bool &upper) override { return page().hit(p, &upper); }
    Rect caretAt(uint32_t at, bool upper) override { return page().caret(at, upper); }
    Line lineAt(uint32_t, bool) override { return {0, uint32_t(value().size())}; }
    bool runsBack(uint32_t) override { return text::runsBack(value()); }
    void edited() override;
    void moved() override;

    Shown shown() override { return {value(), 0, from(), to(), caret() < anchor()}; }
    void type(const text::Composed &c) override;
    Rect boxOf(uint32_t from, uint32_t to) override;
    Rect box() override;
    uint32_t placeOf(Point inWindow) override;
    Window *shownIn() override { return of.window(); }
    Takes takes() override { return readOnly ? Takes::Nothing : Takes::All; }
    int scope() override { return scoped; }

    struct Reads final : access::Words {
        Entry &e;
        explicit Reads(Entry &e) : e(e) {}
        uint32_t length() override { return uint32_t(e.value().size()); }
        std::wstring slice(access::Range r) override { return e.value().substr(std::min(r.at, length()), r.length); }
        std::vector<Rect> rects(access::Range r) override;
        uint32_t at(Point p) override { return e.page().hit(e.local(p)); }
        access::Range line(uint32_t) override { return {0, length()}; }
        bool edits() override { return !e.readOnly; }
        bool selects() override { return true; }
        access::Range selection() override { return {e.from(), e.to() - e.from()}; }
        uint32_t caret() override { return e.caret(); }
        bool select(access::Range r) override;
        bool write(access::Range r, std::wstring_view s) override;
    } reads;
    text::Page &page();
    Point origin();
    Point local(Point p) { const Point o = origin(); return {p.x - o.x, p.y - o.y}; }
    void follow();
    void wake();
    void settle();
    Control &of;
    text::Typing typing;
    text::Page laid, hinted;
    std::wstring given;
    std::string hintSet;
    float size = 14, scale = 0, scroll = 0, hintWidth = 0;
    bool fresh = false, active = false, lit = true, composing = false, controlled = false, waiting = false, pulls = false;
    uint32_t markFrom = 0, markTo = 0;
    std::vector<text::Clause> clauses;
    wchar_t high = 0;
    Timer blinks = 0;
};
/// The box of a field: a thin edge and a stronger line below, which takes the accent with the focus.
void fieldPlate(Draw &d, Rect r, State s, bool focused, Argb accent, Argb filled);

}
