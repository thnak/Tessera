// SPDX-License-Identifier: MIT
//
// Paints only the children of a wide parent that can reach the cull rectangle (see
// include/tessera/ui/scene/wide_children.hpp). A table body with 3,000 rows used to read every row
// every frame just to cull it; the parent's vertical index finds the visible window by binary
// search, and its dirty list adds the rows that still owe the paint cache a visit.
//
// The result is the one a full walk would produce. A child outside the window is clean, rendered,
// bounded, unrotated and unstacked (the index is only built for such children), so the walk would
// have reached `may_skip_subtree` for it and counted it as a culled subtree; this counts the same.

#pragma once

#include "paint_frame.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/z_order.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace tessera::ui::paint::detail {

// One device pixel of slack on each side: the window is computed from the parent's content-space
// extents and the full walk from the matrix product, which can differ in the last float bit.
inline constexpr float kWindowSlack = 1.0f;

// Paints the window, the dirty children and the pinned ones in child order through
// `paint_child(const Node&)`.
// Returns false, having painted nothing, when the fast path does not apply: the caller then walks
// every child.
template<typename PaintChild>
bool paint_children_windowed(const Node& parent, const PaintContext& context, const PassState& pass,
                             bool interpolated, const rhi::Mat3& painted_world, PaintStats& stats,
                             PaintChild&& paint_child) {
    // Everything that makes a skipped child differ from a culled one: a per-node view override or
    // interpolated frame, the promotion policy observing every node, text spans, and a cull
    // rectangle to test against.
    if (pass.cull == nullptr || pass.promotion != nullptr || interpolated ||
        context.view != nullptr || parent.paint_data().has_value()) {
        return false;
    }
    const float* m = painted_world.m;
    if (m[0] != 1.0f || m[1] != 0.0f || m[3] != 0.0f || m[4] != 1.0f) {
        return false; // the window is a vertical interval in the parent's space
    }
    (void)parent.subtree_paint_bounds(); // fills the vertical index when it is stale
    WideChildren wide;
    const auto& children = parent.live_children();
    if (!parent.wide_children(wide) || !wide.has_y_index() ||
        wide.y_min.size() != children.size()) {
        return false;
    }
    const rhi::Rect& cull = *pass.cull;
    const float low = cull.y - m[5] - kWindowSlack;
    const float high = cull.bottom() - m[5] + kWindowSlack;
    if (!std::isfinite(low) || !std::isfinite(high)) {
        return false;
    }
    const std::size_t first = static_cast<std::size_t>(
        std::upper_bound(wide.y_max.begin(), wide.y_max.end(), low) - wide.y_max.begin());
    std::size_t last = static_cast<std::size_t>(
        std::lower_bound(wide.y_min.begin(), wide.y_min.end(), high) - wide.y_min.begin());
    last = std::max(last, first);

    // Three ascending cursors: the window, the dirty list and the pinned list. Each step takes the
    // smallest position among them and advances every cursor that sits on it.
    std::size_t painted = 0;
    std::size_t window = first;
    std::size_t next_dirty = 0;
    std::size_t next_pinned = 0;
    constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    for (;;) {
        const std::size_t from_window = window < last ? window : kNone;
        const std::size_t from_dirty =
            next_dirty < wide.dirty.size() ? wide.dirty[next_dirty] : kNone;
        const std::size_t from_pinned =
            next_pinned < wide.pinned.size() ? wide.pinned[next_pinned] : kNone;
        const std::size_t position = std::min({from_window, from_dirty, from_pinned});
        if (position == kNone) {
            break;
        }
        window += from_window == position ? 1 : 0;
        next_dirty += from_dirty == position ? 1 : 0;
        next_pinned += from_pinned == position ? 1 : 0;
        if (position < children.size()) {
            paint_child(*children[position]);
            ++painted;
        }
    }
    const std::size_t skipped = children.size() - painted;
    stats.culled_nodes += skipped;
    stats.culled_subtrees += skipped;
    return true;
}

// Inline-span children of a Text node are painted as attributed runs by the parent, never as their
// own nodes (issue #229; elements-basic.md section 2.1).
inline bool is_inline_span_child(const Node& parent, const Node& child) {
    const auto& data = parent.paint_data();
    return data && data->kind == PaintKind::Text && data->has_span(child.id());
}

// A Text with inline spans paints their runs itself, so a change on a span node alone (a focus
// ring, `:hover`) makes the parent's recorded ops stale.
inline bool needs_record(const Node& node) {
    const auto& data = node.paint_data();
    return node.dirty() != Dirty::Clean ||
           (data && !data->spans().empty() && node.subtree_dirty() != Dirty::Clean);
}

// Paints the children in stacking order. A wide parent with a vertical index visits only the
// children that can reach the cull rectangle; every other parent walks all of them, inline-span
// children excluded.
template<typename PaintChild>
void paint_children(const Node& node, const PaintContext& context, const PassState& pass,
                    bool interpolated, const rhi::Mat3& painted_world, PaintStats& stats,
                    PaintChild&& paint_child) {
    if (paint_children_windowed(node, context, pass, interpolated, painted_world, stats,
                                paint_child)) {
        return;
    }
    for_each_by_z(node.live_children(), false, [&](const Node& child) {
        if (!is_inline_span_child(node, child)) {
            paint_child(child);
        }
        return false;
    });
}

} // namespace tessera::ui::paint::detail
