// SPDX-License-Identifier: MIT
//
// Private helpers shared by the options chart translation units (options_chart_scene.cpp: grid,
// axes, bars, scatter; options_chart_style.cpp: bar fills and marks; options_chart_line.cpp: line
// and area; options_chart_animation.cpp). Not installed, not public API.

#pragma once

#include "tessera/ui/chart/chart_scale.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace tessera::ui::chart::detail {

[[nodiscard]] path::PathShape solid(path::Rgba8 color);

// `color` with its opacity multiplied by `factor` (clamped to 0..1), rounded to nearest.
[[nodiscard]] path::Rgba8 with_opacity(path::Rgba8 color, float factor) noexcept;

// A forced bound wins over the nice scale; an inverted pair falls back to the scale.
struct Domain {
    double min = 0.0;
    double max = 1.0;
    std::vector<double> ticks;
};
[[nodiscard]] Domain make_domain(const ChartNiceScale& scale, std::optional<double> lo,
                                 std::optional<double> hi);

[[nodiscard]] float pixel_of(double v, double lo, double hi, float from, float to);

struct Extent {
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    void add(double v) {
        if (std::isfinite(v)) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    }
    [[nodiscard]] bool empty() const {
        return lo > hi;
    }
};

// Gridlines (solid or dashed, optionally striped between the value ticks) and the axis rules.
void grid_and_axes(OptionsChartScene& scene, const ChartSpec& spec, const OptionsChartPalette& pal,
                   bool value_vertical, bool numeric_x);

// One bar to draw: the final scene's bar, or one tweened record of it (opacity below 1 while it
// grows in or out).
struct BarDraw {
    std::size_t series = 0;
    std::size_t category = 0;
    rendering::rhi::Rect rect;
    float opacity = 1.0f;
};

// The shapes of bars under options.fill (solid, gradient bands, pattern) and the bar corner radius,
// in draw order. Fully opaque solid bars of a series share one shape, exactly as the first version
// of the scene built it, so the default options give the same shapes as before. `scene` supplies
// the final bars (which segment of a stack is the last), the plot and the orientation.
[[nodiscard]] std::vector<path::PathShape> make_bar_shapes(const ChartSpec& spec,
                                                           const OptionsChartPalette& pal,
                                                           const OptionsChartScene& scene,
                                                           std::span<const BarDraw> draws);

// The colour of a scatter or bubble mark of `series`: the series colour, a bubble at 80% opacity
// unless options.fill.opacity says otherwise.
[[nodiscard]] path::Rgba8 mark_color(const ChartSpec& spec, const OptionsChartPalette& pal,
                                     std::size_t series);

void append_mark(path::Path& out, const ChartSpec& spec, path::PointF center, float radius);

// Line and area charts: points, area fill, stroke (curve, dash) and markers.
void build_line_chart(OptionsChartScene& scene, const ChartSpec& spec,
                      const OptionsChartPalette& pal);

// Text (options_chart_text.cpp, docs/design/chart-text.md): the colours of titles and labels for a
// theme, the axis labels a built scene implies, and the overlay a laid-out scene needs (legend
// swatch shapes, data label runs).
[[nodiscard]] ChartTextPalette text_palette(const ChartOptions& options,
                                            const OptionsChartPalette& pal);
[[nodiscard]] ChartTextAxes chart_text_axes(const ChartSpec& spec, const OptionsChartScene& scene,
                                            const ChartTextContext& context);
void add_text_overlays(OptionsChartScene& scene, const ChartSpec& spec,
                       const OptionsChartPalette& pal, const ChartTextContext& context,
                       std::uint32_t width, std::uint32_t height);

} // namespace tessera::ui::chart::detail
