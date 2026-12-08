// SPDX-License-Identifier: MIT
//
// The options record of the options-object chart API (docs/design/chart-options-api.md): the C++
// struct form of ApexCharts' `{ chart: { type }, series, xaxis, yaxis, plotOptions, legend,
// dataLabels, tooltip }`. It is plain data (no pointers, no callbacks), so it can be built from
// developer C++ today and lowered from an IR `record` value when the JSX subset accepts an object
// literal for a component prop. `validate_chart_options` is the validation pass: it reports bad
// options as diagnostics with a path and a stable code, and never throws.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_annotations.hpp"
#include "tessera/ui/chart/chart_axis_options.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_empty_state.hpp"
#include "tessera/ui/chart/chart_gradient.hpp"
#include "tessera/ui/chart/chart_pattern.hpp"
#include "tessera/ui/chart/chart_polar_options.hpp"
#include "tessera/ui/chart/chart_responsive.hpp"
#include "tessera/ui/chart/chart_scatter_layout.hpp"
#include "tessera/ui/chart/chart_shape.hpp"
#include "tessera/ui/chart/chart_states.hpp"
#include "tessera/ui/chart/chart_text_options.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

enum class ChartType : std::uint8_t {
    Bar,
    Line,
    Area,
    Scatter,
    Bubble,
    Pie,
    Donut,
    // The polar group (chart_polar.hpp): drawn by PolarChartRaster, read from `options.polar`.
    RadialBar,
    Gauge,
    PolarArea,
    Radar,
    Funnel,
    Pyramid
};

// One series. A category chart (bar, line, area, pie, donut) reads `data` (the y value per
// category, a non-finite value is a gap); a scatter or bubble chart reads `points` (x, y and an
// optional size z).
struct ChartSeriesSpec {
    std::string name;
    std::vector<double> data;
    std::vector<ChartScatterPoint> points;
    // Stable animation identity. Unset (npos) means the series' own index. The interaction
    // controller sets it to the developer's index when it hides a series, so the tween keeps the
    // remaining series' marks (hiding series 0 must not morph series 1 into series 0).
    std::size_t key = static_cast<std::size_t>(-1);
    // Mixed charts (chart-axes-composition.md): the drawn kind of this series (Bar, Line or Area)
    // when it differs from the spec's type, the value axis it reads (0 is options.yaxis, n >= 1 is
    // options.extra_yaxes[n - 1]) and one colour per category that overrides the series colour.
    std::optional<ChartType> type = std::nullopt;
    std::size_t y_axis = 0;
    std::vector<path::Rgba8> point_colors{};
};

struct ChartXAxisOptions {
    std::vector<std::string>
        categories;            // names of the category bands; missing names read 1, 2, ...
    std::optional<double> min; // numeric axis (scatter, bubble) bounds
    std::optional<double> max;
    int tick_amount = 6;
    bool show = true;
    ChartAxisLabelOptions labels; // bottom axis tick labels
    ChartAxisTitleOptions title;
    bool reversed = false; // categories run right to left (also the RTL reading order)
    bool opposite = false; // the axis, its labels and title sit above the plot
    ChartTickPlacement tick_placement = ChartTickPlacement::Between;
    ChartAxisCrosshairOptions crosshair{};
};

struct ChartYAxisOptions {
    std::optional<double> min; // forced value-axis bounds; unset means a nice scale over the data
    std::optional<double> max;
    int tick_amount = 6;
    bool show = true;
    ChartAxisLabelOptions labels; // left axis tick labels
    ChartAxisTitleOptions title;
    ChartAxisScale scale = ChartAxisScale::Linear; // logarithmic axis
    double log_base = 10.0;
    bool reversed = false; // values grow downward
    bool opposite = false; // the axis sits on the right of the plot
    ChartAxisCrosshairOptions crosshair{};
};

enum class ChartStackType : std::uint8_t {
    Normal,
    Full
}; // ApexCharts stackType "normal" and "100"

struct ChartBarOptions {
    bool horizontal = false;
    bool stacked = false;
    ChartStackType stack_type = ChartStackType::Normal;
    float column_width = 70.0f; // percent of a category band the bars use (ApexCharts columnWidth)
    float group_gap = 0.0f;     // fraction of a grouped slot left empty between bars, 0 to 0.95
    // Corner radius of a bar in pixels (borderRadius; 0 is square) and where it applies
    // (borderRadiusApplication "end" or "around"; in a stack, "last" rounds only the outermost
    // segment of each side and "all" every segment).
    float border_radius = 0.0f;
    ChartBarRadiusApplication border_radius_application = ChartBarRadiusApplication::End;
    ChartBarRadiusStacked border_radius_stacked = ChartBarRadiusStacked::Last;
    // plotOptions.bar.distributed: each category takes its own palette colour (every series).
    bool distributed = false;
};

enum class ChartFillType : std::uint8_t { Solid, Gradient, Pattern };

// options.fill. Solid fills with the series colour; Gradient steps the series colour from
// `opacity_from` at the top (or left) edge of the shape to `opacity_to` at the bottom (or right)
// edge, towards `to_color` when set (chart_gradient.hpp says why stepped bands); Pattern hatches
// the shape with `pattern` in the series colour over a faint base of `pattern_background` opacity
// (chart_pattern.hpp). Drawn for bars (all three), and for area (Solid and Gradient). `opacity`
// unset keeps each type's own default: 1 for a bar, 0.8 for a bubble, 0.35 for an area.
struct ChartGradientOptions {
    ChartGradientDirection direction = ChartGradientDirection::Vertical;
    float opacity_from = 0.9f;
    float opacity_to = 0.15f;
    std::optional<path::Rgba8> to_color;
};

struct ChartFillOptions {
    ChartFillType type = ChartFillType::Solid;
    std::optional<float> opacity;
    ChartGradientOptions gradient;
    ChartPatternStyle pattern;
    float pattern_background = 0.18f;
    // Per series (wrapping): the fill colour when it should differ from the stroke colour, and the
    // fill opacity; empty uses the series colour and `opacity`. Drawn by the composed chart.
    std::vector<path::Rgba8> colors{};
    std::vector<float> opacities{};
};

// options.stroke: the line of a line or area chart. `dash_array` is the on/off lengths in pixels
// (at most path::kGpuMaxDashEntries entries, an odd count repeats, empty is solid).
struct ChartStrokeOptions {
    float width = 2.0f;
    ChartCurve curve = ChartCurve::Straight;
    std::vector<float> dash_array;
    path::LineCap cap = path::LineCap::butt;
};

// options.markers: the glyph at each point. `size` is the half extent in pixels (see
// append_marker); a line or area chart draws markers only when size is above 0, a scatter or
// bubble chart always draws its marks and uses only `shape`.
struct ChartMarkerOptions {
    ChartMarkerShape shape = ChartMarkerShape::Circle;
    float size = 0.0f;
};

// legend.onItemClick: what a click on a legend item does. Toggle hides or shows the series (the
// ApexCharts default); None leaves the series alone (the legendClick event still fires).
enum class ChartLegendItemClick : std::uint8_t { Toggle, None };

// One legend entry as the controller hands it to the layout (chart_legend.hpp, apply_legend): the
// full series list including hidden ones, so a hidden series can be shown again.
struct ChartLegendEntry {
    std::string name;
    rendering::path::Rgba8 color;
    bool hidden = false;
};

// Drawn only when the chart has a text backend (OptionsChartConfig::text); a series is an entry
// with its colour swatch and its name ("Series N" when unnamed).
struct ChartLegendOptions {
    bool show = true;
    ChartLegendPosition position = ChartLegendPosition::Bottom;
    float font_size = 12.0f;
    float marker_size = 10.0f; // the square swatch side, in pixels

    ChartLegendItemClick on_item_click = ChartLegendItemClick::Toggle;
    // legend.onItemHover.highlightDataSeries: hovering an item dims the other series.
    bool highlight_on_hover = true;
    // Set by apply_legend, not by the developer: when non-empty the layout draws these entries
    // (hidden ones struck through) instead of one per spec series.
    std::vector<ChartLegendEntry> entries;
};

struct ChartDataLabelsOptions {
    bool enabled = false;
    ChartLabelFormat format;
    float font_size = 11.0f;
    ChartDataLabelPosition position = ChartDataLabelPosition::Auto;
    float offset = 4.0f; // gap between the mark and an outside label, in pixels
};

// tooltip: `shared` lists every series at the pointed x, otherwise the one nearest the pointer;
// `follow_cursor` places the tooltip at the pointer instead of at the data anchor; `fixed` pins it
// at (fixed_x, fixed_y), plot pixels (it wins over follow_cursor). See chart_tooltip.hpp.
struct ChartTooltipOptions {
    bool enabled = true;
    bool shared = false;
    bool follow_cursor = false;
    bool fixed = false;
    float fixed_x = 0.0f;
    float fixed_y = 0.0f;
};

// options.chart.zoom: `type` is the zoomed axis (x, y or xy); `auto_scale` refits the y window to
// the data inside the x window; `min_span` is the narrowest window as a fraction of the full
// domain (so zoom never magnifies past it). See chart_viewport.hpp.
enum class ChartZoomType : std::uint8_t { X, Y, XY };

struct ChartZoomOptions {
    bool enabled = false;
    ChartZoomType type = ChartZoomType::X;
    bool auto_scale = false;
    double min_span = 0.02;
};

// options.chart.selection: a brush window over the x domain (category index range for a category
// chart). `x_min` and `x_max` set the initial window; both unset starts with the whole domain.
struct ChartSelectionOptions {
    bool enabled = false;
    std::optional<double> x_min;
    std::optional<double> x_max;
};

struct ChartGridOptions {
    bool show = true;
    // grid.strokeDashArray: on/off lengths of the grid lines in pixels; empty is solid.
    std::vector<float> stroke_dash_array;
    // Alternate bands between the value ticks tinted, a striped grid (grid.row.colors).
    bool row_stripes = false;
};

enum class ChartThemeMode : std::uint8_t { Light, Dark };

struct ChartThemeOptions {
    ChartThemeMode mode = ChartThemeMode::Light;
    ChartMonochromeOptions monochrome{}; // series as shades of one colour (options.colors wins)
};

// The animation group of a record. Off by default: a chart animates only when its record opts in
// (enabled = true), because an animating chart must be driven (ChartSurface::advance, or the
// ChartSurfaceHost tick) and a static consumer that never advances would otherwise stay on the
// first, collapsed frame. ApexCharts defaults to on; the lowering of the TSX options object sets
// enabled from the author's value. Times are milliseconds. Bound: kMaxChartAnimationMs.
inline constexpr double kMaxChartAnimationMs = 60000.0;
[[nodiscard]] inline ChartAnimationOptions chart_animations_off() {
    ChartAnimationOptions o;
    o.enabled = false;
    return o;
}

struct ChartOptions {
    ChartXAxisOptions xaxis;
    ChartYAxisOptions yaxis;
    ChartBarOptions bar; // plotOptions.bar
    ChartLegendOptions legend;
    ChartDataLabelsOptions data_labels;
    ChartTooltipOptions tooltip;
    ChartZoomOptions zoom;
    ChartSelectionOptions selection;
    ChartGridOptions grid;
    ChartFillOptions fill;
    ChartStrokeOptions stroke;
    ChartMarkerOptions markers;
    ChartThemeOptions theme;
    ChartPolarOptions polar; // radialBar, gauge, polarArea, radar, funnel, pyramid
    ChartTitleOptions title;
    ChartTitleOptions subtitle = {"", ChartTextAlign::Left, 12.0f};
    // Series colors (ApexCharts `colors`); empty uses the palette of the theme mode, and a series
    // beyond the list wraps around.
    std::vector<rendering::path::Rgba8> colors;
    // options.animations: initial draw (bars and scatter marks grow, see options_chart.hpp) and the
    // tween on set_spec. The host's reduced-motion preference is ChartSurface::set_reduced_motion;
    // 'animations.reduced_motion' set here wins too.
    ChartAnimationOptions animations = chart_animations_off();
    // options.states (hover and active filters, dim others), options.annotations, the no-data and
    // loading states, and the responsive rules; see their headers.
    ChartStatesOptions states;
    ChartAnnotations annotations;
    ChartNoDataOptions no_data;
    ChartLoadingOptions loading;
    std::vector<ChartResponsiveRule> responsive;
    // Further value axes (chart-axes-composition.md): axis n >= 1 is extra_yaxes[n - 1], chosen by
    // ChartSeriesSpec::y_axis. Each has its own scale, bounds, labels and title.
    std::vector<ChartYAxisOptions> extra_yaxes{};
    // Area series stack (options.chart.stacked for areas); stack_type Full makes them 100%.
    bool area_stacked = false;
};

// `<Chart type options series />` as one value.
struct ChartSpec {
    ChartType type = ChartType::Bar;
    std::vector<ChartSeriesSpec> series;
    ChartOptions options;
};

enum class ChartDiagnosticSeverity : std::uint8_t { Error, Warning };

struct ChartDiagnostic {
    ChartDiagnosticSeverity severity = ChartDiagnosticSeverity::Error;
    std::string code;    // stable, TESSERA_CHART_*
    std::string path;    // where in the record, e.g. "options.yaxis.tick_amount", "series[1].data"
    std::string message; // one sentence for the developer
};

// The lowercase ApexCharts name ("bar", "donut"), and the reverse; nullopt for an unknown name.
[[nodiscard]] std::string_view chart_type_name(ChartType type) noexcept;
[[nodiscard]] std::optional<ChartType> chart_type_from_name(std::string_view name) noexcept;

// Diagnostics for `spec`, in a deterministic order (series first, then the options by group). A
// spec with no Error diagnostic is drawable; warnings do not stop drawing. Codes:
//   TESSERA_CHART_NO_SERIES          no series
//   TESSERA_CHART_SERIES_DATA        a series lacks the data its type reads (data or points)
//   TESSERA_CHART_SERIES_EXTRA_DATA  a series carries data its type ignores (warning)
//   TESSERA_CHART_CATEGORY_COUNT     more categories than data points, or the reverse (warning)
//   TESSERA_CHART_AXIS_RANGE         a forced min that is not below max, or a non-finite bound
//   TESSERA_CHART_TICK_AMOUNT        tick_amount outside 2..20
//   TESSERA_CHART_BAR_WIDTH          column_width outside 1..100, or group_gap outside 0..0.95
//   TESSERA_CHART_BAR_ON_NON_BAR     plotOptions.bar set on a type that is not a bar (warning)
//   TESSERA_CHART_PIE_SERIES         a pie or donut series with a negative value (warning)
//   TESSERA_CHART_NON_FINITE         a non-finite value in a series, treated as a gap (warning)
//   TESSERA_CHART_ANIMATION          an animations time (speed, delay, gradually_delay,
//   dynamic_speed,
//                                    hover) that is negative, non-finite or over
//                                    kMaxChartAnimationMs
//   TESSERA_CHART_FILL               fill.opacity or a gradient opacity outside 0..1, a pattern
//                                    spacing outside 2..64, a pattern line width or element size
//                                    outside 0.25..32
//   TESSERA_CHART_FILL_IGNORED       a gradient or pattern fill on a type that cannot draw it
//                                    (warning)
//   TESSERA_CHART_STROKE             stroke.width outside 0..32 or not finite, or a dash entry that
//                                    is negative or not finite
//   TESSERA_CHART_DASH_ARRAY         more than 8 dash entries (the rest are dropped), a dash array
//                                    of all zeros, or grid.stroke_dash_array likewise (warning)
//   TESSERA_CHART_MARKER             markers.size outside 0..64 or not finite
//   TESSERA_CHART_BAR_RADIUS         border_radius outside 0..200 or not finite
//   TESSERA_CHART_ZOOM               zoom.min_span outside (0, 1] or not finite
//   TESSERA_CHART_ZOOM_IGNORED       zoom or selection on a pie or donut chart (warning)
//   TESSERA_CHART_SELECTION          selection bounds not finite, or x_min not below x_max
//   TESSERA_CHART_TOOLTIP            tooltip.fixed with a non-finite position
//   TESSERA_CHART_FONT_SIZE          a text font size outside 6..72 pixels or not finite
//   TESSERA_CHART_NUMBER_FORMAT      decimals outside -1..10, an empty or over-long separator
//   TESSERA_CHART_LABEL_ROTATE       labels.rotate outside -90..90 or not finite
//   TESSERA_CHART_LABEL_TRIM         labels.max_length outside 0..1000
//   TESSERA_CHART_LEGEND             legend.marker_size outside 2..32 or not finite
//   TESSERA_CHART_DATA_LABELS        data_labels.offset outside 0..64 or not finite
//   TESSERA_CHART_TEXT_IGNORED       a text option the chart type cannot use (warning)
//   TESSERA_CHART_STATES             a states filter value or dim_others outside 0..1 or not finite
//   TESSERA_CHART_ANNOTATION         a non-finite position, a band or line with a bad width or
//                                    opacity, an image whose pixels do not match its size, or an
//                                    annotation text with a non-finite position
//   TESSERA_CHART_ANNOTATION_COUNT   more than kMaxChartAnnotationsPerKind of one kind (warning:
//                                    the rest are not drawn)
//   TESSERA_CHART_EMPTY_STATE        a no_data or loading font size outside 6..72, or a loading
//                                    period outside 200..10000 ms
//   TESSERA_CHART_RESPONSIVE         a rule with a non-finite or negative max_width, or an
//                                    override outside its range (font_scale 0.5..2, tick amounts
//                                    2..20, marker size 0..64, stroke width 0..32, column width
//                                    1..100)
//   TESSERA_CHART_ANIMATION          also: spring_damping outside 0.1..1 or not finite
//   TESSERA_CHART_NO_SERIES and TESSERA_CHART_SERIES_DATA are warnings instead of errors while
//   options.no_data.enabled or options.loading.enabled is set (the chart draws that state).
[[nodiscard]] std::vector<ChartDiagnostic> validate_chart_options(const ChartSpec& spec);

[[nodiscard]] bool has_chart_errors(const std::vector<ChartDiagnostic>& diagnostics) noexcept;

} // namespace tessera::ui::chart
