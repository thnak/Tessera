// SPDX-License-Identifier: MIT

#include "tessera/ui/virtual/virtual_data_source.hpp"
#include "tessera/ui/virtual/windowed_range.hpp"

#include <algorithm>

namespace tessera::ui::virtualization {

static_assert(kWindowedOverscanPx == kDefaultVirtualListOverscanPx);

namespace {

// Extent of the rows before `lo`, less the one gap the parent adds next to the spacer.
float spacer_before(const ItemGeometry& geometry, std::size_t lo) noexcept {
    return lo == 0 ? 0.0f : std::max(geometry.item_offset(lo) - geometry.gap(), 0.0f);
}

// `item_offset(count)` is the total extent, which has no trailing gap, so the rows from `hi` on
// are `total - offset(hi)` and that already excludes the gap next to the spacer.
float spacer_after(const ItemGeometry& geometry, std::size_t hi) noexcept {
    return hi >= geometry.item_count()
               ? 0.0f
               : std::max(geometry.total_extent() - geometry.item_offset(hi), 0.0f);
}

} // namespace

WindowedSpacers windowed_spacers(const ItemGeometry& geometry, ItemGeometry::Range range) noexcept {
    WindowedSpacers out;
    const std::size_t count = geometry.item_count();
    if (count == 0) {
        return out;
    }
    if (range.empty()) {
        // No row to put a gap next to: the single spacer is the whole list.
        const float all = geometry.total_extent();
        out.before = range.first == 0 ? 0.0f : all;
        out.after = range.first == 0 ? all : 0.0f;
        return out;
    }
    out.before = spacer_before(geometry, range.first);
    out.after = spacer_after(geometry, range.last);
    return out;
}

WindowedRange windowed_range(const ItemGeometry& geometry, const WindowedViewport& view) noexcept {
    WindowedRange out;
    const std::size_t count = geometry.item_count();
    if (count == 0 || !(view.viewport > 0.0f)) {
        return out;
    }
    out.valid = true;

    const float overscan = std::max(view.overscan, 0.0f);
    const float begin = view.scroll - overscan - view.origin;
    const float end = view.scroll + view.viewport + overscan - view.origin;
    if (end <= 0.0f) {
        out.range = {0, 0};
    } else if (begin >= geometry.total_extent()) {
        out.range = {count, count};
    } else {
        const float start = std::max(begin, 0.0f);
        out.range = geometry.visible_range(start, end - start);
    }
    const WindowedSpacers spacers = windowed_spacers(geometry, out.range);
    out.before = spacers.before;
    out.after = spacers.after;
    return out;
}

PinnedRange pin_row(ItemGeometry::Range range, std::size_t index, std::size_t item_count,
                    std::size_t max_rows) noexcept {
    PinnedRange out;
    out.range = range;
    if (index >= item_count || (index >= range.first && index < range.last)) {
        return out;
    }
    // An empty range has no edge to stretch from: it becomes the one row.
    const std::size_t first = range.last > range.first ? std::min(range.first, index) : index;
    const std::size_t last = range.last > range.first ? std::max(range.last, index + 1) : index + 1;
    if (last - first > max_rows) {
        return out;
    }
    out.range = {first, last};
    out.pinned = true;
    return out;
}

float windowed_scroll_target(const ItemGeometry& geometry, std::size_t index, float origin,
                             float viewport, float align) noexcept {
    if (index >= geometry.item_count()) {
        return 0.0f;
    }
    const float a = std::clamp(align, 0.0f, 1.0f);
    const float spare = std::max(viewport - geometry.item_main_size(index), 0.0f);
    return std::max(origin + geometry.item_offset(index) - a * spare, 0.0f);
}

} // namespace tessera::ui::virtualization
