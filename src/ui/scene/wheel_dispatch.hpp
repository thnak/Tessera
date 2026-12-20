// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/scroll_physics.hpp"

namespace tessera::ui {

// Wheel input plus the scroll default action (docs/specs/scroll-and-gestures-v1.md section 3).
// Dispatches the wheel event to the deepest hit node through the normal capture/target/bubble path
// and, unless a handler set `prevent_default`, scrolls the nearest scrollable ancestor (scroll.hpp)
// by the deltas converted to logical pixels, chaining the remainder outward while each container's
// `overscroll-behavior` allows it. A wheel over a non-scrollable chain dispatches exactly as before
// and changes nothing.
//
// `smooth_notches` turns the default action of a notched wheel into a smoothed move
// (apply_wheel_scroll_smooth, interaction-defaults-v1 section 7.2); a continuous delta is always
// applied 1:1. It is off for a headless dispatcher, whose caller never ticks the frame loop, and
// on for a window.
InputDispatchResult dispatch_wheel(Node& root, const InputEvent& input, bool smooth_notches = false,
                                   const ScrollPhysicsProfile* physics = nullptr);

} // namespace tessera::ui
