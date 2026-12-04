// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/virtual/item_geometry.hpp"

#include <cstddef>

namespace tessera::ui::virtualization {

// A list at or below this many items realizes every row: a window saves nothing there. The first
// window of a list is also this large, so something is on screen to measure before any layout.
inline constexpr std::size_t kWindowedListThreshold = 64;
inline constexpr std::size_t kWindowedInitialRows = 16;
// Realized on each side of the viewport; the same distance a VirtualList uses (static_assert in
// windowed_range.cpp keeps them equal).
inline constexpr float kWindowedOverscanPx = 200.0f;

// What a windowed list sees of its scroller (ADR-087 amendment 1). All values are main-axis
// pixels in the scroller's content space, read from the committed layout.
struct WindowedViewport {
    float scroll = 0.0f;   // the scroller's offset
    float viewport = 0.0f; // the scroller's visible extent
    float origin = 0.0f;   // content-space start of the list parent's first item slot
    float overscan = 0.0f; // extra extent realized on both sides
};

// The realized slice of a long list and the two spacers that stand in for the rest.
//
// The parent is a flex column with gap g. The spacer before the range is placed ahead of row
// `range.first` and the one after it behind row `range.last - 1`; the parent's own gap separates a
// spacer from its neighbouring row, so a spacer is one gap shorter than the rows it replaces:
//   before = sum(h[i] + g for i < lo) - g          (0 when lo == 0)
//   after  = sum(h[i] + g for i >= hi) - g         (0 when hi == n)
// and row `lo` lands where the unwindowed list would put it.
struct WindowedRange {
    ItemGeometry::Range range{};
    float before = 0.0f;
    float after = 0.0f;
    // False when the viewport has no extent or the list is empty: the caller realizes everything
    // (or nothing) instead of windowing, there is nothing to derive a range from.
    bool valid = false;

    [[nodiscard]] bool operator==(const WindowedRange& other) const noexcept {
        return range.first == other.range.first && range.last == other.range.last &&
               before == other.before && after == other.after && valid == other.valid;
    }
};

struct WindowedSpacers {
    float before = 0.0f;
    float after = 0.0f;
};

// The two spacer extents for an already chosen range (the range a generated `apply_list` realizes,
// which is not always the one `windowed_range` just computed). An empty or full range has no spacer
// on the side it does not leave.
[[nodiscard]] WindowedSpacers windowed_spacers(const ItemGeometry& geometry,
                                               ItemGeometry::Range range) noexcept;

// Pure: the same geometry and viewport give the same range. A window that lies wholly before the
// list yields the empty range at 0, one wholly after it the empty range at `item_count`; one
// spacer then carries the whole list (no gap to subtract), which keeps the parent's extent.
[[nodiscard]] WindowedRange windowed_range(const ItemGeometry& geometry,
                                           const WindowedViewport& view) noexcept;

// The most rows a pin may add to a window. A focused (or requested) row farther from the window
// than this is released rather than realizing everything in between: the range is contiguous, and a
// row thousands of positions away is not worth thousands of nodes.
inline constexpr std::size_t kWindowedPinMaxRows = 128;

// `range` stretched to include row `index` (ADR-087 amendment 1, slice 4e: focus pin and
// `ensure_realized`). Unchanged when the row is inside, out of the list, or the stretched range
// would exceed `max_rows` rows; `pinned` tells which.
struct PinnedRange {
    ItemGeometry::Range range{};
    bool pinned = false;
};
[[nodiscard]] PinnedRange pin_row(ItemGeometry::Range range, std::size_t index,
                                  std::size_t item_count,
                                  std::size_t max_rows = kWindowedPinMaxRows) noexcept;

// The scroller offset that puts row `index` at `align` of the viewport (0 top, 1 bottom, clamped),
// read from the geometry, so it works for a row that is not realized. `origin` is the content-space
// start of the first item slot. Zero for an index past the list.
[[nodiscard]] float windowed_scroll_target(const ItemGeometry& geometry, std::size_t index,
                                           float origin, float viewport, float align) noexcept;

} // namespace tessera::ui::virtualization
