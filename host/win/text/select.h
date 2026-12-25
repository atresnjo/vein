// Selecting text that nobody types in: in one text, and across the texts of a view (`View.select_together`, facet 680, and a
// text view, facet 530). There is one selection in the app, and it needs no focus. On the UI thread.
#pragma once
#include "field.h"
#include "layout.h"

namespace vein::text {

/// A node with a text that can be selected. It sends its presses to `pressText`, draws what `chosen` told it, and says
/// `textsChanged` when its words are other ones. Places are in the text as it was given.
class Selectable {
public:
    virtual bool selectable() = 0;
    virtual const Words &said() = 0;
    /// The place nearest to a point of the node, and whether that is the end of a line that breaks there by itself.
    virtual uint32_t placeAt(Point p, bool *upper) = 0;
    /// The caret's box at a place, in the node's points.
    virtual Rect caretAt(uint32_t at, bool upper) = 0;
    /// The first and the last place on the line.
    virtual std::pair<uint32_t, uint32_t> lineAt(uint32_t at, bool upper) = 0;
    /// So much of it is selected now; nothing when both are the same.
    virtual void chosen(uint32_t from, uint32_t to) = 0;
protected:
    ~Selectable() = default;
};
/// The left button went down in a text: 1 click begins a selection there, with Shift it extends the one there is, 2 select a
/// word, 3 the paragraph. A drag that follows goes on into the other texts of the view, also when the node is gone.
void pressText(Node &n, Point p, uint32_t clicks, uint32_t mods);
/// Whether a press that a text took is still held. A finger's is taken only once it is known to select.
bool pressesText();
/// Whether the press that began in a text became a selection: then what lies under it is not pressed.
bool draggedText();
/// Selects in one text alone, for assistive technology.
void selectText(Node &n, uint32_t from, uint32_t to);
/// The right button went down: Copy and Select All, after a link's own; false when there is nothing to offer for this text
/// here. The menu opens when it is up again.
bool textMenu(Node &n, Point p, const std::string &link);
void openTextMenu();
/// A text, or what holds texts, is another one or somewhere else: the selection is found again after the batch.
void textsChanged();
/// Takes the selection away. A press that is still held selects no further, and what lies under it is not pressed.
void clearSelection();
/// Who selects over texts in a way of its own (the diff view): answers with the `Acts` of its selection for a text, or
/// without one for the window, and null where that is not its own. They hear of Copy and Select All before the selection here.
void selectOtherwise(std::function<Acts *(Window &w, Node *text)> who);

/// The words of facet 531 about a text of a text view, whose links say where they go.
bool tellsLinks(const Node &n);
/// The pointer is over a link of such a text, or over none (""): shows where it goes after a moment.
void showLink(Node *n, const std::string &link);
/// The text goes, and what was shown of its link with it.
void leaveLink(const Node &n);
}
