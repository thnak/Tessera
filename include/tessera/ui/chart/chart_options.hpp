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
#include "tessera/ui/chart/chart_scatter_layout.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

enum class ChartType : std::uint8_t { Bar, Line, Area, Scatter, Bubble, Pie, Donut };

// One series. A category chart (bar, line, area, pie, donut) reads `data` (the y value per
// category, a non-finite value is a gap); a scatter or bubble chart reads `points` (x, y and an
// optional size z).
struct ChartSeriesSpec {
    std::string name;
    std::vector<double> data;
    std::vector<ChartScatterPoint> points;
};

struct ChartXAxisOptions {
    std::vector<std::string>
        categories;            // names of the category bands; missing names read 1, 2, ...
    std::optional<double> min; // numeric axis (scatter, bubble) bounds
    std::optional<double> max;
    int tick_amount = 6;
    bool show = true;
};

struct ChartYAxisOptions {
    std::optional<double> min; // forced value-axis bounds; unset means a nice scale over the data
    std::optional<double> max;
    int tick_amount = 6;
    bool show = true;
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
};

struct ChartLegendOptions {
    bool show = true;
};

struct ChartDataLabelsOptions {
    bool enabled = false;
};

struct ChartTooltipOptions {
    bool enabled = true;
    bool shared = false;
};

struct ChartGridOptions {
    bool show = true;
};

enum class ChartThemeMode : std::uint8_t { Light, Dark };

struct ChartThemeOptions {
    ChartThemeMode mode = ChartThemeMode::Light;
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
    ChartGridOptions grid;
    ChartThemeOptions theme;
    // Series colors (ApexCharts `colors`); empty uses the palette of the theme mode, and a series
    // beyond the list wraps around.
    std::vector<rendering::path::Rgba8> colors;
    // options.animations: initial draw (bars and scatter marks grow, see options_chart.hpp) and the
    // tween on set_spec. The host's reduced-motion preference is ChartSurface::set_reduced_motion;
    // 'animations.reduced_motion' set here wins too.
    ChartAnimationOptions animations = chart_animations_off();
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
[[nodiscard]] std::vector<ChartDiagnostic> validate_chart_options(const ChartSpec& spec);

[[nodiscard]] bool has_chart_errors(const std::vector<ChartDiagnostic>& diagnostics) noexcept;

} // namespace tessera::ui::chart
