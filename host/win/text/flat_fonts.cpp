// What field.blood and sheet.blood ask of the C++ of host/win/text (blood_fonts.h): the paragraphs of a field set by layout.cpp, a
// `Page` each, which Blood cannot hold, and the clipboard's files.
#include "blood_fonts.h"
#include "field.h"
#include "layout.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>

using namespace vein;

namespace {

/// The paragraphs, those set aside until they take their places, the placeholder, and how all of them look.
struct FieldPages final : IUnknown {
    std::atomic<ULONG> count{1};
    text::Words look;
    std::vector<text::Page> pages;
    std::map<uint64_t, text::Page> aside;
    text::Page hint;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **o) override { *o = iid == __uuidof(IUnknown) ? this : nullptr; if (*o) AddRef(); return *o ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG n = --count; if (!n) delete this; return n; }
};
FieldPages &of(IUnknown *p) { return *static_cast<FieldPages *>(p); }
text::Page *page(IUnknown *p, uint64_t i) { FieldPages &f = of(p); return i < f.pages.size() ? &f.pages[size_t(i)] : nullptr; }

}

namespace vein {
extern "C" {

IUnknown *VeinFieldPages() { return new FieldPages; }

void VeinFieldLook(IUnknown *pages, Node *n, const VeinText *given, FieldLook *out) {
    VeinText t = *given;
    t.text = nullptr; t.data = nullptr; t.textLen = t.dataLen = 0;
    text::Words w = text::read(t, text::styleOf(n));
    w.text.clear();
    w.spans.clear(); w.views.clear();
    // The value is what is typed: nothing is cut from it, and no letter becomes another.
    w.lines = 0;
    w.style.cut = 3;
    w.style.shrink = 1;
    w.style.letters = 0;
    *out = {w.size, w.style.reading};
    of(pages).look = std::move(w);
}

void VeinFieldSet(IUnknown *pages, uint64_t i, const wchar_t *s, uint64_t units, uint32_t lines, float width, plain::Size *out) {
    FieldPages &f = of(pages);
    text::Words one = f.look;
    one.lines = lines;
    one.text.assign(s, size_t(units));
    text::Page p = text::set(one, width, -1);
    DWRITE_TEXT_METRICS m{};
    if (p.layout) p.layout->GetMetrics(&m);
    p.words.style.cut = 0; // which would clip the letters to it
    float high = 0;
    for (auto &l : p.lines()) high += l.height;
    *out = {m.widthIncludingTrailingWhitespace, high};
    f.aside[i] = std::move(p);
}
void VeinFieldRelaid(IUnknown *pages) {
    FieldPages &f = of(pages);
    for (auto &[i, p] : f.aside) {
        if (i >= f.pages.size()) f.pages.resize(size_t(i) + 1);
        f.pages[size_t(i)] = std::move(p);
    }
    f.aside.clear();
}
void VeinFieldSpliced(IUnknown *pages, uint64_t at, uint64_t gone, uint64_t added) {
    FieldPages &f = of(pages);
    const size_t from = std::min(size_t(at), f.pages.size()), to = std::min(from + size_t(gone), f.pages.size());
    f.pages.erase(f.pages.begin() + from, f.pages.begin() + to);
    std::vector<text::Page> fresh;
    fresh.resize(size_t(added));
    for (size_t k = 0; k < fresh.size(); k++) if (auto p = f.aside.find(at + k); p != f.aside.end()) fresh[k] = std::move(p->second);
    f.pages.insert(f.pages.begin() + from, std::make_move_iterator(fresh.begin()), std::make_move_iterator(fresh.end()));
    f.aside.clear();
}

uint32_t VeinFieldHit(IUnknown *pages, uint64_t i, plain::Point p, bool *upper) {
    *upper = false;
    const text::Page *one = page(pages, i);
    return one ? one->hit(p, upper) : 0;
}
void VeinFieldCaret(IUnknown *pages, uint64_t i, uint32_t at, bool upper, plain::Rect *out) {
    const text::Page *one = page(pages, i);
    *out = one ? plain::of(one->caret(at, upper)) : plain::Rect{};
}
plain::Reader VeinFieldLines(IUnknown *pages, uint64_t i) {
    Bytes b;
    if (const text::Page *one = page(pages, i))
        for (const text::Page::Line &l : one->lines()) { b.u32(l.from); b.u32(l.to); b.u32(l.end); b.f32(l.top); b.f32(l.height); b.f32(l.base); }
    return lend(std::move(b.b));
}
plain::Reader VeinFieldRects(IUnknown *pages, uint64_t i, uint32_t at, uint32_t length) {
    Bytes b;
    const text::Page *one = page(pages, i);
    const auto all = one ? one->rects(at, length) : std::vector<Rect>();
    b.u32(uint32_t(all.size()));
    for (const Rect &r : all) { b.f32(r.x); b.f32(r.y); b.f32(r.w); b.f32(r.h); }
    return lend(std::move(b.b));
}
void VeinFieldDraw(IUnknown *pages, uint64_t i, Draw *d, plain::Point at, VeinColor fg, bool selected, const FieldChosen *chosen) {
    text::Page *one = page(pages, i);
    if (!one) return;
    text::Page::Chosen c;
    if (selected) { c.from = chosen->from; c.to = chosen->to; c.color = chosen->color; c.on = chosen->on; c.active = chosen->active; }
    one->draw(*d, at, fg, selected ? &c : nullptr);
}
void VeinFieldOver(IUnknown *pages, uint64_t i, Draw *d, plain::Point at, uint32_t from, uint32_t to, D2D1_COLOR_F back, D2D1_COLOR_F ink) {
    text::Page *one = page(pages, i);
    if (!one) return;
    text::Page::Chosen c;
    c.from = from; c.to = to;
    one->over(*d, at, c, back, ink);
}

float VeinFieldHint(IUnknown *pages, Node *n, const VeinText *given, const wchar_t *s, uint64_t units, bool line, float width, float height) {
    VeinText g = *given;
    g.text = nullptr; g.data = nullptr; g.textLen = g.dataLen = 0;
    text::Words t = text::read(g, text::styleOf(n));
    t.text.assign(s, size_t(units));
    t.lines = line ? 1 : 0;
    FieldPages &f = of(pages);
    f.hint = text::set(t, width, line ? -1 : std::max(height, 1.f));
    return f.hint.used().h;
}
void VeinFieldHintDraw(IUnknown *pages, Draw *d, plain::Point at, VeinColor fg) {
    FieldPages &f = of(pages);
    if (f.hint.layout) f.hint.draw(*d, at, fg);
}

plain::Reader VeinFieldKinds(const wchar_t *s, uint64_t units, bool *there) {
    std::string b(size_t(units) * 2, '\0');
    *there = !units || GetStringTypeW(CT_CTYPE2, s, int(units), reinterpret_cast<WORD *>(b.data()));
    return lend(*there ? std::move(b) : std::string());
}

void VeinFieldType(Node *n, const VeinText *given, VeinColor ink, access::Type *t) {
    const text::Style s = text::styleOf(n);
    const bool mono = given->mono || s.flags & text::T_MONO;
    t->size = (given->size > 0 ? given->size : 14) * s.scale;
    t->weight = given->weight;
    t->fg = ink;
    t->italic = s.flags & text::T_ITALIC;
    t->family = text::family(s.family, mono, t->size).first;
}

plain::Reader VeinFieldPasted() {
    try { return lend(text::pastedFiles()); } catch (const std::exception &e) { log("pasting files: %s", e.what()); return lend(std::string()); }
}
}
}
