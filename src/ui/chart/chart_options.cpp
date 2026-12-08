// SPDX-License-Identifier: MIT

#include "tessera/rendering/path/gpu_path_scene.hpp"
#include "tessera/ui/chart/chart_composed.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_polar.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace tessera::ui::chart {
namespace {

constexpr std::array<std::pair<ChartType, std::string_view>, 13> kTypeNames{{
    {ChartType::Bar, "bar"},
    {ChartType::Line, "line"},
    {ChartType::Area, "area"},
    {ChartType::Scatter, "scatter"},
    {ChartType::Bubble, "bubble"},
    {ChartType::Pie, "pie"},
    {ChartType::Donut, "donut"},
    {ChartType::RadialBar, "radialBar"},
    {ChartType::Gauge, "gauge"},
    {ChartType::PolarArea, "polarArea"},
    {ChartType::Radar, "radar"},
    {ChartType::Funnel, "funnel"},
    {ChartType::Pyramid, "pyramid"},
}};

bool reads_points(ChartType type) noexcept {
    return type == ChartType::Scatter || type == ChartType::Bubble;
}

class Sink {
public:
    void error(std::string code, std::string path, std::string message) {
        out.push_back(
            {ChartDiagnosticSeverity::Error, std::move(code), std::move(path), std::move(message)});
    }
    void warning(std::string code, std::string path, std::string message) {
        out.push_back({ChartDiagnosticSeverity::Warning, std::move(code), std::move(path),
                       std::move(message)});
    }
    std::vector<ChartDiagnostic> out;
};

void check_series(const ChartSpec& spec, Sink& sink) {
    if (spec.series.empty()) {
        sink.error("TESSERA_CHART_NO_SERIES", "series", "a chart needs at least one series");
        return;
    }
    const bool points = reads_points(spec.type);
    std::size_t longest = 0;
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        const ChartSeriesSpec& series = spec.series[s];
        const std::string at = std::format("series[{}]", s);
        const std::string needed = points ? "points" : "data";
        if ((points ? series.points.empty() : series.data.empty())) {
            sink.error("TESSERA_CHART_SERIES_DATA", at + "." + needed,
                       std::format("a {} chart reads {} and this series has none",
                                   chart_type_name(spec.type), needed));
        }
        if (points ? !series.data.empty() : !series.points.empty()) {
            sink.warning("TESSERA_CHART_SERIES_EXTRA_DATA", at + "." + (points ? "data" : "points"),
                         std::format("a {} chart ignores this field", chart_type_name(spec.type)));
        }
        longest = std::max(longest, series.data.size());
        const bool non_finite =
            std::ranges::any_of(series.data, [](double v) { return !std::isfinite(v); }) ||
            std::ranges::any_of(series.points, [](const ChartScatterPoint& p) {
                return !std::isfinite(p.x) || !std::isfinite(p.y);
            });
        if (non_finite) {
            sink.warning("TESSERA_CHART_NON_FINITE", at, "a non-finite value is drawn as a gap");
        }
        const bool negative = std::ranges::any_of(series.data, [](double v) { return v < 0.0; });
        if (negative && (spec.type == ChartType::Pie || spec.type == ChartType::Donut)) {
            sink.warning("TESSERA_CHART_PIE_SERIES", at + ".data",
                         "a negative value counts as zero in a pie or donut");
        }
    }
    const std::size_t categories = spec.options.xaxis.categories.size();
    if (!points && categories != 0 && longest != 0 && categories != longest) {
        sink.warning("TESSERA_CHART_CATEGORY_COUNT", "options.xaxis.categories",
                     std::format("{} categories for at most {} data points", categories, longest));
    }
}

void check_axis(const std::optional<double>& lo, const std::optional<double>& hi, int ticks,
                const std::string& path, Sink& sink) {
    for (const auto* bound : {&lo, &hi}) {
        if (bound->has_value() && !std::isfinite(**bound)) {
            sink.error("TESSERA_CHART_AXIS_RANGE", path, "an axis bound must be finite");
            return;
        }
    }
    if (lo.has_value() && hi.has_value() && !(*lo < *hi)) {
        sink.error("TESSERA_CHART_AXIS_RANGE", path, "min must be below max");
    }
    if (ticks < 2 || ticks > 20) {
        sink.error("TESSERA_CHART_TICK_AMOUNT", path + ".tick_amount",
                   "tick_amount must be between 2 and 20");
    }
}

void check_time(double ms, const char* field, Sink& sink) {
    if (!std::isfinite(ms) || ms < 0.0 || ms > kMaxChartAnimationMs) {
        sink.error("TESSERA_CHART_ANIMATION", std::string("options.animations.") + field,
                   std::format("an animation time is milliseconds between 0 and {:g}",
                               kMaxChartAnimationMs));
    }
}

void check_animations(const ChartAnimationOptions& a, Sink& sink) {
    check_time(a.speed_ms, "speed_ms", sink);
    check_time(a.delay_ms, "delay_ms", sink);
    check_time(a.gradually_delay_ms, "gradually_delay_ms", sink);
    check_time(a.dynamic_speed_ms, "dynamic_speed_ms", sink);
    check_time(a.hover_ms, "hover_ms", sink);
}

bool unit_range(float v) noexcept {
    return std::isfinite(v) && v >= 0.0f && v <= 1.0f;
}

void check_dash(const std::vector<float>& dash, const std::string& path, Sink& sink) {
    for (std::size_t i = 0; i < dash.size(); ++i) {
        if (!std::isfinite(dash[i]) || dash[i] < 0.0f) {
            sink.error("TESSERA_CHART_STROKE", std::format("{}[{}]", path, i),
                       "a dash entry is a length in pixels, finite and not negative");
            return;
        }
    }
    if (dash.size() > path::kGpuMaxDashEntries) {
        sink.warning("TESSERA_CHART_DASH_ARRAY", path,
                     std::format("at most {} dash entries are used", path::kGpuMaxDashEntries));
    } else if (!dash.empty() && std::ranges::all_of(dash, [](float v) { return v == 0.0f; })) {
        sink.warning("TESSERA_CHART_DASH_ARRAY", path, "an all-zero dash array draws solid");
    }
}

void check_styles(const ChartSpec& spec, Sink& sink) {
    const ChartOptions& o = spec.options;
    const ChartFillOptions& f = o.fill;
    if (f.opacity.has_value() && !unit_range(*f.opacity)) {
        sink.error("TESSERA_CHART_FILL", "options.fill.opacity", "opacity is between 0 and 1");
    }
    if (!unit_range(f.gradient.opacity_from) || !unit_range(f.gradient.opacity_to)) {
        sink.error("TESSERA_CHART_FILL", "options.fill.gradient",
                   "a gradient opacity is between 0 and 1");
    }
    if (!unit_range(f.pattern_background)) {
        sink.error("TESSERA_CHART_FILL", "options.fill.pattern_background",
                   "the pattern background opacity is between 0 and 1");
    }
    if (!(std::isfinite(f.pattern.spacing) && f.pattern.spacing >= kMinPatternSpacing &&
          f.pattern.spacing <= kMaxPatternSpacing)) {
        sink.error("TESSERA_CHART_FILL", "options.fill.pattern.spacing",
                   std::format("pattern spacing is between {:g} and {:g} pixels",
                               kMinPatternSpacing, kMaxPatternSpacing));
    }
    if (!(std::isfinite(f.pattern.line_width) && f.pattern.line_width >= 0.25f &&
          f.pattern.line_width <= 32.0f)) {
        sink.error("TESSERA_CHART_FILL", "options.fill.pattern.line_width",
                   "pattern line_width is between 0.25 and 32 pixels");
    }
    if (!(std::isfinite(f.pattern.element_size) && f.pattern.element_size >= 0.0f &&
          f.pattern.element_size <= 32.0f)) {
        sink.error("TESSERA_CHART_FILL", "options.fill.pattern.element_size",
                   "pattern element_size is between 0 and 32 pixels (0 is half the spacing)");
    }
    const bool bar = spec.type == ChartType::Bar || chart_has_kind(spec, ChartSeriesKind::Bar);
    const bool area = spec.type == ChartType::Area || chart_has_kind(spec, ChartSeriesKind::Area);
    if (!is_polar_type(spec.type) && ((f.type == ChartFillType::Pattern && !bar) ||
                                      (f.type == ChartFillType::Gradient && !bar && !area))) {
        sink.warning("TESSERA_CHART_FILL_IGNORED", "options.fill.type",
                     std::format("a {} chart does not draw this fill type; it is drawn solid",
                                 chart_type_name(spec.type)));
    }
    if (!(std::isfinite(o.stroke.width) && o.stroke.width >= 0.0f && o.stroke.width <= 32.0f)) {
        sink.error("TESSERA_CHART_STROKE", "options.stroke.width",
                   "stroke width is between 0 and 32 pixels");
    }
    check_dash(o.stroke.dash_array, "options.stroke.dash_array", sink);
    check_dash(o.grid.stroke_dash_array, "options.grid.stroke_dash_array", sink);
    if (!(std::isfinite(o.markers.size) && o.markers.size >= 0.0f && o.markers.size <= 64.0f)) {
        sink.error("TESSERA_CHART_MARKER", "options.markers.size",
                   "marker size is between 0 and 64 pixels");
    }
    if (!(std::isfinite(o.bar.border_radius) && o.bar.border_radius >= 0.0f &&
          o.bar.border_radius <= 200.0f)) {
        sink.error("TESSERA_CHART_BAR_RADIUS", "options.plotOptions.bar.border_radius",
                   "border_radius is between 0 and 200 pixels");
    }
}

// options.zoom, options.selection and the tooltip placement (chart_viewport.hpp, chart_brush.hpp,
// chart_tooltip.hpp).
void check_interaction(const ChartSpec& spec, Sink& sink) {
    const ChartOptions& o = spec.options;
    const bool polar =
        spec.type == ChartType::Pie || spec.type == ChartType::Donut || is_polar_type(spec.type);
    if (!(std::isfinite(o.zoom.min_span) && o.zoom.min_span > 0.0 && o.zoom.min_span <= 1.0)) {
        sink.error("TESSERA_CHART_ZOOM", "options.chart.zoom.min_span",
                   "zoom min_span is a fraction of the domain in (0, 1]");
    }
    if (polar && (o.zoom.enabled || o.selection.enabled)) {
        sink.warning("TESSERA_CHART_ZOOM_IGNORED", "options.chart.zoom",
                     "zoom and selection do not apply to a pie, donut or polar chart");
    }
    const auto& sel = o.selection;
    const bool lo_bad = sel.x_min && !std::isfinite(*sel.x_min);
    const bool hi_bad = sel.x_max && !std::isfinite(*sel.x_max);
    if (lo_bad || hi_bad || (sel.x_min && sel.x_max && !(*sel.x_min < *sel.x_max))) {
        sink.error("TESSERA_CHART_SELECTION", "options.chart.selection",
                   "selection x_min and x_max are finite and x_min is below x_max");
    }
    if (o.tooltip.fixed &&
        !(std::isfinite(o.tooltip.fixed_x) && std::isfinite(o.tooltip.fixed_y))) {
        sink.error("TESSERA_CHART_TOOLTIP", "options.tooltip.fixed", "fixed position is finite");
    }
}

void check_font(float size, const char* path, Sink& sink) {
    if (!(std::isfinite(size) && size >= 6.0f && size <= 72.0f)) {
        sink.error("TESSERA_CHART_FONT_SIZE", path, "a font size is between 6 and 72 pixels");
    }
}

void check_number_format(const ChartNumberFormat& f, const std::string& path, Sink& sink) {
    if (f.decimals < -1 || f.decimals > 10) {
        sink.error("TESSERA_CHART_NUMBER_FORMAT", path + ".decimals",
                   "decimals is -1 (automatic) or 0 to 10");
    }
    if (f.decimal_separator.empty() || f.decimal_separator.size() > 8 ||
        f.thousands_separator.size() > 8) {
        sink.error("TESSERA_CHART_NUMBER_FORMAT", path + ".decimal_separator",
                   "the decimal separator is 1 to 8 bytes and the thousands separator at most 8");
    }
}

void check_axis_labels(const ChartAxisLabelOptions& l, const std::string& path, bool bottom,
                       Sink& sink) {
    check_font(l.font_size, (path + ".font_size").c_str(), sink);
    check_number_format(l.format.number, path + ".format", sink);
    if (!(std::isfinite(l.rotate) && l.rotate >= -90.0f && l.rotate <= 90.0f)) {
        sink.error("TESSERA_CHART_LABEL_ROTATE", path + ".rotate",
                   "rotate is degrees between -90 and 90");
    } else if (l.rotate != 0.0f && !bottom) {
        sink.warning("TESSERA_CHART_TEXT_IGNORED", path + ".rotate",
                     "only the bottom axis rotates its labels");
    }
    if (l.max_length < 0 || l.max_length > 1000) {
        sink.error("TESSERA_CHART_LABEL_TRIM", path + ".max_length",
                   "max_length is 0 (no limit) to 1000 characters");
    }
}

// Text options (docs/design/chart-text.md): sizes, formats, rotation, legend and data labels.
void check_text(const ChartSpec& spec, Sink& sink) {
    const ChartOptions& o = spec.options;
    check_axis_labels(o.xaxis.labels, "options.xaxis.labels", true, sink);
    check_axis_labels(o.yaxis.labels, "options.yaxis.labels", false, sink);
    check_font(o.xaxis.title.font_size, "options.xaxis.title.font_size", sink);
    check_font(o.yaxis.title.font_size, "options.yaxis.title.font_size", sink);
    check_font(o.title.font_size, "options.title.font_size", sink);
    check_font(o.subtitle.font_size, "options.subtitle.font_size", sink);
    check_font(o.legend.font_size, "options.legend.font_size", sink);
    check_font(o.data_labels.font_size, "options.data_labels.font_size", sink);
    check_number_format(o.data_labels.format.number, "options.data_labels.format", sink);
    if (!(std::isfinite(o.legend.marker_size) && o.legend.marker_size >= 2.0f &&
          o.legend.marker_size <= 32.0f)) {
        sink.error("TESSERA_CHART_LEGEND", "options.legend.marker_size",
                   "the legend marker size is between 2 and 32 pixels");
    }
    if (!(std::isfinite(o.data_labels.offset) && o.data_labels.offset >= 0.0f &&
          o.data_labels.offset <= 64.0f)) {
        sink.error("TESSERA_CHART_DATA_LABELS", "options.data_labels.offset",
                   "the data label offset is between 0 and 64 pixels");
    }
    if (o.data_labels.enabled && (spec.type == ChartType::Pie || spec.type == ChartType::Donut)) {
        sink.warning("TESSERA_CHART_TEXT_IGNORED", "options.data_labels.enabled",
                     "pie and donut labels are drawn by their own surface (issue #1128)");
    }
}

} // namespace

std::string_view chart_type_name(ChartType type) noexcept {
    for (const auto& [value, name] : kTypeNames) {
        if (value == type) {
            return name;
        }
    }
    return "bar";
}

std::optional<ChartType> chart_type_from_name(std::string_view name) noexcept {
    for (const auto& [value, text] : kTypeNames) {
        if (text == name) {
            return value;
        }
    }
    return std::nullopt;
}

namespace detail {
// chart_options_extra.cpp: states, annotations, empty states, responsive rules, spring.
void check_extra_options(const ChartSpec& spec, std::vector<ChartDiagnostic>& out);
} // namespace detail

std::vector<ChartDiagnostic> validate_chart_options(const ChartSpec& spec) {
    Sink sink;
    check_series(spec, sink);
    const ChartOptions& o = spec.options;
    check_axis(o.xaxis.min, o.xaxis.max, o.xaxis.tick_amount, "options.xaxis", sink);
    check_axis(o.yaxis.min, o.yaxis.max, o.yaxis.tick_amount, "options.yaxis", sink);
    const bool bar_options_set = o.bar.horizontal || o.bar.stacked;
    if (bar_options_set && spec.type != ChartType::Bar &&
        !((spec.type == ChartType::Line || spec.type == ChartType::Area) &&
          chart_has_kind(spec, ChartSeriesKind::Bar))) {
        sink.warning(
            "TESSERA_CHART_BAR_ON_NON_BAR", "options.plotOptions.bar",
            std::format("plotOptions.bar is ignored by a {} chart", chart_type_name(spec.type)));
    }
    if (!(o.bar.column_width >= 1.0f && o.bar.column_width <= 100.0f)) {
        sink.error("TESSERA_CHART_BAR_WIDTH", "options.plotOptions.bar.column_width",
                   "column_width is a percent between 1 and 100");
    }
    if (!(o.bar.group_gap >= 0.0f && o.bar.group_gap <= 0.95f)) {
        sink.error("TESSERA_CHART_BAR_WIDTH", "options.plotOptions.bar.group_gap",
                   "group_gap is a fraction between 0 and 0.95");
    }
    check_animations(o.animations, sink);
    check_styles(spec, sink);
    check_interaction(spec, sink);
    check_text(spec, sink);
    validate_polar_options(spec, sink.out);
    detail::check_extra_options(spec, sink.out);
    validate_chart_composition(spec, sink.out);
    return std::move(sink.out);
}

bool has_chart_errors(const std::vector<ChartDiagnostic>& diagnostics) noexcept {
    return std::ranges::any_of(diagnostics, [](const ChartDiagnostic& d) {
        return d.severity == ChartDiagnosticSeverity::Error;
    });
}

} // namespace tessera::ui::chart
