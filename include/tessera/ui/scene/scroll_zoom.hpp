// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/node_scroll.hpp"

#include <algorithm>
#include <cmath>

// Built-in pinch zoom math for a `Scroll` container (docs/specs/scroll-and-gestures-v1.md section
// 5.4, issue #1861). The state is `NodeZoom` (scale and limits); this is the pure policy that turns
// a requested scale and a focal point into a clamped scale plus a scroll offset that keeps the
// focal point fixed. No scene mutation happens here, so the arithmetic is testable without a
// window, a device, or a paint pass.
namespace tessera::ui {

// The scale and offset a zoom request resolves to.
struct ScrollZoomState {
    float zoom = 1.0f;
    float scroll_x = 0.0f;
    float scroll_y = 0.0f;
};

// Clamps `zoom` into `[min_zoom, max_zoom]` after the same sanitizing `set_zoom_limits` applies, so
// a direct caller and the element prop agree. Non-finite input returns the floor.
[[nodiscard]] float clamp_scroll_zoom(float zoom, float min_zoom, float max_zoom);

// The clamped result of zooming `node` to `target_zoom` while keeping the node-local point
// `(focus_x, focus_y)` (box space, as reported by a gesture after the world->local mapping) under
// the fingers. The content point under the focus before the zoom is `(focus + offset) / zoom`; the
// new offset is that point scaled by the new zoom, minus the focus, clamped to the scaled content
// range. A container that is not zoomable answers its current scale and offset unchanged.
[[nodiscard]] ScrollZoomState scroll_zoom_about(const Node& node, float target_zoom, float focus_x,
                                                float focus_y);

// Applies `scroll_zoom_about` to the node: stores the clamped scale, then the anchored offset.
// Returns true when either changed; a request at an existing limit with nothing to move returns
// false and leaves the node untouched (idle / canceled-at-limit behaviour).
bool apply_scroll_zoom(Node& node, float target_zoom, float focus_x, float focus_y);

} // namespace tessera::ui
