// SPDX-License-Identifier: MIT

#include "tessera/ui/virtual/windowed_range.hpp"

#include <algorithm>

namespace tessera::ui::virtualization {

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
    if (out.range.empty()) {
        // No row to put a gap next to: the single spacer is the whole list.
        out.before = out.range.first == 0 ? 0.0f : geometry.total_extent();
        out.after = out.range.first == 0 ? geometry.total_extent() : 0.0f;
        return out;
    }
    out.before = spacer_before(geometry, out.range.first);
    out.after = spacer_after(geometry, out.range.last);
    return out;
}

} // namespace tessera::ui::virtualization
