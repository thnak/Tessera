// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/node_scroll.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

// Built-in pinch and double-tap zoom for a `Scroll` container (docs/specs/scroll-and-gestures-v1.md
// section 5.4, issue #1861). The state is `NodeZoom` (scale, limits and the double-tap animation);
// this is the pure policy that turns a requested scale and a focal point into a clamped scale plus
// a scroll offset that keeps the focal point fixed. It also drives the deterministic double-tap
// animation (a fixed time, stepped by the caller's `dt`). No scene mutation happens here, so the
// arithmetic is testable without a window, a device, or a paint pass.
namespace tessera::ui {

// The double-tap toggle: a tap at the neutral scale zooms in to this step (clamped to the
// container's limits), and a tap on a scaled container returns to the neutral scale (1, or the
// floor when `minZoom` is above it). Issue #1861 names no per-element step, so it is a constant;
// a future `zoomStep` prop would replace it.
inline constexpr float kScrollZoomDoubleTapStep = 2.0f;
// Time-scale comparison for "already at this scale": a pinch can land a hair off the neutral, and
// a double tap on it should still be a zoom-in rather than a no-op.
inline constexpr float kScrollZoomToggleEpsilon = 0.001f;
// The deterministic double-tap animation. The frame loop passes `dt`; the same dt sequence
// produces the same scales and offsets. Reduced motion applies the target immediately instead.
inline constexpr float kScrollZoomAnimationSeconds = 0.22f;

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

// The scale a double tap on `node` asks for: the neutral scale (1, clamped into the limits) when
// the container is already scaled in, otherwise the double-tap step clamped into the limits. A
// non-zoomable container answers its current scale, so starting an animation is a no-op.
[[nodiscard]] float double_tap_zoom_target(const Node& node);

// Starts the animated zoom to `target_zoom` about the node-local focus point. Cancels a scroll
// fling anywhere on the target's ancestor chain and a pending smooth move on the target first, so
// the zoom never fights momentum (issue #1861). Returns false when the container is not zoomable
// or the clamped target is already the current scale (an at-the-limit request is a no-op). Under
// reduced motion the target applies immediately and no animation starts.
bool start_scroll_zoom_animation(Node& node, float target_zoom, float focus_x, float focus_y,
                                 bool reduced_motion = false);

// Advances one node's double-tap animation by `dt` seconds. Returns true while it is still
// animating; the final step lands exactly on the requested scale and its anchored offsets, then
// clears the animation. Reduced motion lands it immediately (used when the preference flips
// mid-animation). A node that stopped being zoomable drops the animation.
bool advance_scroll_zoom_animation(Node& node, double dt, bool reduced_motion = false);

// The same for the given nodes only (the zoomable ones among them); used by the frame loop's
// scroll walk. Returns how many are still animating.
std::size_t advance_scroll_zoom_animations(std::span<Node* const> nodes, double dt,
                                           bool reduced_motion = false);

} // namespace tessera::ui
