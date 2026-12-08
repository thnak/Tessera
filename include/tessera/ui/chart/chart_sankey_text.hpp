// SPDX-License-Identifier: MIT
//
// Text of the SankeyChart (docs/design/chart-companion-types.md section 5): node labels and the
// hover readout, as chart text runs over the raster of chart_sankey_draw.hpp. Pure: the same layout
// gives the same runs.
//
// A label sits beside its node, vertically centred: to the right for a node in the left half of
// the layout width, to the left for one in the right half; when it would leave the raster on that
// side it flips, and when neither side has room it is cut with an ellipsis. In one column a label
// that would touch the previous kept one (by vertical position) is dropped, so a thin node does not
// stack its text on its neighbour. The label is the node's label, or its id when that is empty,
// followed by the node's value when show_values is set.

#pragma once

#include "tessera/ui/chart/chart_sankey.hpp"
#include "tessera/ui/chart/chart_sankey_draw.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <string>
#include <vector>

namespace tessera::ui::chart {

struct SankeyTextOptions {
    float width = 0.0f; // the raster width the labels must stay inside
    float font_size = 11.0f;
    float gap = 6.0f; // between a node and its label
    bool show_values = false;
    ChartNumberFormat value_format;
};

[[nodiscard]] std::vector<ChartTextRun> sankey_text_runs(const SankeyLayout& layout,
                                                         const SankeyTextOptions& options,
                                                         const ChartTextContext& context,
                                                         const ChartTextPalette& palette);

// The readout of what is hovered: for a node its label, in and out values; for a link "source ->
// target", the value and its share of the source's outflow. Empty for no hit or an index out of
// range.
[[nodiscard]] std::vector<std::string> sankey_tooltip_lines(const SankeyLayout& layout,
                                                            SankeyHit hit,
                                                            const ChartNumberFormat& format = {});

} // namespace tessera::ui::chart
