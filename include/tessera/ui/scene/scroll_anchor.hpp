// SPDX-License-Identifier: MIT

#pragma once

// CSS Scroll Anchoring 1 (`overflow-anchor`, issue #1861): when a scroll container's content above
// the scrollport changes size, the layout apply moves the scroll offset by the anchor's movement so
// the content the user is looking at stays put instead of jumping.
//
// The policy is a pure function of the committed layout, which keeps it deterministic and free of
// clocks or allocation:
//   * The anchor is the first live child (in tree order) that intersects the scrollport - its
//     bottom below the scrollport top and its top above the scrollport bottom - skipping any child
//     that opted out with `overflow-anchor: none`. That is the topmost content still (partly)
//     visible; content entirely below the scrollport is never selected.
//   * The probe records the anchor's visual position (`top - scroll offset`) *before* the layout
//     apply writes the new boxes. After the apply, `apply_scroll_anchor` sets the offset so the
//     same child lands at the same visual position, clamped to the new scroll range.
//
// Anchoring is active only while the container is scrolled (`scroll_y > 0`) and its own
// `overflow-anchor` is `auto` (the initial value): at the top of the range there is no content
// above the viewport to keep stable, which is why browsers suppress it there too.
namespace tessera::ui {

class Node;

struct ScrollAnchor {
    const Node* node = nullptr; // the anchor child; null when anchoring does not apply
    float visual_y = 0.0f;      // its content-space top minus the scroll offset at probe time
};

// The anchor for a container in its current (pre-apply) committed layout, or a null probe.
[[nodiscard]] ScrollAnchor probe_scroll_anchor(const Node& container) noexcept;

// Restores the probed anchor's visual position after the container's children were re-applied.
// A no-op for a null probe; a change marks Paint|Render through `set_scroll_offset`, never Layout.
// Not `noexcept`: the first write to a node's scroll slot may allocate it.
void apply_scroll_anchor(Node& container, const ScrollAnchor& probe);

} // namespace tessera::ui
