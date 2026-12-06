// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

// Keyboard scrolling, the default action of an unconsumed key on a scroll container
// (docs/specs/interaction-defaults-v1.md section 7.2, scroll-and-gestures-v1.md section 3):
//
//   Arrow Up / Down     one wheel step (kPixelsPerWheelUnit) vertically
//   Arrow Left / Right  one wheel step horizontally
//   Page Up / Page Down 90% of the scrollport vertically
//   Home / End          the start / end of the vertical axis, immediately
//
// The container is the nearest ancestor of `start` (the focused node, else the one under the
// pointer) that scrolls on the key's axis and is not already at that edge; a container that cannot
// move passes the key outward only while its `overscroll-behavior` chains, exactly like the wheel.
// Steps ease like a notched wheel when `smooth`, and are immediate otherwise (a headless router, or
// `reduced_motion`). The caller has already decided that the key is not handled elsewhere: a text
// field, a focus group and a fired accelerator all take the key before this runs.
namespace tessera::ui {

// True for the keys above with no modifier held; the router uses it to skip the walk otherwise.
[[nodiscard]] bool is_scroll_key(KeyCode key, Modifier modifiers);

// Applies the key to the scroll chain of `start`. Returns true when an offset changed or a smooth
// move started.
bool apply_key_scroll(Node& start, KeyCode key, bool smooth, bool reduced_motion = false);

} // namespace tessera::ui
