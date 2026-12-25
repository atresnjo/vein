// What floats above a window: `View.overlay` and sheets. They are written in overlay.blood and sheet.blood; this is what the effects,
// which bring one through a shader, ask of them.
#pragma once
#include "../host.h"
#include "../motion/motion.h"
#include <optional>

namespace vein::over {

/// How one is now: ask again after anything that can change it.
struct Floating {
    Node *box;                     // what the host places, with the overlay in it; null until the batch that brought it is in, and once it is gone
    Node *cover;                   // between a modal one and what cannot be used under it, or null
    Window *panel;                 // null for one in its window
    Window *home;                  // the window it belongs to in the end; null when that is gone
    bool away;                     // what it is open on is scrolled out of sight
    bool closing;                  // the app removed it: it is on its way out
};
extern "C" bool VeinOverlayOf(Node *n, Floating *out);
extern "C" void VeinOverlayCover(Node *n, bool on);

/// None for a node that is no overlay or sheet.
inline std::optional<Floating> floating(Node *n) {
    Floating f{};
    if (!n || !VeinOverlayOf(n, &f)) return {};
    return f;
}
/// Its cover shows, or goes for good, at once.
inline void cover(Node &n, bool on) { VeinOverlayCover(&n, on); }

}
