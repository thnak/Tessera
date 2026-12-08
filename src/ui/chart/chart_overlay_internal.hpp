// SPDX-License-Identifier: MIT
//
// Private helpers shared by chart_overlay.cpp and chart_overlay_tooltip.cpp. Not installed.

#pragma once

#include "tessera/ui/chart/chart_overlay.hpp"

namespace tessera::ui::chart::detail {

inline constexpr float kResetPx = 11.0f; // reset button font size at scale 1
inline constexpr float kTooltipPx = 12.0f;

struct OverlayTheme {
    bool dark = false;
    rendering::path::Rgba8 text;
    rendering::path::Rgba8 muted;
    rendering::path::Rgba8 surface; // tooltip and button background
    rendering::path::Rgba8 border;
    rendering::path::Rgba8 accent;
    rendering::path::Rgba8 shadow;
};

[[nodiscard]] OverlayTheme overlay_theme(const ChartOptions& options);

// A rounded rectangle filled with `color`.
[[nodiscard]] rendering::path::PathShape filled(rendering::path::Rgba8 color,
                                                const rendering::rhi::Rect& rect, float radius);

// The tooltip box (shadow, border, surface), its title and one line per entry. Sets
// out.tooltip_box. Needs a text backend.
void tooltip_box(ChartOverlayDraw& out, const ChartTooltip& tip, const ChartTextContext& text,
                 const OverlayTheme& theme, float width, float height);

// The tags of an enabled axis crosshair (xaxis.crosshair, yaxis.crosshair): the category or x value
// below the plot and the value at the pointer beside it. Needs a text backend.
void axis_crosshair_tags(ChartOverlayDraw& out, const ChartSpec& spec,
                         const OptionsChartScene& scene, const ChartTooltip& tip,
                         const ChartTextContext& text, const OverlayTheme& theme, float width,
                         float height);

} // namespace tessera::ui::chart::detail
