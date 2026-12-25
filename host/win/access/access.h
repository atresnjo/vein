// What screen readers, other assistive technology and tests of the interface learn of a node, through UI Automation.
//
// Most nodes need nothing of this. What Blood says of a box (its role, label, value, states, place in a list) is told
// for every node, and so are its place, the focus, presses and scrolling; changes are found after each batch.
//
// A node made in Blood that draws a control or words of its own says what it is with `SpeaksCalls` (../blood.h) beside its
// `NodeCalls`; access/speakers.blood finds them by asking its object.
//
// - What is no node but should be one element for the user (a tab, a segment, a day, a link) is a *part* of its node,
//   with a number of its own. Part 0 is the node itself.
// - Words that are edited, selected or read piece by piece are given as `WordsCalls` (../blood.h, access/words.blood).
// - What Blood says of the node counts before what the node says; `role`, `name` and `value` are the ones it says most.
//
// Everything is asked on the main thread, at any time between two events, also when nothing was drawn yet.
#pragma once
#include "../host.h"

namespace vein::access {

/// One of the things in a node, in the order they are read: a part of its own, or a node in it.
struct Piece {
    uint32_t part = 0;
    Node *node = nullptr;
};

}
