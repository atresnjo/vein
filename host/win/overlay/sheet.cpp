// `View.sheet`: a dialog in the middle of its window, over a cover, as Windows 11 has them. One that is larger than the window
// is a panel.
#include "overlay.h"
#include "../access/access.h"
#include <algorithm>

namespace vein::over {

class Sheet final : public Floating, public access::Speaks {
public:
    Sheet() {
        modal = dismiss = true;
        smoke = {0x4D000000, 0x4D000000};
        VeinPaint plain{};
        plain.opacity = 1;
        setPaint(plain);
    }
    /// What the app leaves out is Windows' own look.
    void setPaint(const VeinPaint &given) override {
        VeinPaint p = given;
        if (!p.bg.light && !p.bg.dark) p.bg = {5, 5};
        if (p.radius <= 0) p.radius = 8;
        if (p.borderWidth <= 0) { p.borderWidth = 1; p.border = {0x66757575, 0x66757575}; }
        p.flags |= F_SHADOW;
        Floating::setPaint(p);
    }
    void set(Reader r) {
        // Sizes it rests at, the one it is at, and what a finger may do with it are for a phone.
        for (uint32_t n = r.u32(); n > 0 && r.at && r.at + 8 <= r.end; n--) { r.u32(); r.f32(); }
        r.u32(); r.u32(); r.f32();
        block = r.u32() & 2;
    }
    void ask(Why why) override {
        // A press beside a dialog does nothing.
        if (why != ESCAPE) return;
        if (block) emit(slot, 2502, 2); else event(EV_CLOSE, slot);
    }
    void place() override {
        Window *host = home();
        if (closing || !host || !host->open()) return;
        const float dots = host->scale(), title = host->titleBar(), edge = 8;
        Rect whole{0, 0, host->size().w, host->size().h}, room{0, title, whole.w, whole.h - title};
        const bool comes = !box;
        if (comes) open(anchor()->window()->panel() || (!scripted() && (size.w + 2 * edge > room.w || size.h + 2 * edge > room.h)));
        if (panel) {
            const POINT p = host->screen({0, 0});
            whole.x = p.x / dots; whole.y = p.y / dots;
            MONITORINFO m{sizeof m};
            if (GetMonitorInfoW(MonitorFromWindow(host->hwnd(), MONITOR_DEFAULTTONEAREST), &m) && !scripted())
                room = {m.rcWork.left / dots, m.rcWork.top / dots, (m.rcWork.right - m.rcWork.left) / dots, (m.rcWork.bottom - m.rcWork.top) / dots};
            else room = {whole.x, whole.y + title, whole.w, whole.h - title};
        }
        auto middle = [&](float at, float length, float own, float lo, float hi) { return std::round(std::max(std::min(at + (length - own) / 2, hi - own), lo) * dots) / dots; };
        if (comes && (scripted() || reduceMotion())) share.set(1);
        else if (comes) {
            share.go(1, motion::comes(0.25));
            pose(now());
            run();
        }
        put({middle(whole.x, whole.w, size.w, room.x, room.x + room.w), middle(whole.y, whole.h, size.h, room.y, room.y + room.h), size.w, size.h});
    }
    void gone() override {
        if (ticket) stopFrames(std::exchange(ticket, 0));
        Floating::gone();
    }
    void axAbout(uint32_t part, access::About &a) override { if (!part) a.role = access::R_DIALOG; }
protected:
    bool fades() override {
        if (reduceMotion()) return false;
        share.go(0, motion::goes(0.167));
        run();
        return true;
    }
private:
    bool block = false;            // the app is asked before Escape closes it
    motion::Number share{0};       // how much of it is there
    Ticket ticket = 0;

    /// It comes from a little larger, and goes back to that.
    void pose(double ms) {
        if (!box) return;
        const float s = float(share.at(ms));
        box->pose.sx = box->pose.sy = 1.05f - 0.05f * s;
        box->posed = s != 1;
        box->fade = std::clamp(s * (share.goal() > 0 ? 3.f : 1.f), 0.f, 1.f);
        box->redraw();
    }
    void run() {
        if (ticket) stopFrames(ticket);
        ticket = frames([this](double ms) {
            pose(ms);
            if (share.moves(ms)) return true;
            ticket = 0;
            if (leaving) release(*this);
            return false;
        });
    }
};

VEIN_LOAD {
    onKind(K_SHEET, [](uint32_t, uint32_t) -> Node * { return new Sheet; });
    onFacet(150, [](uint32_t, Node *n, Reader r) { if (auto *s = dynamic_cast<Sheet *>(n)) s->set(r); });
}
}
