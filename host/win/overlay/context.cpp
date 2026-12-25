// `View.menu`: the context menu Blood describes when it is asked for one.
#include "menu.h"
#include "../access/access.h"
#include <algorithm>

namespace vein::menu {

/// `View.menu_item`. They are made anew each time the menu is asked for.
class Choice final : public Node {
public:
    std::string title;
    bool off = false;
    Choice();
    ~Choice() override;
    void setText(const VeinText &t) override { title.assign(t.text, t.textLen); }
    void setValue(uint32_t, bool disabled) override { off = disabled; }
};
static std::vector<Choice *> choices;
Choice::Choice() { choices.push_back(this); }
Choice::~Choice() { choices.erase(std::remove(choices.begin(), choices.end(), this), choices.end()); }

static void openFor(Node &owner, bool byKey) {
    std::vector<Item> items;
    for (Choice *c : choices) {
        if (!c->live() || c->from.get() != &owner) continue;
        // One without a title is a line.
        if (c->title.empty()) { items.push_back(line()); continue; }
        Item i = item(c->title, {}, [r = Ref(c)] { if (Node *n = r.get()) event(EV_TAP, n->slot); });
        i.off = c->off;
        items.push_back(std::move(i));
    }
    Window *w = owner.window();
    if (items.empty() || !w) return;
    Where at{w, anchorAtPointer()};
    at.rtl = rightToLeft(&owner);
    at.byKey = byKey;
    if (byKey || access::asked()) {
        Node *f = w->focused();
        at.anchor = anchorOf(f && isIn(f, &owner) ? *f : owner);
    }
    open(std::move(items), std::move(at));
}

static Ref waiting; // a menu that opens when the right button is let go

VEIN_LOAD {
    onKind(K_MENU_ITEM, [](uint32_t, uint32_t) -> Node * { return new Choice; });
    hooks().menu = [](Node &n, bool byKey) {
        if (byKey || !(GetKeyState(VK_RBUTTON) & 0x8000)) openFor(n, byKey); else waiting = Ref(&n);
    };
    hooks().message = [](Window &, UINT msg, WPARAM, LPARAM, LRESULT &) {
        if (msg == WM_RBUTTONUP && waiting.id) post([r = std::exchange(waiting, {})] { if (Node *n = r.get()) openFor(*n, false); });
        else if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) waiting = {};
        return false;
    };
}
}
