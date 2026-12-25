// What assistive technology learns of the editor: its words with how they look, and as parts of it its links, the boxes of its
// tasks, the atoms that are words and the grip of a block. The views in the text are nodes, and stand where their atoms do.
#include "editor.h"
#include <algorithm>

namespace vein::rich {

// ---- The words

std::vector<Rect> RichEditor::Reads::rects(access::Range r) {
    std::vector<Rect> all;
    const Point o = n.origin();
    for (const Rect &q : n.story.rects(r.at, r.end(), -o.y, n.frame.h - o.y)) {
        const float x = std::max(q.x + o.x, 0.f), y = std::max(q.y + o.y, 0.f), x2 = std::min(q.x + o.x + q.w, n.frame.w), y2 = std::min(q.y + o.y + q.h, n.frame.h);
        if (x2 > x && y2 > y) all.push_back({x, y, x2 - x, y2 - y});
    }
    return all;
}
access::Range RichEditor::Reads::type(uint32_t at, access::Type &t) {
    const Para &p = n.story.para(at);
    const Run *r = &p.dress->base;
    uint32_t from = p.from, to = p.to();
    if (at < to) for (const Piece &one : p.pieces) {
        if (at < from + one.length) { r = one.run.get(); to = from + one.length; break; }
        from += one.length;
    } else { from = to; if (to < n.story.length()) to++; } // the break at its end
    t.family = text::family(r->family, r->flags & MONO, r->points()).first;
    t.size = r->points();
    t.weight = r->weight;
    t.italic = r->flags & ITALIC; t.underlined = r->flags & (UNDER | LINK); t.struck = r->flags & STRUCK;
    t.fg = r->ink(); t.bg = r->bg;
    t.heading = p.is(L_HEADING) ? p.dress->level : 0;
    t.bullet = !p.dress->mark.empty() || p.is(L_TASK);
    t.link = r->link;
    n.misspelled(n.story.paraOf(at), [&](uint32_t a, uint32_t b) {
        if (at >= a && at < b) { t.misspelled = true; from = std::max(from, a); to = std::min(to, b); }
        else if (a > at) to = std::min(to, a);
        else if (b <= at) from = std::max(from, b);
    });
    return {from, to - from};
}
access::Range RichEditor::Reads::seen() {
    const Point o = n.origin();
    const uint32_t a = n.story.hit({-o.x, -o.y}), b = n.story.hit({n.frame.w - o.x, n.frame.h - o.y - 1});
    return {a, b - std::min(a, b)};
}
void RichEditor::Reads::show(access::Range r) { n.showPlace(r.end(), false, true); n.showPlace(r.at, false, true); }
bool RichEditor::Reads::select(access::Range r) {
    Quiet q(n);
    n.typing.finish();
    n.ed.select(r.at, r.end());
    n.stirred();
    n.movedNow();
    return true;
}
bool RichEditor::Reads::write(access::Range r, std::wstring_view s) {
    if (n.ed.readOnly) return false;
    Quiet q(n);
    n.typing.finish();
    n.put(r.at, r.end(), s);
    return true;
}
access::Range RichEditor::Reads::pieceAt(const access::Piece &p) {
    if (!p.node) { const Part *one = n.part(p.part); return one && one->kind != P_GRIP_ ? access::Range{one->from, one->to - one->from} : access::Range{}; }
    if (p.node->parent != &n.content) return {};
    // A view stands for one letter.
    const Rect f = p.node->frame;
    for (const Part &one : n.parts()) if (one.kind == P_VIEW) {
        const Rect r = n.story.box(one.from, one.to);
        const float x = n.look.l + r.x, y = n.look.t + r.y;
        if (std::abs(x - f.x) < 1.5f && f.y > y - 1.5f && f.y < y + r.h) return {one.from, 1};
    }
    return {};
}

// ---- The parts

/// The number of a part stays with what it is for, however the text around it changes.
const std::vector<RichEditor::Part> &RichEditor::parts() {
    if (!std::exchange(piecesOld, false)) return pieces;
    pieces.clear();
    std::map<std::string, uint32_t> times;
    auto add = [&](PartKind kind, uint32_t from, uint32_t to, std::string name) {
        name += "#" + std::to_string(times[name]++);
        const uint32_t next = uint32_t(numbers.size()) + 2; // 1 is the grip
        pieces.push_back({kind, from, to, kind == P_VIEW ? 0 : numbers.emplace(std::move(name), next).first->second});
    };
    for (const Para &p : story.paras()) {
        if (p.is(L_TASK)) add(P_TASK, p.from, p.to(), "task");
        uint32_t at = p.from;
        for (size_t i = 0; i < p.pieces.size(); i++) {
            const Run &r = *p.pieces[i].run;
            const uint32_t from = at;
            at += p.pieces[i].length;
            if (r.view()) add(P_VIEW, from, at, "view");
            else if (r.says()) add(P_ATOM, from, at, "atom " + std::to_string(r.atom));
            else if (!r.link.empty()) {
                while (i + 1 < p.pieces.size() && p.pieces[i + 1].run->link == r.link && !(p.pieces[i + 1].run->flags & (WORDS | VIEW))) at += p.pieces[++i].length;
                add(P_LINK, from, at, "link " + r.link);
            }
        }
    }
    return pieces;
}
const RichEditor::Part *RichEditor::part(uint32_t number) {
    static Part handle;
    if (number == 1) { handle = {P_GRIP_, gripAt, gripAt, 1}; return grip->hidden ? nullptr : &handle; }
    for (const Part &p : parts()) if (number && p.number == number) return &p;
    return nullptr;
}
std::vector<access::Piece> RichEditor::axPieces(uint32_t in) {
    std::vector<access::Piece> all;
    if (in) return all;
    if (!grip->hidden) all.push_back({1, nullptr});
    for (const Part &p : parts()) if (p.number) all.push_back({p.number, nullptr});
    return all;
}
void RichEditor::axAbout(uint32_t number, access::About &a) {
    if (!number) {
        a.role = has(CELL) ? access::R_FIELD : access::R_DOCUMENT;
        if (a.name.empty()) a.name = label;
        a.hint = hint;
        return;
    }
    const Part *p = part(number);
    if (!p) return;
    static const char *const MOVE[] = {"Move block", "ブロックを移動", "移动块", "移動區塊", "블록 이동", "Block bewegen", "Déplacer le bloc", "Mover bloque", "Mover bloco", "Переместить блок", "Sposta blocco"};
    switch (p->kind) {
        case P_GRIP_: a.role = access::R_BUTTON; a.name = MOVE[speaks()]; a.presses = true; break;
        case P_LINK: {
            const Run *r = story.letter(p->from);
            a.role = access::R_LINK; a.presses = true;
            a.name = narrow(story.slice(p->from, p->to));
            if (r) a.hint = r->title.empty() ? r->link : r->title;
            break;
        }
        case P_TASK:
            a.role = access::R_CHECKBOX; a.presses = !ed.readOnly; a.disabled = ed.readOnly;
            a.checked = story.para(p->from).is(L_CHECKED) ? 2 : 1;
            a.name = narrow(story.slice(p->from, p->to));
            break;
        case P_ATOM: {
            const Run *r = story.letter(p->from);
            a.role = r && !r->link.empty() ? access::R_LINK : access::R_TEXT;
            a.presses = a.role == access::R_LINK;
            if (r) { a.name = r->words; a.hint = r->title; }
            break;
        }
        case P_VIEW: break;
    }
}
Rect RichEditor::axPlace(uint32_t number) {
    const Part *p = part(number);
    if (!p) return {};
    if (p->kind == P_GRIP_) return {grip->frame.x, grip->frame.y - scroll.y, grip->frame.w, grip->frame.h};
    if (p->kind == P_TASK) return onView(story.taskBox(story.paraOf(p->from)));
    return onView(story.box(p->from, p->to));
}
bool RichEditor::axPress(uint32_t number) {
    const Part *p = part(number);
    if (!p) return false;
    // The document answers once the one who asked has.
    Quiet q(*this);
    switch (p->kind) {
        case P_GRIP_: tellPlace(6514, p->from); return true;
        case P_TASK: if (ed.readOnly) return false; tellPlace(6508, p->from); return true;
        case P_LINK: case P_ATOM: if (const Run *r = story.letter(p->from); !r || r->link.empty()) return false; tellPlace(6509, p->from); return true;
        default: return false;
    }
}
}
