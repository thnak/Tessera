// SPDX-License-Identifier: MIT
//
// The bridge from the typed `options`, `series` and `type` props of `Chart.tsx` to a `ChartSpec`
// (ADR-103, docs/design/chart-options-api.md). The TSX types (`ChartOptionsRec`, `ChartSeriesRec`,
// ...) lower to aggregates the generated code declares in the project's namespace; this header
// reads them by member name, so it names no generated type and links to nothing generated. A
// member the TSX type does not have is a compile error at the call, which is what keeps the TSX
// types and this mapping in step (the `codegen_chart_record` test builds it against the real
// `Chart.tsx`).
//
// The mapping is total and never throws: an omitted member keeps the C++ default of
// `ChartOptions`, and a name or colour that does not parse is a `TESSERA_CHART_RECORD_VALUE`
// diagnostic (Error for the chart `type`, Warning for the rest, the member keeps its default).
// Nothing allocates beyond the vectors of the spec itself, and nothing is read from a clock or a
// locale.

#pragma once

#include "tessera/ui/chart/chart_options.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

// The spec plus what the mapping could not accept. `diagnostics` carry the record path
// ("options.bar.stackType") and are in member order, so the list is deterministic.
struct ChartRecordResult {
    ChartSpec spec;
    std::vector<ChartDiagnostic> diagnostics;
};

// "#RGB", "#RRGGBB" or "#RRGGBBAA" (a leading '#' is required, hex digits in either case).
[[nodiscard]] std::optional<rendering::path::Rgba8>
chart_color_from_text(std::string_view text) noexcept;

// The lowercase ApexCharts-style names of the choices a record carries as a string; nullopt for an
// unknown name.
[[nodiscard]] std::optional<ChartStackType>
chart_stack_type_from_name(std::string_view name) noexcept;
[[nodiscard]] std::optional<ChartCurve> chart_curve_from_name(std::string_view name) noexcept;
[[nodiscard]] std::optional<ChartMarkerShape>
chart_marker_shape_from_name(std::string_view name) noexcept;
[[nodiscard]] std::optional<ChartLegendPosition>
chart_legend_position_from_name(std::string_view name) noexcept;
[[nodiscard]] std::optional<ChartFillType>
chart_fill_type_from_name(std::string_view name) noexcept;
[[nodiscard]] std::optional<ChartThemeMode>
chart_theme_mode_from_name(std::string_view name) noexcept;
[[nodiscard]] std::optional<ChartTextAlign>
chart_text_align_from_name(std::string_view name) noexcept;

namespace record_detail {

// Where the mapping reports a bad value.
class Sink {
public:
    explicit Sink(std::vector<ChartDiagnostic>& out)
        : out_(out) {}
    void bad_name(std::string_view path, std::string_view what, std::string_view value,
                  ChartDiagnosticSeverity severity = ChartDiagnosticSeverity::Warning) {
        out_.push_back(
            ChartDiagnostic{severity, "TESSERA_CHART_RECORD_VALUE", std::string(path),
                            "unknown " + std::string(what) + " `" + std::string(value) + "`"});
    }

private:
    std::vector<ChartDiagnostic>& out_;
};

// The value type a target holds: an optional C++ member converts to its contents explicitly.
template<class T> struct RecordValue {
    using type = T;
};
template<class T> struct RecordValue<std::optional<T>> {
    using type = T;
};

// `to = *from` when the record member is set (an optional member of the generated aggregate).
template<class From, class To> void set(const std::optional<From>& from, To& to) {
    if (from.has_value()) {
        to = static_cast<typename RecordValue<To>::type>(*from);
    }
}

// A choice written as a string: `parse(name)` yields the enum, a bad name is reported.
template<class Parse, class To>
void set_named(const std::optional<std::string>& from, To& to, Parse parse, Sink& sink,
               std::string_view path, std::string_view what) {
    if (!from.has_value()) {
        return;
    }
    if (const auto value = parse(*from)) {
        to = *value;
    } else {
        sink.bad_name(path, what, *from);
    }
}

template<class List> void set_floats(const std::optional<List>& from, std::vector<float>& to) {
    if (!from.has_value()) {
        return;
    }
    to.clear();
    to.reserve(from->size());
    for (const auto value : *from) {
        to.push_back(static_cast<float>(value)); // the record carries doubles
    }
}

template<class Axis, class Target> void set_axis(const std::optional<Axis>& from, Target& to) {
    if (!from.has_value()) {
        return;
    }
    set(from->show, to.show);
    set(from->min, to.min);
    set(from->max, to.max);
    set(from->tickAmount, to.tick_amount);
    set(from->title, to.title.text);
}

} // namespace record_detail

// `type` is the `type` prop ("bar" when empty); `options` the `options` prop (the generated
// aggregate, or the value of its optional wrapper's contents is passed directly); `series` the
// `series` prop. A series with `points` is read as scatter or bubble data, one with `data` as
// category data, and both may be present.
template<class Options, class SeriesList>
[[nodiscard]] ChartRecordResult
chart_spec_from_records(std::string_view type, const Options& options, const SeriesList& series) {
    using namespace record_detail;
    ChartRecordResult result;
    Sink sink(result.diagnostics);
    ChartSpec& spec = result.spec;
    ChartOptions& out = spec.options;

    if (!type.empty()) {
        if (const auto parsed = chart_type_from_name(type)) {
            spec.type = *parsed;
        } else {
            sink.bad_name("type", "chart type", type, ChartDiagnosticSeverity::Error);
        }
    }

    spec.series.reserve(series.size());
    for (const auto& item : series) {
        ChartSeriesSpec s;
        s.name = item.name;
        if (item.data.has_value()) {
            s.data.assign(item.data->begin(), item.data->end());
        }
        if (item.points.has_value()) {
            s.points.reserve(item.points->size());
            for (const auto& point : *item.points) {
                ChartScatterPoint p;
                p.x = point.x;
                p.y = point.y;
                if (point.z.has_value()) {
                    p.z = *point.z;
                }
                s.points.push_back(p);
            }
        }
        spec.series.push_back(std::move(s));
    }

    set_axis(options.yaxis, out.yaxis);
    set_axis(options.xaxis, out.xaxis);
    if (options.xaxis.has_value() && options.xaxis->categories.has_value()) {
        out.xaxis.categories.assign(options.xaxis->categories->begin(),
                                    options.xaxis->categories->end());
    }
    if (options.bar.has_value()) {
        const auto& in = *options.bar;
        set(in.horizontal, out.bar.horizontal);
        set(in.stacked, out.bar.stacked);
        set_named(in.stackType, out.bar.stack_type, chart_stack_type_from_name, sink,
                  "options.bar.stackType", "stack type");
        set(in.columnWidth, out.bar.column_width);
        set(in.groupGap, out.bar.group_gap);
        set(in.borderRadius, out.bar.border_radius);
    }
    if (options.legend.has_value()) {
        const auto& in = *options.legend;
        set(in.show, out.legend.show);
        set_named(in.position, out.legend.position, chart_legend_position_from_name, sink,
                  "options.legend.position", "legend position");
    }
    if (options.dataLabels.has_value()) {
        set(options.dataLabels->enabled, out.data_labels.enabled);
    }
    if (options.tooltip.has_value()) {
        const auto& in = *options.tooltip;
        set(in.enabled, out.tooltip.enabled);
        set(in.shared, out.tooltip.shared);
        set(in.followCursor, out.tooltip.follow_cursor);
    }
    if (options.grid.has_value()) {
        const auto& in = *options.grid;
        set(in.show, out.grid.show);
        set_floats(in.strokeDashArray, out.grid.stroke_dash_array);
        set(in.rowStripes, out.grid.row_stripes);
    }
    if (options.stroke.has_value()) {
        const auto& in = *options.stroke;
        set(in.width, out.stroke.width);
        set_named(in.curve, out.stroke.curve, chart_curve_from_name, sink, "options.stroke.curve",
                  "curve");
        set_floats(in.dashArray, out.stroke.dash_array);
    }
    if (options.markers.has_value()) {
        const auto& in = *options.markers;
        set(in.size, out.markers.size);
        set_named(in.shape, out.markers.shape, chart_marker_shape_from_name, sink,
                  "options.markers.shape", "marker shape");
    }
    if (options.fill.has_value()) {
        const auto& in = *options.fill;
        set_named(in.type, out.fill.type, chart_fill_type_from_name, sink, "options.fill.type",
                  "fill type");
        set(in.opacity, out.fill.opacity);
    }
    if (options.theme.has_value()) {
        set_named(options.theme->mode, out.theme.mode, chart_theme_mode_from_name, sink,
                  "options.theme.mode", "theme mode");
    }
    if (options.animations.has_value()) {
        const auto& in = *options.animations;
        set(in.enabled, out.animations.enabled);
        set(in.speed, out.animations.speed_ms);
        set(in.delay, out.animations.delay_ms);
        set(in.gradually, out.animations.gradually);
        set(in.dynamic, out.animations.dynamic);
    }
    const auto convert_title = [&](const auto& title, ChartTitleOptions& to,
                                   std::string_view path) {
        if (!title.has_value()) {
            return;
        }
        to.text = title->text;
        set_named(title->align, to.align, chart_text_align_from_name, sink, path, "text alignment");
    };
    convert_title(options.title, out.title, "options.title.align");
    convert_title(options.subtitle, out.subtitle, "options.subtitle.align");
    if (options.colors.has_value()) {
        out.colors.reserve(options.colors->size());
        for (const std::string& text : *options.colors) {
            if (const auto color = chart_color_from_text(text)) {
                out.colors.push_back(*color);
            } else {
                sink.bad_name("options.colors", "colour", text);
            }
        }
    }
    return result;
}

} // namespace tessera::ui::chart
