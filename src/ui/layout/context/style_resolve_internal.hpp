// SPDX-License-Identifier: MIT
//
// The edge-mapping half of style_resolve.cpp: physical/logical collapse, declared source values,
// borders and the scrollbar gutter. Internal to the formatting-context layer.

#pragma once

#include "context/style_resolve.hpp"
#include "length_types.hpp"

namespace tessera::ui::layout::ctx::resolve_detail {

struct PhysicalEdges {
    Length left;
    Length top;
    Length right;
    Length bottom;
};

// Collapses physical left/right plus logical inline-start/end the way the old engine's Style
// resolves them against `direction` (the layout_style.cpp mapping writes both sets of edges). Edge
// indexes: 0 top, 1 right, 2 bottom, 3 left, 4 inline-start, 5 inline-end.
[[nodiscard]] PhysicalEdges collapse_edges(const Length edges[6], bool rtl,
                                           bool auto_defined) noexcept;

// One edge's declared value as layout_style.cpp / layout_block_fill.cpp read it: only when the
// style holds the property itself, so a registry default is not mistaken for an authored one.
[[nodiscard]] ContentsForwarding::MarginEdge declared_margin(const style::ComputedStyle& computed,
                                                             style::PropertyId id,
                                                             const LayoutViewport& viewport);

[[nodiscard]] Length margin_edge_length(const ContentsForwarding::MarginEdge& edge);

[[nodiscard]] float border_physical(const style::ComputedStyle& computed, const char* width_name,
                                    const char* style_name, const LayoutViewport& viewport);

[[nodiscard]] float inline_border_width(const style::ComputedStyle& computed,
                                        const char* logical_width, const char* logical_style,
                                        const char* physical_width, const char* physical_style,
                                        const LayoutViewport& viewport);

void apply_scrollbar_gutter(const style::ComputedStyle& computed, const LayoutViewport& viewport,
                            bool rtl, PhysicalEdges& padding);

// `border-spacing`'s two axis lengths, resolved with the element viewport exactly as the
// old table engine resolves the typed aggregate. A table has no gap properties, so the
// resolver stores the result in the style's `row-gap`/`column-gap` slots (ADR-143 slice 6).
void read_border_spacing(const style::ComputedStyle& computed, const LayoutViewport& viewport,
                         Length& x, Length& y);

} // namespace tessera::ui::layout::ctx::resolve_detail
