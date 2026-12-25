// How a part takes what is dragged over its nodes, and hears of what they carried away: drop.blood and carry.blood. Both sides are
// Blood; it stands here because tools/windows/bind makes the interfaces of the host's own out of its headers.
#pragma once
#include "../blood.h"

namespace vein {
/// The clipboard, or what a drag carries. board.blood reads it.
namespace board { class Held; }

/// What a node has beside its other methods when it takes or carries more than the files of `View.dropping` and `View.drag_files`.
/// `what` is good during the call; the answers are `DROPEFFECT_COPY` and the like.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10026") TakesCalls : public IUnknown {
    /// What it would do with it here, asked for each step: one of `allowed`, which is what the one who carries it lets one do. NONE
    /// leaves it to what is around the node. `mods` are M_*: Ctrl for a copy, Shift for a move, by custom. `from` is the node of this
    /// app it was dragged out of, or null.
    virtual uint32_t STDMETHODCALLTYPE over(Node *n, plain::Point at, board::Held *what, uint32_t allowed, uint32_t mods, Node *from) = 0;
    /// It went on without being dropped here.
    virtual void STDMETHODCALLTYPE left(Node *n) = 0;
    /// It was dropped: answers what was done with it. Dialogs open from `post`.
    virtual uint32_t STDMETHODCALLTYPE dropped(Node *n, plain::Point at, board::Held *what, uint32_t allowed, uint32_t mods, Node *from) = 0;
    /// What became of what this node carried away. After a move it takes its own away.
    virtual void STDMETHODCALLTYPE carried(Node *n, uint32_t how) = 0;
};
}
