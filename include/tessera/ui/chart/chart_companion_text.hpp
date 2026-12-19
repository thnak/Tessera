// SPDX-License-Identifier: MIT
//
// Shared text units of the companion charts (docs/design/chart-companion-types.md): StockChart,
// GanttChart, TreeChart and SankeyChart draw their labels through the chart text facility
// (chart_text.hpp), and this header holds what the four have in common.
//
//  - ChartTextOverlay: the runs a raster composites over its image after the shapes.
//  - companion_text_palette: the text and muted colours of a light or dark chart.
//  - chart_time_label and the date helpers: locale-free, zone-aware labels for the ticks the time
//    model produces (chart_time_axis.hpp). English month names, fixed digit order; locale formats
//    wait for the locale work (#1084).
//  - chart_text_fit: a run cut to a pixel width, ending in an ellipsis.
//  - layout_companion_tooltip: a readout (a few lines of text) placed next to an anchor inside
//    bounds, as a box plus runs. The host may instead feed the same lines to the Tooltip overlay.
//
// Pure functions: no clock, no locale, no allocation beyond the results.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/time_zone.hpp"
#include "tessera/ui/chart/chart_text.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_time_axis.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

// Runs to composite over a retained raster after its shapes. Not owning: the backend and the runs
// must outlive the call. A null backend or no runs draws nothing.
struct ChartTextOverlay {
    const ChartTextBackend* backend = nullptr;
    std::span<const ChartTextRun> runs;
};

// Equal for equal runs (text, position, size, anchor, rotation, colour); a retained raster uses it
// to know whether its text changed.
[[nodiscard]] std::uint64_t chart_text_runs_hash(std::span<const ChartTextRun> runs) noexcept;

// text and muted of a light (dark = false) or dark chart; series is left empty.
[[nodiscard]] ChartTextPalette companion_text_palette(bool dark);

// "Jan" to "Dec" for 1 to 12; an empty view for anything else.
[[nodiscard]] std::string_view chart_month_name(int month) noexcept;

// The tick label of `t` in `zone` for a step of `unit`: "2026" (year, decade), "Q3 2026", "Sep
// 2026" (month), "Sep 5" (week, day, and an hour tick at local midnight), "14:30" (hour, minute),
// "14:30:05" (second), "14:30:05.123" (millisecond), "14:30:05.123456" (microsecond). Empty when
// the zone cannot place the instant.
[[nodiscard]] std::string chart_time_label(tessera::time::Instant t,
                                           const tessera::time::TimeZone& zone, ChartTimeUnit unit);

// "2026-09-05" and "2026-09-05 14:30" in the zone; empty when the zone cannot place the instant.
[[nodiscard]] std::string chart_date_text(tessera::time::Instant t,
                                          const tessera::time::TimeZone& zone);
[[nodiscard]] std::string chart_date_time_text(tessera::time::Instant t,
                                               const tessera::time::TimeZone& zone);

// `text` when it fits `max_width` pixels at `px`, else its longest prefix that fits with an
// ellipsis; empty when not even "..." fits.
[[nodiscard]] std::string chart_text_fit(const ChartTextBackend& backend, const std::string& text,
                                         float px, float max_width);

struct CompanionTooltip {
    bool visible = false; // false when there are no lines or no backend
    rendering::rhi::Rect box;
    rendering::path::Rgba8 background;
    rendering::path::Rgba8 border;
    std::vector<ChartTextRun> runs; // the first line in the text colour, the others muted
};

// The readout for `lines` (the first is the title) beside `anchor`: to its right when it fits in
// `bounds`, else to its left, clamped into the bounds. Sizes scale with context.scale.
[[nodiscard]] CompanionTooltip
layout_companion_tooltip(std::span<const std::string> lines, rendering::path::PointF anchor,
                         const rendering::rhi::Rect& bounds, const ChartTextContext& context,
                         const ChartTextPalette& palette, bool dark, float font_size = 11.0f);

} // namespace tessera::ui::chart
