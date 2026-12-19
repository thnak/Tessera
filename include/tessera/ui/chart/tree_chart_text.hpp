// SPDX-License-Identifier: MIT
//
// Node labels of the TreeChart (docs/design/chart-companion-types.md section 3) as chart text runs.
// The scene component carries real subtrees, so its text is the user's own; this unit is for a
// chart drawn into a retained raster (an exported image, a Wasm preview, a golden): it places one
// label per shown node, centred in the node's box under the view transform, cut to the box with an
// ellipsis, and skips nodes outside the viewport or too small to read. Pure geometry over the
// layout rects (layout_tree, or TreeChart::current_rect for a tween frame) and the item labels
// (TreeChartItem::label).

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

struct TreeTextOptions {
    // The view transform of TreeChartView: content point p is at p * scale + (tx, ty) in view
    // pixels. Font size, padding and positions all follow it, times ChartTextContext::scale.
    float tx = 0.0f;
    float ty = 0.0f;
    float scale = 1.0f;
    // The viewport in view pixels; a node entirely outside it gets no run. 0 disables the cull.
    float viewport_width = 0.0f;
    float viewport_height = 0.0f;
    float font_size = 13.0f;
    float padding = 8.0f; // each side, content pixels
    float min_px = 6.0f;  // device pixels: smaller text is not drawn
};

// One run per node with a non-empty label that is shown (`visible` empty means all) and readable.
// `rects` and `labels` have one entry per node (a shorter `labels` leaves the rest unlabelled).
[[nodiscard]] std::vector<ChartTextRun>
tree_text_runs(std::span<const rendering::rhi::Rect> rects, std::span<const std::uint8_t> visible,
               std::span<const std::string_view> labels, const TreeTextOptions& options,
               const ChartTextContext& context, const ChartTextPalette& palette);

// The readout of a node: its label, its depth (root is level 1) and its child count.
[[nodiscard]] std::vector<std::string> tree_node_lines(std::string_view label, std::uint32_t level,
                                                       std::size_t children);

} // namespace tessera::ui::chart
