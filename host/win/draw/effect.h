// Pages and overlays that come and go through a shader, and shaders over a whole window.
#pragma once
#include "../host.h"

namespace vein::art {

/// Whether `target` (a page, or an overlay's plate) said with facet 601 that it comes and goes through a shader, and that can
/// run now: its source compiles, and the user allows motion. Overlays do all of it by themselves; for pages, whoever moves
/// them asks this first and leaves its own motion out:
///     if (art::passes(page)) art::passThrough(page, stack, {&page}, false, done);
bool passes(Node &target);
/// Draws `at`, the node what comes and goes is in, through the shader of `target`: from a picture of what it shows now without
/// `without`, which are the nodes that come, to what it shows from here on. With `back` the picture is of all of it, `target`
/// included, and it goes from there to what is left: take `target` out of the tree right after this. One that still runs in
/// `at` ends first. `done` runs once, at the end.
void passThrough(Node &target, Node &at, const std::vector<Node *> &without, bool back, std::function<void()> done = nullptr);
/// Ends what runs in `at` now.
void endPassage(Node &at);

}
