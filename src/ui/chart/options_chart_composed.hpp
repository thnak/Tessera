// SPDX-License-Identifier: MIT
//
// Private helpers of the composed (mixed) options chart: the scene builder
// (options_chart_composed.cpp), the shapes and animation records
// (options_chart_composed_shapes.cpp) and the axis text (options_chart_composed_text.cpp). See
// docs/design/chart-axes-composition.md. Not installed.

#pragma once

#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_axis_tween.hpp"
#include "tessera/ui/chart/chart_composed.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <optional>
#include <span>
#include <vector>

namespace tessera::ui::chart::detail {

// The axis on the left is the first one that is not opposite; every other axis sits on the right of
// the plot (several stack outward). Horizontal bars have one axis, along the bottom.
[[nodiscard]] bool axis_on_right(const ChartSpec& spec, std::size_t axis) noexcept;
[[nodiscard]] std::optional<std::size_t> left_axis(const ChartSpec& spec) noexcept;

// Series colour for strokes and markers, the colour a bar or area fills with (options.fill.colors),
// the fill opacity of the series (options.fill.opacities, 1 when unset) and the colour of one
// point or bar (point_colors, then distributed).
[[nodiscard]] path::Rgba8 composed_stroke_color(const ChartSpec& spec,
                                                const OptionsChartPalette& pal, std::size_t series);
[[nodiscard]] path::Rgba8 composed_fill_color(const ChartSpec& spec, const OptionsChartPalette& pal,
                                              std::size_t series);
[[nodiscard]] float composed_fill_opacity(const ChartSpec& spec, std::size_t series);
[[nodiscard]] path::Rgba8 composed_point_color(const ChartSpec& spec,
                                               const OptionsChartPalette& pal, std::size_t series,
                                               std::size_t category);

// Fills `scene` (whose plot is set) for a composed spec: the axes, the grid and axis rules, the
// bars and the line and area points, then the shapes.
void build_composed_chart(OptionsChartScene& scene, const ChartSpec& spec,
                          const OptionsChartPalette& pal);

// The geometry the content shapes are drawn from: the static scene's, or one animation frame's.
struct ComposedGeometry {
    std::vector<BarDraw> bars;
    std::vector<std::vector<path::PointF>> points; // per series; a NaN y is a gap
    std::vector<std::vector<float>> marker_radius; // per series and point; 0 draws no glyph
};

// Gridlines, row stripes and axis rules for `axes` (the scene's, or a tween's in-between ones).
[[nodiscard]] std::vector<path::PathShape> composed_grid_shapes(const ChartSpec& spec,
                                                                const OptionsChartPalette& pal,
                                                                const OptionsChartScene& scene,
                                                                std::span<const ChartAxis> axes);
// Areas under bars under lines and markers.
[[nodiscard]] std::vector<path::PathShape>
composed_content_shapes(const ChartSpec& spec, const OptionsChartPalette& pal,
                        const OptionsChartScene& scene, const ComposedGeometry& geometry);
[[nodiscard]] ComposedGeometry composed_static_geometry(const ChartSpec& spec,
                                                        const OptionsChartScene& scene);

// Tween records: a bar is a rect, a line or area point is a centre, a y and the marker radius. The
// key is options_chart_key(series slot, category); the raster remaps slots to series identities.
[[nodiscard]] std::vector<ChartTweenRecord> composed_records(const ChartSpec& spec,
                                                             const OptionsChartScene& scene);
[[nodiscard]] ChartTweenBaseline composed_baseline(const OptionsChartScene& scene);
// One animation frame: the grid (of `axes` when not empty), then the content of `records`.
[[nodiscard]] std::vector<path::PathShape>
composed_animated_shapes(const ChartSpec& spec, const OptionsChartScene& scene,
                         std::span<const ChartTweenRecord> records,
                         std::span<const ChartAxis> axes);

// Text. The axes of the layout (category labels on the bottom, the left axis' ticks on the left),
// the spec the layout reads (the left axis' options in yaxis, the bottom labels hidden when the x
// axis is opposite), the runs of the right and top axes added after the layout, and the label runs
// moved to an in-between axis during a rescale tween.
[[nodiscard]] ChartTextAxes composed_text_axes(const ChartSpec& spec,
                                               const OptionsChartScene& scene,
                                               const ChartTextContext& context);
[[nodiscard]] ChartSpec composed_layout_spec(const ChartSpec& spec);
void composed_text_post_layout(OptionsChartScene& scene, const ChartSpec& spec,
                               const OptionsChartPalette& pal, const ChartTextContext& context,
                               std::uint32_t width, std::uint32_t height);
[[nodiscard]] std::vector<ChartTextRun> composed_moved_runs(const OptionsChartScene& scene,
                                                            std::span<const ChartAxis> axes);

// The y pixel (vertical) or x pixel (horizontal bars) of `value` on axis `axis`.
[[nodiscard]] float composed_value_pixel(const OptionsChartScene& scene, const ChartAxis& axis,
                                         double value) noexcept;

// The label of a tick: the axis' own format, with the digits the tick set needs.
[[nodiscard]] std::string composed_tick_label(const ChartAxis& axis,
                                              const ChartYAxisOptions& options, double tick,
                                              int decimals);
[[nodiscard]] int composed_tick_decimals(const ChartAxis& axis);

} // namespace tessera::ui::chart::detail
