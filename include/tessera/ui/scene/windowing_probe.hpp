// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace tessera::ui {

// Why a list that could be windowed realizes every row instead (ADR-087 amendment 1). Windowing
// never fails: each of these is a silent run-time fallback, counted in `perf::Counter`.
enum class WindowingFallback : std::uint8_t {
    None,       // windowing applies
    NotColumn,  // the parent's children do not stack as a gap-separated column
    NoScroller, // no scrolling ancestor, so there is no viewport to window against
    SmallList,  // at or below `ui.windowedListThreshold` (decided by the caller, which has the
                // count)
    NoViewport, // the scroller has no visible extent yet, or a row's layout is still pending
};

// What a windowed list reads from the committed layout: the nearest vertical scroller above (or at)
// the list's parent and where the parent's first child sits in that scroller's content space.
struct WindowingProbe {
    WindowingFallback fallback = WindowingFallback::None;
    Node* scroller = nullptr;
    float scroll = 0.0f;   // the scroller's vertical offset
    float viewport = 0.0f; // its scrollport height
    float origin = 0.0f;   // content-space top of the parent's first child
    float gap = 0.0f;      // measured gap between consecutive children (0 with fewer than two)
};

// Reads the probe from committed boxes. The column test is geometric, not stylistic: every child
// starts where the previous one ends plus one constant gap, which rules out rows, wrapping,
// reversed order and justify-content spreading without reading a computed style (the scene has
// none).
[[nodiscard]] WindowingProbe probe_windowing(Node& list_parent);

// Content-space top of `node` in `scroller` (its world position with the scroller's transform and
// scroll translation undone). Zero when the transform is singular.
[[nodiscard]] float content_top_in(Node& scroller, const Node& node);

// Counts one fallback in `perf::Counter` (None is ignored).
void count_windowing_fallback(WindowingFallback reason) noexcept;

// Moves the scroller's vertical offset by `delta` as an anchoring correction: state-only (no Scroll
// event, Paint|Render damage, clamped to the scrollable range). True when the offset changed.
bool shift_scroll_y(Node& scroller, float delta);

// The node whose box is a row's box. A component instance is a host node with no box of its own
// (zero size at the origin of its parent's content space) around the one node the component
// renders, so a row that is a component is measured and placed through that child.
[[nodiscard]] const Node& row_surface(const Node& row);

// True when `node` or a live descendant holds keyboard focus (`PseudoState::Focus`). A windowed
// list asks it of a row that is about to leave the window, so the focused row stays realized.
[[nodiscard]] bool subtree_holds_focus(const Node& node);

// The text behind one row's `aria-posinset`/`aria-setsize`. A node's aria pairs borrow their value
// text, so the owner of the row keeps this alive (and at a stable address) while the row is in the
// tree: a windowed list holds one per realized slot.
struct RowPositionText {
    std::array<char, 24> pos{};
    std::array<char, 24> size{};
};

// Writes `aria-posinset` (1-based) and `aria-setsize` on a realized row, so the accessibility tree
// reports "row 1203 of 3000" for a row of a windowed list (the same fields a `VirtualList` row
// gets from `collection_semantics`). Idempotent; touches no dirty domain.
void set_row_position(Node& row, RowPositionText& storage, std::size_t pos_in_set,
                      std::size_t set_size);

} // namespace tessera::ui
