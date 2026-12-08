// SPDX-License-Identifier: MIT
//
// Names, labels, the text alternative and the data table of the polar charts (chart_polar.hpp).

#include "chart_polar_internal.hpp"
#include "tessera/ui/chart/chart_polar_draw.hpp"
#include "tessera/ui/chart/chart_text.hpp"

#include <format>

namespace tessera::ui::chart {

namespace {

std::string value_text(const ChartSpec& spec, double v) {
    return format_chart_label(v, spec.options.data_labels.format, 2);
}

std::string_view kind_name(ChartType type) noexcept {
    switch (type) {
    case ChartType::RadialBar:
        return "radial bar chart";
    case ChartType::Gauge:
        return "gauge chart";
    case ChartType::PolarArea:
        return "polar area chart";
    case ChartType::Radar:
        return "radar chart";
    case ChartType::Funnel:
        return "funnel chart";
    case ChartType::Pyramid:
        return "pyramid chart";
    default:
        return {};
    }
}

constexpr std::size_t kMaxDescribed = 200;

} // namespace

std::string polar_item_name(const ChartSpec& spec, std::size_t index) {
    const auto& names = spec.options.xaxis.categories;
    if (index < names.size() && !names[index].empty()) {
        return names[index];
    }
    return std::format("{} {}", spec.type == ChartType::Radar ? "Axis" : "Item", index + 1);
}

std::string polar_series_name(const ChartSpec& spec, std::size_t series) {
    if (series < spec.series.size() && !spec.series[series].name.empty()) {
        return spec.series[series].name;
    }
    return std::format("Series {}", series + 1);
}

std::string polar_mark_label(const ChartSpec& spec, const PolarLayout& layout, std::size_t mark) {
    if (mark >= layout.marks.size()) {
        return {};
    }
    const PolarMark& m = layout.marks[mark];
    const std::string v = value_text(spec, m.value);
    switch (spec.type) {
    case ChartType::Gauge:
        return std::format("{}: {}", polar_series_name(spec, 0), v);
    case ChartType::Radar:
        return std::format("{}, {}: {}", polar_series_name(spec, m.series),
                           polar_item_name(spec, m.index), v);
    case ChartType::PolarArea:
    case ChartType::Funnel:
    case ChartType::Pyramid: {
        double total = 0.0;
        for (const PolarMark& other : layout.marks) {
            total += other.hidden ? 0.0 : std::max(other.value, 0.0);
        }
        if (total > 0.0 && !m.hidden) {
            return std::format("{}: {} ({:.0f}%)", polar_item_name(spec, m.index), v,
                               100.0 * std::max(m.value, 0.0) / total);
        }
        return std::format("{}: {}", polar_item_name(spec, m.index), v);
    }
    default:
        return std::format("{}: {}", polar_item_name(spec, m.index), v);
    }
}

ChartTooltip polar_tooltip(const ChartSpec& spec, const PolarLayout& layout, std::size_t mark,
                           const OptionsChartPalette& pal) {
    ChartTooltip t;
    if (mark >= layout.marks.size()) {
        return t;
    }
    const PolarMark& m = layout.marks[mark];
    t.visible = true;
    t.position = m.anchor;
    const auto entry = [&](const PolarMark& source, std::string name) {
        ChartTooltipEntry e;
        e.series = source.series;
        e.index = source.index;
        e.series_name = std::move(name);
        e.value_text = value_text(spec, source.value);
        e.color = polar_mark_color(spec, pal, source);
        e.value = source.value;
        return e;
    };
    if (spec.type == ChartType::Radar) {
        t.title = polar_item_name(spec, m.index);
        for (std::size_t s = 0; s < layout.series_count; ++s) {
            const std::size_t at = s * layout.spokes + m.index;
            if (at < layout.marks.size() && !layout.marks[at].hidden) {
                t.entries.push_back(entry(layout.marks[at], polar_series_name(spec, s)));
            }
        }
    } else if (spec.type == ChartType::Gauge) {
        t.entries.push_back(entry(m, polar_series_name(spec, 0)));
    } else {
        t.title = spec.series.empty() ? std::string{} : spec.series.front().name;
        t.entries.push_back(entry(m, polar_item_name(spec, m.index)));
    }
    return t;
}

std::string describe_polar_chart(const ChartSpec& spec) {
    if (!is_polar_type(spec.type) || spec.series.empty()) {
        return {};
    }
    std::string text;
    if (!spec.options.title.text.empty()) {
        text = spec.options.title.text + ". ";
    }
    text += kind_name(spec.type);
    text += ": ";
    std::size_t listed = 0;
    std::size_t total = 0;
    const auto add = [&](const std::string& part) {
        ++total;
        if (listed >= kMaxDescribed) {
            return;
        }
        if (listed > 0) {
            text += ", ";
        }
        text += part;
        ++listed;
    };
    const PolarDataTable table = polar_data_table(spec);
    if (spec.type == ChartType::Radar) {
        for (std::size_t s = 0; s < spec.series.size(); ++s) {
            for (std::size_t r = 0; r < table.rows.size(); ++r) {
                add(std::format("{} {} {}", polar_series_name(spec, s), table.rows[r][0],
                                table.rows[r][s + 1]));
            }
        }
    } else if (spec.type == ChartType::Gauge) {
        const double lo = spec.options.polar.min.value_or(0.0);
        const double hi = spec.options.polar.max.value_or(100.0);
        add(std::format("{} {} of {} to {}", polar_series_name(spec, 0),
                        table.rows.empty() ? std::string{} : table.rows[0][1], value_text(spec, lo),
                        value_text(spec, hi)));
    } else {
        for (const auto& row : table.rows) {
            add(std::format("{} {}", row[0], row[1]));
        }
    }
    if (total > listed) {
        text += std::format(", and {} more", total - listed);
    }
    return text;
}

PolarDataTable polar_data_table(const ChartSpec& spec) {
    PolarDataTable t;
    if (!is_polar_type(spec.type) || spec.series.empty()) {
        return t;
    }
    if (spec.type == ChartType::Radar) {
        std::size_t spokes = spec.options.xaxis.categories.size();
        t.header.push_back("Axis");
        for (std::size_t s = 0; s < spec.series.size(); ++s) {
            spokes = std::max(spokes, spec.series[s].data.size());
            t.header.push_back(polar_series_name(spec, s));
        }
        spokes = std::min(spokes, kMaxPolarItems);
        for (std::size_t k = 0; k < spokes; ++k) {
            std::vector<std::string> row{polar_item_name(spec, k)};
            for (const ChartSeriesSpec& s : spec.series) {
                row.push_back(k < s.data.size() ? value_text(spec, s.data[k]) : std::string{});
            }
            t.rows.push_back(std::move(row));
        }
        return t;
    }
    const std::vector<double>& data = spec.series.front().data;
    if (spec.type == ChartType::Gauge) {
        t.header = {"Gauge", "Value"};
        if (!data.empty()) {
            t.rows.push_back({polar_series_name(spec, 0), value_text(spec, data.front())});
        }
        return t;
    }
    t.header = {"Item", polar_series_name(spec, 0)};
    const std::size_t n = std::min(data.size(), kMaxPolarItems);
    for (std::size_t i = 0; i < n; ++i) {
        t.rows.push_back({polar_item_name(spec, i), value_text(spec, data[i])});
    }
    return t;
}

} // namespace tessera::ui::chart
