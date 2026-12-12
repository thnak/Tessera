// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>

// CSS Scroll Snap bound to the scroll controller (issue #1308, docs/specs/scroll-and-gestures-v1.md
// section 3.2). The style sync records, per node, the resolved `scroll-snap-type` /
// `scroll-padding-*` of a snap container and the `scroll-snap-align` / `scroll-margin-*` /
// `scroll-snap-stop` of a snap area; the controller asks for the snap target when a drag or fling
// comes to rest, and for the next position in the direction of travel when a wheel or keyboard
// gesture settles. `scroll-margin-*` / `scroll-padding-*` are additionally recorded for every node,
// snap participant or not, because `scroll_into_view` honours them too.
//
// The records live in a thread-local side table keyed by node, not in `Node`: only the few nodes
// that declare snap pay for it, and a plain node costs no byte (the node and footprint ledgers do
// not move). The scene destroys and steps on one thread, like the scroll registry beside it.
namespace tessera::ui {

enum class SnapAxis : std::uint8_t { None, X, Y, Both };
enum class SnapStrictness : std::uint8_t { Proximity, Mandatory };
enum class SnapAlign : std::uint8_t { None, Start, Center, End };

// A px length, or a percentage when `percent` (resolved when a target is computed: scroll-padding
// against the scrollport extent on its axis, scroll-margin against the snap area's own extent).
struct SnapLength {
    float value = 0.0f;
    bool percent = false;
    [[nodiscard]] friend bool operator==(const SnapLength&, const SnapLength&) = default;
};

struct SnapInsets {
    SnapLength top;
    SnapLength right;
    SnapLength bottom;
    SnapLength left;
    [[nodiscard]] friend bool operator==(const SnapInsets&, const SnapInsets&) = default;
};

struct SnapContainer {
    SnapAxis axis = SnapAxis::None;
    SnapStrictness strictness = SnapStrictness::Proximity;
    SnapInsets padding; // `scroll-padding`; `auto` is zero
    [[nodiscard]] friend bool operator==(const SnapContainer&, const SnapContainer&) = default;
};

struct SnapArea {
    SnapAlign x = SnapAlign::None; // the inline value of `scroll-snap-align`
    SnapAlign y = SnapAlign::None; // the block value
    SnapInsets margin;             // `scroll-margin`
    bool stop_always = false;      // `scroll-snap-stop: always`
    [[nodiscard]] friend bool operator==(const SnapArea&, const SnapArea&) = default;
};

namespace scroll_snap {

// Record (or, for an axis of `None` / both aligns `None`, erase) a node's snap role. Returns true
// when the stored record changed. Setting the default on a node that has none stores nothing.
bool set_container(Node& node, const SnapContainer& container);
bool set_area(Node& node, const SnapArea& area);

[[nodiscard]] const SnapContainer* container(const Node& node) noexcept;
[[nodiscard]] const SnapArea* area(const Node& node) noexcept;

// `scroll-margin-*` / `scroll-padding-*` recorded independently of snap participation, so
// `scroll_into_view` reads them for any node (CSSOM View applies them to `scrollIntoView`).
// Returns true when the stored record changed; an all-zero record stores nothing.
bool set_scroll_margin(Node& node, const SnapInsets& margin);
bool set_scroll_padding(Node& node, const SnapInsets& padding);
[[nodiscard]] const SnapInsets* scroll_margin(const Node& node) noexcept;
[[nodiscard]] const SnapInsets* scroll_padding(const Node& node) noexcept;

// A `SnapLength` in px against `basis` (the percentage reference; callers pass the scrollport
// extent on the axis, which is what both `scroll-padding` and `scroll-margin` percentages resolve
// against).
[[nodiscard]] float resolve_inset(const SnapLength& length, float basis) noexcept;

// With a proximity container, an area farther than this share of the scrollport from the resting
// offset is not snapped to (CSS leaves the distance to the UA).
inline constexpr float kProximityRatio = 0.25f;

// The offset a scroll container at rest at (x, y) settles on: the nearest snap position of its
// snap areas on each snapping axis, clamped to the scroll range (an axis with no area in reach
// keeps its value). Areas are the descendants that declare a `scroll-snap-align`, not looking
// inside a nested scroll container. Returns true when the target differs from (x, y).
// `scroll-snap-stop` is not consulted here (it only matters for a gesture that crosses several
// areas); `settle_directional` honours it. `scroll-margin` percentages resolve against the snap
// area's own extent, as the pre-existing snap path has always done.
bool target(const Node& node, float x, float y, float& out_x, float& out_y);

// Starts the eased move of `container` to its snap target when it has one and is not there.
// Reduced motion is handled where the move is stepped (advance_scroll_animation jumps). Returns
// true when a move started.
bool settle(Node& node);

// Records one applied wheel/keyboard step of `node` (logical px, already converted) so a later
// `settle_directional` knows the direction of travel. `base_x`/`base_y` are the offset the step was
// measured from (the current offset, or the in-flight smooth target), used as the gesture origin
// when this is the first step or a direction reversal.
void note_gesture_step(Node& node, float dx, float dy, float base_x, float base_y);

// Drops any recorded step for `node` (a gesture that was interrupted before it settled).
void forget_gesture(Node& node) noexcept;

// Directional settle after a wheel or keyboard gesture (CSS Scroll Snap section 4: snap after the
// scroll settles). Per snapping axis with a recorded step this gesture:
//   * offset not on a snap position: the nearest snap position in the direction of the last step;
//   * offset on a snap position: stay unless the gesture overshot that position by at least half
//     the distance to the following position, in which case go to the following one.
// `scroll-snap-stop: always` caps the result at the first such position past the gesture origin, so
// one gesture never skips it. Proximity reach applies as in `target`. Starts the eased move and
// returns true when the target differs from the current offset; clears the gesture record.
bool settle_directional(Node& node);

// Called by the Node destructor through the scroll registry.
void forget(const Node* node) noexcept;

// How many nodes carry a snap record on this thread (tests).
[[nodiscard]] std::size_t size() noexcept;

} // namespace scroll_snap
} // namespace tessera::ui
