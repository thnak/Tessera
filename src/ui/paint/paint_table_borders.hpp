// SPDX-License-Identifier: MIT
//
// Collapsed table borders (CSS 2.1 17.6.2, docs/design/table-layout.md section 4). With
// `border-collapse: collapse` the table and its cells do not paint their own borders: the table
// resolves every conflict between facing borders and paints the winners once, after its cells.

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

namespace tessera::ui::paint::detail {

// True for a table or a cell whose computed `border-collapse` is `collapse`: the nodes that give
// their borders to the table's resolved grid lines.
[[nodiscard]] bool collapses_borders(const style::ComputedStyle& style);

// True for the table itself: the node that paints the resolved lines.
[[nodiscard]] bool is_collapsed_table(const style::ComputedStyle& style);

// Paints the resolved borders of the table `node` (painted at `rect`) over its cells. A border
// wins by width, then by style (double, solid, dashed, dotted, ridge, outset, groove, inset), then
// cell before table, then the earlier cell; a border another one covers entirely is not painted.
void paint_collapsed_table_borders(const Node& node, const style::ComputedStyle& table_style,
                                   StyleProvider& styles, const rhi::Rect& rect, float opacity,
                                   float device_scale, PaintSink& sink, PaintStats& stats);

} // namespace tessera::ui::paint::detail
