// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <optional>
#include <span>

// The overlay scrollbar of a scroll container (docs/specs/interaction-defaults-v1.md section 7.4,
// scroll-and-gestures-v1.md G-07): geometry from the logical content length, and the show / hold /
// fade state. The engine paints the thumb (src/ui/paint/paint_scrollbar.cpp); pointer interaction
// is in the input router. The state is stored in `NodeScroll`; this file is the policy.
namespace tessera::ui {

namespace rhi = tessera::rendering::rhi;

enum class ScrollbarAxis : unsigned char { Vertical, Horizontal };

inline constexpr float kScrollbarThumbWidth = 8.0f;     // visible thumb thickness
inline constexpr float kScrollbarHitWidth = 24.0f;      // pointer hit target across the track
inline constexpr float kScrollbarThinThumbWidth = 4.0f; // `scrollbar-width: thin`
inline constexpr float kScrollbarThinHitWidth = 16.0f;
inline constexpr float kScrollbarMinThumb = 24.0f;    // shortest thumb
inline constexpr float kScrollbarInset = 2.0f;        // gap between the thumb and the box edge
inline constexpr float kScrollbarHold = 0.8f;         // seconds fully shown after the last activity
inline constexpr float kScrollbarFade = 0.15f;        // seconds to fade out
inline constexpr float kScrollbarPageFraction = 0.9f; // a track click moves this share of a page

// Thumb thickness and hit-target width of a node's `scrollbar-width` (`none` has neither: 0).
[[nodiscard]] float scrollbar_thumb_width(const Node& node);
[[nodiscard]] float scrollbar_hit_width(const Node& node);

// The thumb and the track's hit target of one axis, in the node's border-box space (origin at the
// node's top-left), or nullopt when that axis has nothing to scroll (not scrollable, or the content
// fits). Thumb length is `viewport^2 / content` clamped to [kScrollbarMinThumb, viewport], so it
// follows the logical content length a virtualized list reports, not its realized rows.
struct ScrollbarGeometry {
    rhi::Rect thumb;
    rhi::Rect track_hit;
};
[[nodiscard]] std::optional<ScrollbarGeometry> scrollbar_geometry(const Node& node,
                                                                  ScrollbarAxis axis);

// True when either axis has a scrollbar.
[[nodiscard]] bool has_scrollbar(const Node& node);

// Shows the thumb at full opacity and restarts the hold countdown. A node with nothing to scroll is
// left alone. Called by every user-driven scroll and by pointer movement over the container.
void reveal_scrollbar(Node& node);

// Pins the thumb (the pointer is over the track or dragging it) or releases it; releasing restarts
// the hold countdown.
void hold_scrollbar(Node& node, bool held);

// A track click: moves `node` one page (kScrollbarPageFraction of the scrollport) toward
// `direction`
// (-1 up or left, +1 down or right) on `axis`. `smooth` eases there with the wheel's constants,
// otherwise the offset jumps. Returns true when something moved or started moving.
bool scroll_scrollbar_page(Node& node, ScrollbarAxis axis, int direction, bool smooth);

// Steps the hold countdown and the fade by `dt` seconds. Returns true while the thumb is still
// shown or fading (the frame loop stays awake); reduced motion hides it with no fade.
bool advance_scrollbar(Node& node, double dt, bool reduced_motion = false);
// The same for every node of the subtree; returns how many are still active.
std::size_t advance_scrollbars(Node& root, double dt, bool reduced_motion = false);

// What the shown thumbs of a subtree need next, so the frame loop wakes for exactly that and no
// more (interaction-defaults-v1 section 7.4): a fading thumb needs a frame per tick, one still in
// its hold needs a wake at the end of the hold (a timer, not a frame), and one the pointer holds
// needs nothing until the pointer moves.
struct ScrollbarActivity {
    std::size_t fading = 0;  // visible and counting down the fade: tick every frame
    std::size_t holding = 0; // fully shown, hold running: one wake at `next_hold`
    std::size_t pinned = 0;  // held by the pointer: no frame and no wake
    float next_hold = 0.0f;  // seconds until the earliest hold ends (valid when holding > 0)

    [[nodiscard]] std::size_t active() const {
        return fading + holding + pinned;
    }
};
// Steps every node of the subtree by `dt` and reports what is left to do.
ScrollbarActivity advance_scrollbars_activity(Node& root, double dt, bool reduced_motion = false);
// The same for the given nodes only.
ScrollbarActivity advance_scrollbars_activity(std::span<Node* const> nodes, double dt,
                                              bool reduced_motion = false);

} // namespace tessera::ui
