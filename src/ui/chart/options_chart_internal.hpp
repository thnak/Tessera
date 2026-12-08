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
    // Hover or selection filter: positive lightens, negative darkens (chart_apply_tint). A tinted
    // bar is drawn as its own shape.
    float tint = 0.0f;
    // A colour that replaces the series colour (per-point and fill colours of a composed chart).
    path::Rgba8 color{0, 0, 0, 255};
    bool has_color = false;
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

// The stroke of a line or area chart: `curve` with the width, cap and dash pattern of `stroke`.
[[nodiscard]] path::PathShape make_line_shape(const ChartStrokeOptions& stroke, path::Rgba8 color,
                                              std::span<const path::PathSegment> curve);

// Line and area charts: points, area fill, stroke (curve, dash) and markers.
void build_line_chart(OptionsChartScene& scene, const ChartSpec& spec,
                      const OptionsChartPalette& pal);

// One line or area series as shapes: the area fill, the stroke and the markers, of `points` (one
// per category, a NaN y is a gap). `reveal` (0..1) draws only the left part of the series, up to
// that fraction of the points' x span (the initial draw); `opacity` scales every colour (a dimmed
// series). reveal 1 and opacity 1 give exactly the shapes of the static scene.
void append_line_series(std::vector<path::PathShape>& out, const ChartSpec& spec, path::Rgba8 base,
                        std::span<const path::PointF> points, float baseline_y, float reveal,
                        float opacity);

// The held states of one frame (options_chart_animation.cpp): the strongest hover emphasis among
// the records and its series, plus the selection and highlight views.
struct StyleCtx {
    const ChartSpec& spec;
    const OptionsChartStateView& view;
    float hover_strength = 0.0f;
    std::optional<std::size_t> hover_series;
};
[[nodiscard]] StyleCtx make_style_ctx(const ChartSpec& spec, const OptionsChartStateView& view,
                                      std::span<const ChartTweenRecord> records);
// The opacity factor a record takes from the states (1 when none applies; the record's own opacity
// is not included) and its colour tint.
[[nodiscard]] float state_opacity(const StyleCtx& ctx, const ChartTweenRecord& record);
[[nodiscard]] float state_tint(const StyleCtx& ctx, const ChartTweenRecord& record);

// A line or area frame (options_chart_line_anim.cpp): `shapes` already holds the static grid,
// axes and bands.
[[nodiscard]] std::vector<path::PathShape> line_frame(std::vector<path::PathShape> shapes,
                                                      const ChartSpec& spec,
                                                      const OptionsChartScene& scene,
                                                      std::span<const ChartTweenRecord> records,
                                                      float reveal, const StyleCtx& style);

// The no-data and loading frames (options_chart_empty.cpp): the axis rules, the skeleton while
// loading, and the centred message. `pulse` is chart_loading_pulse.
struct EmptyStateDraw {
    std::vector<path::PathShape> shapes;
    std::vector<ChartTextRun> runs;
};
[[nodiscard]] EmptyStateDraw build_empty_state(const ChartSpec& spec, std::uint32_t width,
                                               std::uint32_t height, const ChartTextContext* text,
                                               bool loading, float pulse);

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
