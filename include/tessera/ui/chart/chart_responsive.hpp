// SPDX-License-Identifier: MIT
//
// Responsive rules of an options chart (options.responsive, docs/design/chart-responsive.md):
// the ApexCharts `responsive: [{ breakpoint, options }]` list, expressed as overrides of the few
// options that must change on a small chart (hide the legend, drop data labels, fewer ticks)
// rather than a second full options branch.
//
// A rule matches the width of the chart itself (container-query semantics, not the window): either
// `max_width` (the chart is at most that many logical pixels wide) or `size_class` (the chart
// width falls in that responsive::SizeClass bucket, the same 600 / 840 dp thresholds the
// stylesheet's breakpoint tokens and useBreakpoint() use). A rule with neither never matches.
// Matching rules apply in author order, later ones winning, over the base options. The resolution
// runs when the chart is built or resized, never per frame, so a chart that crosses a breakpoint
// switches layout once (the raster is rebuilt, the tween keeps matching items by key).
//
// @media mapping: a stylesheet written `@container chart (max-width: 599px)` and a rule with
// size_class Compact describe the same bucket; a stylesheet that wants the window rather than the
// chart passes the window width to resolve_chart_responsive itself.

#pragma once

#include "tessera/ui/chart/chart_text_options.hpp"
#include "tessera/ui/responsive/size_class.hpp"

#include <optional>
#include <vector>

namespace tessera::ui::chart {

struct ChartSpec;

// The options a rule may change. Unset fields leave the base value alone.
struct ChartResponsiveOverride {
    std::optional<bool> legend_show;
    std::optional<ChartLegendPosition> legend_position;
    std::optional<bool> data_labels_enabled;
    std::optional<bool> title_show; // false clears the title and the subtitle
    std::optional<bool> x_labels_show;
    std::optional<bool> y_labels_show;
    std::optional<bool> x_title_show; // false clears both axis titles
    std::optional<int> x_tick_amount;
    std::optional<int> y_tick_amount;
    std::optional<float> font_scale; // multiplies every font size of the options, 0.5..2
    std::optional<float> marker_size;
    std::optional<float> stroke_width;
    std::optional<float> column_width; // plotOptions.bar.column_width, percent
    std::optional<bool> grid_show;
};

struct ChartResponsiveRule {
    float max_width = 0.0f; // logical pixels; 0 is unset
    std::optional<responsive::SizeClass> size_class;
    ChartResponsiveOverride apply;
};

// True when `rule` matches a chart `logical_width` wide. A non-finite or negative width matches
// nothing by max_width and is Compact for size_class (the unmeasured chart is the narrow one).
[[nodiscard]] bool chart_responsive_matches(const ChartResponsiveRule& rule,
                                            double logical_width) noexcept;

// `spec` with every matching rule applied. Idempotent: resolving a resolved spec changes nothing.
[[nodiscard]] ChartSpec resolve_chart_responsive(const ChartSpec& spec, double logical_width);

} // namespace tessera::ui::chart
