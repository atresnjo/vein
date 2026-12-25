// What the Blood of spell.blood, fonts.blood, field.blood and sheet.blood uses of the C++. flat_fonts.cpp has the bodies.
#pragma once
#include "../blood.h"

namespace vein {

/// Hears what Windows' spell checker found in a text, on the UI thread: `spans` are pairs of where a misspelled word begins and
/// how long it is, in UTF-16, `count` units in all; good during the call. text/spell.h makes one for each text.
MIDL_INTERFACE("d661c59f-5459-4b60-8ee2-64e0acc328cb") SpellCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE found(const uint32_t *spans, uint64_t count) = 0;
};

// ---- Fields and areas (field.blood): their paragraphs as layout.h sets them, a `Page` each, which stay C++ as layout.cpp is.
// Paragraphs are counted from 0, places are UTF-16 units within a paragraph, points from its top.

/// How the words of a field look, as far as sheet.blood asks: their size, and `Style::reading` (0 by itself, 1 left to right, 2 right
/// to left).
struct FieldLook { float size; uint32_t reading; };
/// `Page::Chosen`.
struct FieldChosen { uint32_t from, to; VeinColor color; bool on, active; };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// The paragraphs of a field, none yet, which the caller releases.
IUnknown *VeinFieldPages();
/// How node `n` sets them from now on: `given` is its text without its bytes, and its facet 10 counts. Nothing is cut from them,
/// and no letter becomes another.
void VeinFieldLook(IUnknown *pages, Node *n, const VeinText *given, FieldLook *out);
/// Sets a paragraph `width` wide (one line when `lines` is 1), and keeps it aside, under number `i`, until `VeinFieldRelaid` or
/// `VeinFieldSpliced`; the last one set under a number is the one kept. Its widest line with its spaces, and all its lines' height.
void VeinFieldSet(IUnknown *pages, uint64_t i, const wchar_t *text, uint64_t units, uint32_t lines, float width, plain::Size *out);
/// Those set aside take the places of their numbers.
void VeinFieldRelaid(IUnknown *pages);
/// From `at` on, `gone` of them make room for the `added` set aside from `at` on.
void VeinFieldSpliced(IUnknown *pages, uint64_t at, uint64_t gone, uint64_t added);
/// `Page::hit`, `caret`, `lines` (of each its first place, its last, where the next begins, and its top, height and baseline),
/// `rects` (how many, then x, y, w, h of each), `draw` (with `chosen` when `selected`) and `over` of paragraph `i`.
uint32_t VeinFieldHit(IUnknown *pages, uint64_t i, plain::Point p, bool *upper);
void VeinFieldCaret(IUnknown *pages, uint64_t i, uint32_t at, bool upper, plain::Rect *out);
plain::Reader VeinFieldLines(IUnknown *pages, uint64_t i);
plain::Reader VeinFieldRects(IUnknown *pages, uint64_t i, uint32_t at, uint32_t length);
void VeinFieldDraw(IUnknown *pages, uint64_t i, Draw *d, plain::Point at, VeinColor fg, bool selected, const FieldChosen *chosen);
void VeinFieldOver(IUnknown *pages, uint64_t i, Draw *d, plain::Point at, uint32_t from, uint32_t to, D2D1_COLOR_F back, D2D1_COLOR_F ink);
/// The placeholder, set as node `n` sets its words: one line for a field, else as high as `height`. How high it is.
float VeinFieldHint(IUnknown *pages, Node *n, const VeinText *given, const wchar_t *text, uint64_t units, bool line, float width, float height);
void VeinFieldHintDraw(IUnknown *pages, Draw *d, plain::Point at, VeinColor fg);
/// Of each unit its `CT_CTYPE2` kind (`GetStringTypeW`), two bytes each; `there` false when Windows could not say.
plain::Reader VeinFieldKinds(const wchar_t *text, uint64_t units, bool *there);
/// How the words of node `n` look, for assistive technology.
void VeinFieldType(Node *n, const VeinText *given, VeinColor ink, access::Type *out);
/// `text::pastedFiles`, as a list.
plain::Reader VeinFieldPasted();
}
#pragma clang diagnostic pop
}
