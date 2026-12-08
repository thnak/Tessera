// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_annotation_layout.hpp"
#include "tessera/ui/chart/chart_composed.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cmath>
#include <format>

namespace tessera::ui::chart {
namespace {

constexpr std::size_t kMaxListedPoints = 200;

std::string value_text(double v) {
    return std::isfinite(v) ? std::format("{:g}", v) : std::string("no data");
}

} // namespace

std::string describe_options_chart(const ChartSpec& spec) {
    const ChartOptions& o = spec.options;
    std::string text;
    if (!o.title.text.empty()) {
        text = o.title.text + (o.subtitle.text.empty() ? "" : " - " + o.subtitle.text) + ". ";
    } else if (!o.subtitle.text.empty()) {
        text = o.subtitle.text + ". ";
    }
    const bool composed = chart_is_composed(spec);
    text += composed ? std::string("combination chart")
                     : std::format("{} chart", chart_type_name(spec.type));
    if (o.loading.enabled) {
        return text + ", " + o.loading.text;
    }
    if (spec.series.empty() || (o.no_data.enabled && !chart_has_data(spec))) {
        return text + ", " + (o.no_data.enabled ? o.no_data.text : std::string("no data"));
    }
    text += std::format(", {} series.", spec.series.size());
    std::size_t listed = 0;
    std::size_t total = 0;
    for (const ChartSeriesSpec& s : spec.series) {
        total += s.data.size() + s.points.size();
    }
    for (std::size_t i = 0; i < spec.series.size(); ++i) {
        const ChartSeriesSpec& s = spec.series[i];
        text += std::format(" {}:", s.name.empty() ? std::format("series {}", i + 1) : s.name);
        if (composed) {
            static constexpr const char* kKinds[] = {"columns", "line", "area"};
            text += std::format(" {}", kKinds[static_cast<int>(chart_series_kind(spec, i))]);
            if (chart_series_axis(spec, i) != 0) {
                text += std::format(" on y axis {}", chart_series_axis(spec, i) + 1);
            }
            text += ",";
        }
        bool first = true;
        const auto emit = [&](const std::string& item) {
            if (listed >= kMaxListedPoints) {
                return;
            }
            text += first ? " " : ", ";
            text += item;
            first = false;
            ++listed;
        };
        for (std::size_t c = 0; c < s.data.size(); ++c) {
            const auto& names = spec.options.xaxis.categories;
            const std::string name = c < names.size() ? names[c] : std::format("{}", c + 1);
            emit(name + " " + value_text(s.data[c]));
        }
        for (const ChartScatterPoint& p : s.points) {
            emit(std::isfinite(p.z) ? std::format("({}, {}, size {})", value_text(p.x),
                                                  value_text(p.y), value_text(p.z))
                                    : std::format("({}, {})", value_text(p.x), value_text(p.y)));
        }
        text += ";";
    }
    if (listed < total) {
        text += std::format(" and {} more.", total - listed);
    }
    if (!o.xaxis.title.text.empty()) {
        text += std::format(" X axis: {}.", o.xaxis.title.text);
    }
    if (!o.yaxis.title.text.empty()) {
        text += std::format(" Y axis: {}.", o.yaxis.title.text);
    }
    if (composed) {
        for (std::size_t a = 0; a < chart_axis_count(spec); ++a) {
            const ChartYAxisOptions& y = chart_y_axis_options(spec, a);
            if (a > 0 && !y.title.text.empty()) {
                text += std::format(" Y axis {}: {}.", a + 1, y.title.text);
            }
            if (y.scale == ChartAxisScale::Log) {
                text += a == 0 ? " The y axis is logarithmic."
                               : std::format(" Y axis {} is logarithmic.", a + 1);
            }
        }
    }
    return text + describe_chart_annotations(spec);
}

} // namespace tessera::ui::chart
