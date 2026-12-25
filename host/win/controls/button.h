// The button, for the controls that are one with more to it, for toolbars and for navigation; and the menus of controls.
#pragma once
#include "control.h"
#include "../overlay/menu.h"

namespace vein::controls {

/// As native/button.blood writes them.
enum { B_DESTRUCTIVE = 1, B_LOADING = 2, B_DISABLED = 4, B_MAIN = 8, B_CANCEL = 16, B_TOGGLE = 32, B_ON = 64 };
enum { PUSH, BORDERED, PROMINENT, SOFT, PLAIN, GLASS, HELP, TRIANGLE, CIRCLE, TOOLBAR };
struct Said {
    uint32_t look = PUSH, size = 2, flags = 0;
    VeinColor tint{};
    std::string title;
};
Said readButton(Reader &r);

class Button : public Control {
public:
    void set(Said s);
    void draw(Draw &d) override;
    int partAt(Point p) override;
    void act(int part, uint32_t mods) override;
    float round() override;
    Rect ringed() override { return body(); }
    bool moves(double) override { return said.flags & B_LOADING; }
    void axAbout(uint32_t part, access::About &a) override;
    /// Its natural size for what it says.
    static Size natural(const Said &s, float room, float more = 0);
protected:
    Said said;
    Caption caption;
    Type font() const;
    bool bare() const { return caption.title().text.empty(); }
    Look face(State s) const;
    /// What of its frame it draws in: a round one stays round.
    Rect body() const;
    /// Room at its end that it leaves to what is drawn there.
    virtual float tail() { return 0; }
};

// ---- Menus

/// The entries `Menu` of native/native.blood wrote; `chose` hears the id of the one the user takes. `on`, the entry that shows
/// as chosen, has the check mark.
std::vector<menu::Item> entries(Reader r, std::function<void(uint32_t id)> chose, std::optional<uint32_t> on = {});
/// All entries that can be chosen: id, title as it is written, whether it is off.
struct Choice { uint32_t id; std::string title; bool off; };
std::vector<Choice> choices(Reader r);
/// Opens them at a control, which looks pressed until they are gone. `place` is a part of it, all of it when empty.
/// `ON` puts the item `on` over it.
void openMenu(Control &c, std::vector<menu::Item> items, uint32_t side = menu::BELOW, int on = 0, Rect place = {});

/// A button that shows what is chosen, with an arrow at its end: Up and Down choose another, a click opens the list.
class Chooser : public Control {
public:
    void draw(Draw &d) override;
    void act(int part, uint32_t mods) override { drop(); }
    bool key(const Key &k) override;
    bool message(UINT msg, WPARAM w, LPARAM l, LRESULT &result) override;
    void axAbout(uint32_t part, access::About &a) override;
    bool axExpand(uint32_t, bool on) override { if (on) return axPress(0); menu::close(); return true; }
    bool axStep(uint32_t, int by) override { return step(by); }
protected:
    std::vector<Choice> all;
    int at = -1;             // the one that is chosen
    uint32_t size = 2;
    Caption caption;
    void show();             // after `all`, `at` or `size` changed
    /// Tells the app which one the user took. It is the last thing that is done.
    virtual void choose(int which) = 0;
    virtual void drop() = 0;
private:
    bool step(int by);
    std::wstring typed;      // letters in a row look for a title
    double when = 0;
};
Size chooserSize(const std::vector<Choice> &all, uint32_t size, float room);

}
