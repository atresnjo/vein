// What the user does in the editor: keys, letters, the pointer, the menu, and dragging text and blocks. What the text cannot
// do by itself goes to the document as a key with its name.
#include "editor.h"
#include "../overlay/words.h"
#include "../text/select.h"
#include "../text/spell.h"
#include <InputScope.h>
#include <algorithm>
#include <cmath>

namespace vein::rich {

int RichEditor::In::scope() {
    switch (n.look.keyboard) {
        case 1: return IS_EMAIL_SMTPEMAILADDRESS;
        case 2: return IS_URL;
        case 3: return IS_DIGITS;
        case 4: case 5: return IS_NUMBER;
        case 6: return IS_TELEPHONE_FULLTELEPHONENUMBER;
        case 7: return IS_ALPHANUMERIC_HALFWIDTH;
    }
    return IS_DEFAULT;
}

// ---- What is the document's to do

/// Whether deleting from the selection is.
bool RichEditor::joins(bool forward) const {
    if (has(TAKES_BACK) || has(DELETES)) return true;
    if (ed.selects()) return joined(ed.selected());
    const std::wstring &s = ed.value();
    const uint32_t at = ed.caret();
    return forward ? at >= s.size() || joint(s[at]) : !at || joint(s[at - 1]);
}
void RichEditor::erase(bool forward, bool word) {
    if (joins(forward)) { tellKey(forward ? "forward" : "delete"); return; }
    const std::wstring &s = ed.value();
    uint32_t from = ed.from(), to = ed.to();
    if (!ed.selects()) {
        if (forward) to = word ? text::bounds::nextWord(s, to) : text::bounds::next(s, to);
        else from = word ? text::bounds::prevWord(s, from) : text::bounds::back(s, from);
        // A word does not go beyond its paragraph.
        if (forward) { for (uint32_t i = from; i < to; i++) if (joint(s[i])) to = i; }
        else for (uint32_t i = to; i > from; i--) if (joint(s[i - 1])) from = i;
    }
    put(from, to, {}, text::Editor::ERASING);
}
bool RichEditor::goesOut(std::string_view arrow) {
    if (ed.readOnly || composing) return false;
    const bool grows = arrow.substr(0, 6) == "shift+";
    if (grows) {
        if (!has(CELL)) return false;
        if (has(TAKES_BACK)) return true;
        arrow.remove_prefix(6);
    }
    if (ed.selects() && !grows) return false;
    const auto &all = story.paras();
    const uint32_t at = ed.caret(), size = story.length();
    const size_t i = story.paraOf(at);
    const Para &p = all[i];
    // Out of a cell, or past code and what is no text.
    const bool closed = has(CELL) || p.dress->flags & (L_SOLID | L_RULE | L_CODE);
    const bool sideways = arrow == "left" || arrow == "right";
    const bool on = sideways ? (arrow == "right") != p.rtl : arrow == "down";
    const bool solid = on ? i + 1 < all.size() && all[i + 1].is(L_SOLID) : i && all[i - 1].is(L_SOLID);
    if (sideways) {
        if (at == (on ? size : 0)) return closed;
        return !grows && at == (on ? p.to() : p.from) && solid;
    }
    // From the first or the last line of its paragraph alone.
    const Line here = story.line(at, ed.upper()), edge = story.line(on ? p.to() : p.from);
    if (here.from != edge.from) return false;
    const bool ends = on ? i + 1 == all.size() : !i;
    if (ends || grows) return ends && closed;
    return solid;
}
/// "right" is on in the text, and with Shift to the next column of a table.
std::string RichEditor::onward(std::string_view arrow) const {
    const bool grows = arrow.substr(0, 6) == "shift+";
    const std::string_view way = grows ? arrow.substr(6) : arrow;
    if ((way != "left" && way != "right") || !(grows ? has(FROM_RIGHT) : story.para(ed.from()).rtl)) return std::string(arrow);
    return std::string(grows ? "shift+" : "") + (way == "left" ? "right" : "left");
}

// ---- Keys and letters

bool RichEditor::key(const Key &k) {
    if (!k.down) return false;
    const bool ctrl = k.mods & M_CTRL, alt = k.mods & M_ALT, shift = k.mods & M_SHIFT;
    if (k.mods & M_WIN || (ctrl && alt)) return false;
    const bool edits = !ed.readOnly;
    const Ref me(this);
    // A key that is the text's own ends what is being composed; an input method takes those it wants before.
    if (composing && (ctrl || k.vk == VK_BACK || k.vk == VK_DELETE || k.vk == VK_RETURN || k.vk == VK_TAB || (k.vk >= VK_PRIOR && k.vk <= VK_DOWN))) {
        typing.finish();
        if (me.get() != this) return true;
    }
    auto tell = [&](std::string_view name) { tellKey(name); if (me.get() == this) reveal(); return true; };
    const auto undo = [&](bool back) {
        if (!edits) return false;
        return has(back ? UNDOES : REDOES) ? tell(back ? "undo" : "redo") : true;
    };
    switch (k.vk) {
        case VK_APPS: case VK_F10: {
            if (k.vk == VK_F10 && k.mods != M_SHIFT) return false;
            const Rect c = onView(story.caret(ed.caret(), ed.upper()));
            post([me, p = Point{std::clamp(c.x, 0.f, frame.w), std::clamp(c.y + c.h, 0.f, frame.h)}] { if (auto *n = static_cast<RichEditor *>(me.get())) n->menuAt(p, true); });
            return true;
        }
        case VK_RETURN:
            if (!edits || (ctrl && shift)) return false;
            return tell(ctrl ? "cmd+return" : shift ? "shift+return" : alt ? "alt+return" : "return");
        case VK_TAB:
            if (!edits || ctrl || alt || !has(TABS)) return false;
            return tell(shift ? "shift+tab" : "tab");
        case VK_ESCAPE:
            if (k.mods || !(look.flags & (LISTS | TAKES_BACK | ESCAPES))) return false;
            return tell("esc");
        case VK_BACK:
            if (alt) return undo(!shift);
            if (!edits) return false;
            erase(false, ctrl);
            return true;
        case VK_DELETE:
            if (alt || !edits) return false;
            if (shift && !ctrl) { if (can(text::Act::Cut)) tellCopy(true); return true; }
            erase(true, ctrl);
            return true;
        case VK_INSERT:
            if (alt || ctrl == shift) return false;
            if (ctrl) { if (can(text::Act::Copy)) tellCopy(false); } else paste(false);
            return true;
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: {
            if (alt) return false;
            if (ctrl) break;
            const bool vertical = k.vk == VK_UP || k.vk == VK_DOWN;
            const std::string name = std::string(shift ? "shift+" : "") + (k.vk == VK_LEFT ? "left" : k.vk == VK_RIGHT ? "right" : k.vk == VK_UP ? "up" : "down");
            if ((has(LISTS) && vertical && !shift) || goesOut(name)) return tell(onward(name));
            break;
        }
    }
    if (ctrl && !alt) switch (k.vk) {
        case 'C': if (shift) return false; if (can(text::Act::Copy)) tellCopy(false); return true;
        case 'X': if (shift || !edits) return false; if (can(text::Act::Cut)) tellCopy(true); return true;
        case 'V': if (!edits) return false; paste(shift); return true;
        case 'Z': return undo(!shift);
        case 'Y': return !shift && undo(false);
    }
    if (!ed.key(k)) return false;
    movedNow();
    if (me.get() == this && k.vk != 'A') reveal();
    return true;
}
bool RichEditor::message(UINT msg, WPARAM w, LPARAM, LRESULT &result) {
    std::wstring s;
    switch (msg) {
        case WM_CHAR: {
            if (ed.readOnly) return false;
            const wchar_t c = wchar_t(w);
            if (IS_HIGH_SURROGATE(c)) { high = c; return true; }
            if (IS_LOW_SURROGATE(c)) { if (!high) return true; s += high; }
            high = 0;
            // Return and the others below a space are keys.
            if (c < ' ' || c == 0x7F) return true;
            s += c;
            break;
        }
        case WM_UNICHAR:
            if (ed.readOnly) return false;
            result = TRUE;
            if (w == UNICODE_NOCHAR) return true;
            if (w >= 0x10000) { s += wchar_t(0xD7C0 + (w >> 10)); s += wchar_t(0xDC00 + (w & 0x3FF)); } else s += wchar_t(w);
            break;
        default:
            typing.message(msg);
            return false;
    }
    const Ref me(this);
    typing.finish();
    if (me.get() != this) return true;
    text::hidePointer();
    put(ed.from(), ed.to(), s, text::Editor::TYPING);
    return true;
}

// ---- Menus

bool RichEditor::can(text::Act a) {
    const bool some = ed.selects() || has(TAKES_BACK), edits = !ed.readOnly;
    switch (a) {
        case text::Act::Undo: return edits && has(UNDOES);
        case text::Act::Redo: return edits && has(REDOES);
        case text::Act::Cut: return edits && some;
        case text::Act::Copy: return some;
        case text::Act::Paste: {
            if (!edits) return false;
            // Which formats there are can be asked without opening it.
            if (board::hasText()) return true;
            for (const char *kind : {TYPE, "public.html", "public.rtf", "public.file-url", "public.png", "com.microsoft.bmp", "public.tiff", "public.jpeg", "com.compuserve.gif"})
                if (IsClipboardFormatAvailable(board::formatOf(kind))) return true;
            return false;
        }
        case text::Act::Delete: return edits && some;
        case text::Act::SelectAll: return story.length() > 0;
    }
    return false;
}
void RichEditor::act(text::Act a) {
    const Ref me(this);
    typing.finish();
    if (me.get() != this || !can(a)) return;
    switch (a) {
        case text::Act::Undo: tellKey("undo"); break;
        case text::Act::Redo: tellKey("redo"); break;
        case text::Act::Cut: tellCopy(true); break;
        case text::Act::Copy: tellCopy(false); return;
        case text::Act::Paste: paste(false); return;
        case text::Act::Delete: erase(false, false); break;
        case text::Act::SelectAll: ed.selectAll(); stirred(); movedNow(); return;
    }
    if (me.get() == this) reveal();
}
bool RichEditor::insert(std::wstring_view s, const Point *at) {
    if (ed.readOnly || s.empty()) return false;
    const Ref me(this);
    typing.finish();
    if (me.get() != this) return true;
    if (at) { bool up = false; const uint32_t place = story.hit(inText(*at), &up); ed.select(place, place, up); }
    put(ed.from(), ed.to(), s);
    return true;
}
void RichEditor::paste(bool plain) {
    if (ed.readOnly) return;
    const Ref me(this);
    typing.finish();
    if (me.get() != this) return;
    Taken t;
    if (board::Now now; now) t = takeFrom(now, plain);
    take(std::move(t), plain);
}
void RichEditor::take(Taken t, bool plain) {
    if (ed.readOnly) return;
    if (t.any()) {
        const Ref me(this);
        tellPaste(plain, t);
        if (me.get() == this) reveal();
    } else if (t.picture) keepPicture(std::move(t.picture), [me = Ref(this), plain](std::string path) {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n || n->ed.readOnly || path.empty()) return;
        Taken file;
        file.files.push_back(std::move(path));
        n->take(std::move(file), plain);
    });
}
void RichEditor::menuAt(Point p, bool byKey) {
    Window *w = window();
    if (!w) return;
    const Ref me(this);
    const uint32_t at = byKey ? ed.caret() : story.hit(inText(p));
    std::vector<menu::Item> items;
    if (const auto [from, to] = misspelledAt(at); from < to) {
        const std::wstring word = ed.value().substr(from, to - from);
        for (auto &c : text::corrections(word)) items.push_back(menu::item(narrow(c), {}, [=] {
            auto *n = static_cast<RichEditor *>(me.get());
            if (n && n->ed.value().compare(from, to - from, word) == 0) n->put(from, to, c);
        }));
        items.push_back(menu::line());
        static const char *const LEARN[] = {"Add to dictionary", "辞書に追加", "添加到词典", "新增至字典", "사전에 추가", "Zum Wörterbuch hinzufügen", "Ajouter au dictionnaire", "Agregar al diccionario", "Adicionar ao dicionário", "Добавить в словарь", "Aggiungi al dizionario"};
        items.push_back(menu::item(LEARN[speaks()], {}, [=] { text::learn(word); if (auto *n = static_cast<RichEditor *>(me.get())) { n->wrong.clear(); n->check(); } }));
        items.push_back(menu::line());
    }
    uint32_t place = at;
    std::string link;
    if (byKey) { if (const auto [from, to] = story.linkAt(at); from < to) link = story.letter(at)->link; } else link = linkAt(p, &place);
    if (!link.empty()) {
        static const char *const OPEN[] = {"Open link", "リンクを開く", "打开链接", "開啟連結", "링크 열기", "Link öffnen", "Ouvrir le lien", "Abrir enlace", "Abrir link", "Открыть ссылку", "Apri link"};
        static const char *const COPY[] = {"Copy link", "リンクをコピー", "复制链接", "複製連結", "링크 복사", "Link kopieren", "Copier le lien", "Copiar enlace", "Copiar link", "Скопировать ссылку", "Copia link"};
        items.push_back(menu::item(std::string("arrow.up.right.square|") + OPEN[speaks()], {}, [me, place] { if (auto *n = static_cast<RichEditor *>(me.get())) n->tellPlace(6509, place); }));
        items.push_back(menu::item(std::string("link|") + COPY[speaks()], {}, [link] { board::copy(link); }));
        items.push_back(menu::line());
    }
    for (menu::Item &one : text::actItems(*this, *this)) {
        const bool pastes = one.chord == "cmd+v";
        items.push_back(std::move(one));
        if (!pastes) continue;
        items.push_back(menu::item(words::own(words::PastePlain), "cmd+shift+v", [me] { if (auto *n = static_cast<RichEditor *>(me.get())) n->paste(true); }));
        items.back().off = !can(text::Act::Paste);
    }
    menu::tidy(items);
    const POINT q = w->screen(through(toWindow(), p));
    menu::Where where;
    where.over = w;
    where.anchor = {q.x, q.y, q.x, q.y};
    where.byKey = byKey;
    menu::open(std::move(items), std::move(where));
}

// ---- Dragging text out, and dropping

void RichEditor::carryOff() {
    drag::Carry c;
    c.what.text = narrow(ed.selected());
    c.what.html = htmlOf(story, ed.from(), ed.to());
    // What stands for a view is no letter.
    std::string &s = c.what.text;
    for (size_t i; (i = s.find("\xEF\xBF\xBC")) != s.npos;) s.erase(i, 3);
    c.allowed = ed.readOnly ? drag::COPY : drag::COPY | drag::MOVE;
    carried = true;
    c.done = [me = Ref(this), from = ed.from(), to = ed.to(), words = std::wstring(ed.selected())](uint32_t how) {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n || !std::exchange(n->carried, false) || how != drag::MOVE) return;
        if (n->ed.value().compare(std::min<size_t>(from, n->ed.value().size()), to - from, words) == 0) n->put(from, to, {});
    };
    drag::carry(this, std::move(c));
}
uint32_t RichEditor::dragged(const drag::Over &o) {
    const bool own = o.from == this;
    if (ed.readOnly || (!own && !takesAny(o.what))) { dropAt(-1); return drag::NONE; }
    dropAt(story.hit(inText(o.at)));
    const uint32_t wish = own && !(o.mods & M_CTRL) ? drag::MOVE : drag::COPY;
    return o.allowed & wish ? wish : o.allowed & drag::COPY ? drag::COPY : o.allowed & (drag::MOVE | drag::LINK);
}
uint32_t RichEditor::dropped(const drag::Over &o) {
    const uint32_t how = dragged(o);
    dropAt(-1);
    if (how == drag::NONE) return how;
    const uint32_t at = story.hit(inText(o.at));
    const Ref me(this);
    if (o.from == this) {
        carried = false; // moved here, and not by who carried it
        const uint32_t from = ed.from(), to = ed.to();
        if (how == drag::MOVE && at >= from && at <= to) return how;
        post([=] { if (auto *n = static_cast<RichEditor *>(me.get())) n->tellMove(from, to, at, how != drag::MOVE); });
        return how;
    }
    // The document answers once who carried it is done.
    post([me, at, t = takeFrom(o.what, false)] {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n) return;
        if (Window *w = n->window()) w->focus(n);
        if (me.get() != n) return;
        const uint32_t place = std::min(at, n->story.length());
        n->ed.select(place, place);
        n->stirred();
        n->movedNow();
        if (me.get() == n) n->take(t, false);
    });
    return how;
}

// ---- The pointer

/// The start of the paragraph whose box is at a point, or -1.
int64_t RichEditor::taskAt(Point p) {
    if (ed.readOnly) return -1;
    const Point q = inText(p);
    const size_t i = story.paraAt(q.y);
    // One that is smaller than its box reaches into the next.
    for (size_t k = i ? i - 1 : 0; k <= i + 1 && k < story.paras().size(); k++) if (story.paras()[k].is(L_TASK)) {
        const Rect b = story.taskBox(k);
        if (Rect{b.x - 5, b.y - 5, b.w + 10, b.h + 10}.contains(q)) return story.paras()[k].from;
    }
    return -1;
}
/// Where the letter at a point leads, with the title after a line break; "" for nowhere.
std::string RichEditor::linkAt(Point p, uint32_t *at) {
    const int64_t place = story.letterAt(inText(p));
    const Run *r = place >= 0 ? story.letter(uint32_t(place)) : nullptr;
    if (!r || r->link.empty()) return {};
    if (at) *at = uint32_t(place);
    return r->link;
}
uint32_t RichEditor::cursor(Point p) {
    if (hold != NOT) return hold == GRIPPED ? 4 : hold == BARS || hold == DONE_ ? 0 : 2;
    if (overBar(p)) return 0;
    if (overGrip(p)) return 4;
    // Over a picture or a table it is theirs.
    if (!direct(p) || taskAt(p) >= 0) return 0;
    return (ed.readOnly || mods() & M_CTRL) && !linkAt(p).empty() ? 1 : 2;
}
/// Puts the grip beside the first line of the block at a height, before what marks it.
void RichEditor::gripFor(float y) {
    if (!has(GRIPS) || ed.readOnly) { grip->show(false); return; }
    const size_t i = story.paraAt(y - look.t + scroll.y);
    const Para &p = story.paras()[i];
    const Row r = story.row(i);
    const float tall = std::min(r.bottom - r.top, p.dress->base.points() * 1.4f);
    const float x = has(FROM_RIGHT) ? std::min(frame.w - look.r + 4, frame.w - 16) : std::max(look.l - 20, 0.f);
    gripAt = p.from;
    grip->put({x, std::round(look.t + r.top + tall / 2 - 10), 16, 20});
    grip->show(true);
}
void RichEditor::gripMoved(Point p) {
    const Story::Gap g = story.gapAt(inText(p).y);
    gapPlace = g.at;
    const Rect f = grip->frame;
    const float y = std::max(look.t + g.y - 1, 0.f);
    gap->put(has(FROM_RIGHT) ? Rect{0, y, f.x, 2} : Rect{f.x + f.w, y, frame.w - f.x - f.w, 2});
    gap->show(true);
}
void RichEditor::hovered(const Press &p) {
    const bool in = p.phase == P_HOVER;
    if (const bool over = in && overBar(p.at); over != overIt) { overIt = over; if (over) bar->redraw(); else seen(); }
    if (!in) { text::showLink(nullptr, {}); grip->show(false); return; }
    gripFor(p.at.y);
    if (!direct(p.at)) return;
    uint32_t at = 0;
    std::string link = linkAt(p.at, &at);
    if (const Run *r = link.empty() ? nullptr : story.letter(at); r && !r->title.empty()) link += "\n" + r->title;
    text::showLink(this, link);
}
void RichEditor::pull(Point p) {
    pointer = through(toWindow(), p);
    const Rect s = seenOf(*this);
    const bool out = s.h > 0 && (pointer.y < s.y || pointer.y > s.y + s.h);
    if (!out) { stopPulling(); return; }
    if (pulling) return;
    pulling = every(30, [me = Ref(this)] {
        auto *n = static_cast<RichEditor *>(me.get());
        if (!n || (n->hold != SELECTS && n->hold != GRIPPED)) return;
        const Rect s = seenOf(*n);
        const float past = n->pointer.y < s.y ? n->pointer.y - s.y : std::max(n->pointer.y - s.y - s.h, 0.f);
        if (!past) return;
        // The further out, the faster.
        const float by = std::clamp(past * 0.5f, -40.f, 40.f), was = n->scroll.y;
        if (n->scrolls()) n->rollTo(n->scroll.y + by);
        if (n->scroll.y == was) { if (RichEditor *e = n->scroller()) e->rollTo(e->scroll.y + by); else scrollBy(n, {0, by}); }
        const Point p = n->local(n->pointer);
        if (n->hold == GRIPPED) { n->gripMoved(p); return; }
        n->ed.drag(n->inText(p));
        n->movedNow();
    });
}
bool RichEditor::press(const Press &p) {
    // The core goes on with the node after this.
    Quiet q(*this);
    switch (p.phase) {
        case P_HOVER: case P_LEAVE:
            hovered(p);
            // The editor around a cell has a grip to show for it.
            return p.phase == P_HOVER && !has(CELL);
        case P_WHEEL:
            if (!scrolls() || p.delta.y == 0) return false;
            rolled(p.delta.y, p.hand);
            return true;
        case P_DOWN: {
            if (p.button > 1) return false;
            began = p.at;
            linkDown = ~0u;
            if (p.button == 0 && !p.hand && overBar(p.at)) {
                const Rect t = thumb();
                hold = BARS;
                // Beside the thumb it jumps there.
                grab = p.at.y >= t.y && p.at.y < t.y + t.h ? p.at.y - t.y : t.h / 2;
                bar->redraw();
                return press({P_MOVE, p.at, {}, 0, 0, 0}), true;
            }
            if (p.button == 0 && overGrip(p.at)) { hold = GRIPPED; gripped = false; return true; }
            if (!direct(p.at)) return false;
            text::showLink(nullptr, {});
            typing.finish();
            if (const int64_t task = p.button == 0 ? taskAt(p.at) : -1; task >= 0) { hold = DONE_; tellPlace(6508, uint32_t(task)); return true; }
            uint32_t at = 0;
            const bool leads = !linkAt(p.at, &at).empty();
            if (leads && p.button == 0 && !ed.readOnly && p.mods & M_CTRL) { hold = DONE_; tellPlace(6509, at); return true; }
            const Point in = inText(p.at);
            const auto chosen = story.rects(ed.from(), ed.to(), in.y - 1, in.y + 1);
            const bool on = ed.selects() && entered && std::any_of(chosen.begin(), chosen.end(), [&](const Rect &r) { return r.contains(in); });
            if (p.button == 1) { hold = MENU; if (!on) { ed.press(in, 1, false); movedSoon(); } return true; }
            if (leads && ed.readOnly && p.clicks == 1 && !(p.mods & M_SHIFT)) linkDown = at;
            // What is selected may be on its way to elsewhere.
            if (on && p.clicks == 1 && !(p.mods & M_SHIFT)) { hold = LIFTS; return true; }
            hold = SELECTS;
            ed.press(in, p.clicks, p.mods & M_SHIFT);
            movedSoon();
            return true;
        }
        case P_MOVE: {
            const bool far_ = std::abs(p.at.x - began.x) >= 4 || std::abs(p.at.y - began.y) >= 4;
            if (hold == BARS) {
                const float way = frame.h - 4 - thumb().h;
                stopFrames(gliding); gliding = 0;
                rollTo(way > 0 ? std::clamp((p.at.y - grab - 2) / way, 0.f, 1.f) * furthest() : 0);
            } else if (hold == GRIPPED) {
                if (!gripped && !far_) return true;
                gripped = true;
                gripMoved(p.at);
                pull(p.at);
            } else if (hold == LIFTS) {
                if (!far_) return true;
                hold = NOT;
                carryOff();
            } else if (hold == SELECTS) {
                ed.drag(inText(p.at));
                movedSoon();
                pull(p.at);
                // Selecting out of a cell selects cells.
                if (has(CELL) && !(p.at.x >= -6 && p.at.x < frame.w + 6 && p.at.y >= -4 && p.at.y < frame.h + 4)) { movedNow(); tellReach(p.at); }
            }
            return true;
        }
        case P_UP: case P_CANCEL: {
            const auto was = std::exchange(hold, NOT);
            stopPulling();
            gap->show(false);
            if (was == BARS) seen();
            if (p.phase == P_CANCEL) return true;
            if (was == GRIPPED) { if (gripped) tellShift(gripAt, gapPlace); else tellPlace(6514, gripAt); }
            if (was == LIFTS) ed.press(inText(p.at), 1, false);
            if (was == SELECTS || was == LIFTS) {
                movedNow();
                if (linkDown != ~0u && !ed.selects()) tellPlace(6509, linkDown);
                else tellClick(ed.from(), p.clicks, p.mods);
                // A finger never hovers: the grip comes where it pressed.
                if (p.hand) gripFor(p.at.y);
                reveal();
            }
            if (was == MENU) post([me = Ref(this), at = p.at] { if (auto *n = static_cast<RichEditor *>(me.get())) n->menuAt(at, false); });
            return true;
        }
    }
    return false;
}
}
