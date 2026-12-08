// SPDX-License-Identifier: MIT
//
// The specs of the polar golden panels (chart_polar_golden_tests.cpp): small, fixed data so the
// goldens are deterministic. Light and dark share the data and differ by theme mode only.

#pragma once

#include "tessera/ui/chart/chart_options.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::test::chart_polar_golden {

namespace chart = tessera::ui::chart;

inline chart::ChartSpec mk(chart::ChartType type, std::vector<std::vector<double>> series,
                           std::vector<std::string> categories,
                           std::vector<std::string> names = {}) {
    chart::ChartSpec s;
    s.type = type;
    for (std::size_t i = 0; i < series.size(); ++i) {
        chart::ChartSeriesSpec c;
        c.name = i < names.size() ? names[i] : "Series " + std::to_string(i + 1);
        c.data = std::move(series[i]);
        s.series.push_back(std::move(c));
    }
    s.options.xaxis.categories = std::move(categories);
    return s;
}

inline chart::ChartSpec themed(chart::ChartSpec s, bool dark) {
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

inline chart::ChartSpec radial(bool dark = false) {
    chart::ChartSpec s = mk(chart::ChartType::RadialBar, {{82, 64, 38}},
                            {"Cardio", "Strength", "Mobility"}, {"Training"});
    s.options.data_labels.enabled = true;
    s.options.data_labels.format.number.suffix = "%";
    s.options.title.text = "Weekly goals";
    return themed(s, dark);
}

inline chart::ChartSpec radial_dial(bool dark = false) {
    chart::ChartSpec s = mk(chart::ChartType::RadialBar, {{70, 45}}, {"Disk", "Memory"});
    s.options.polar.start_angle = -135.0f;
    s.options.polar.end_angle = 135.0f;
    s.options.polar.hollow_ratio = 0.45f;
    s.options.polar.rounded_caps = true;
    s.options.polar.ring_gap = 0.35f;
    s.options.legend.position = chart::ChartLegendPosition::Right;
    return themed(s, dark);
}

inline chart::ChartSpec gauge(bool dark = false) {
    chart::ChartSpec s = mk(chart::ChartType::Gauge, {{72}}, {}, {"Speed"});
    s.options.polar.thresholds = {
        {40.0, {70, 170, 120, 255}}, {75.0, {240, 170, 50, 255}}, {100.0, {220, 70, 80, 255}}};
    s.options.polar.rounded_caps = true;
    s.options.data_labels.enabled = true;
    s.options.data_labels.format.number.suffix = " km/h";
    return themed(s, dark);
}

inline chart::ChartSpec polar_area(bool dark = false) {
    chart::ChartSpec s = mk(chart::ChartType::PolarArea, {{42, 30, 55, 18, 36, 25}},
                            {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat"}, {"Visits"});
    s.options.data_labels.enabled = true;
    s.options.legend.position = chart::ChartLegendPosition::Right;
    return themed(s, dark);
}

inline chart::ChartSpec radar(bool dark = false, bool lines = false) {
    chart::ChartSpec s =
        mk(chart::ChartType::Radar, {{80, 55, 70, 40, 65, 50}, {50, 75, 45, 80, 35, 60}},
           {"Speed", "Power", "Range", "Armor", "Agility", "Cost"}, {"Falcon", "Bison"});
    s.options.markers.size = 3.0f;
    if (lines) {
        s.options.polar.filled = false;
        s.options.polar.circular_grid = true;
        s.options.stroke.dash_array = {6.0f, 4.0f};
        s.options.polar.rings = 4;
    }
    return themed(s, dark);
}

inline chart::ChartSpec funnel(bool dark = false, bool trapezoids = false) {
    chart::ChartSpec s = mk(chart::ChartType::Funnel, {{1200, 860, 540, 310, 120}},
                            {"Visited", "Signed up", "Trialled", "Paid", "Renewed"}, {"Users"});
    s.options.data_labels.enabled = true;
    s.options.data_labels.format.number.thousands = true;
    s.options.legend.show = false;
    if (trapezoids) {
        s.options.polar.funnel_style = chart::ChartFunnelStyle::Trapezoids;
    }
    return themed(s, dark);
}

inline chart::ChartSpec pyramid(bool dark = false) {
    chart::ChartSpec s = mk(chart::ChartType::Pyramid, {{12, 28, 46, 70}},
                            {"Leaders", "Managers", "Engineers", "Support"}, {"Staff"});
    s.options.data_labels.enabled = true;
    s.options.legend.show = false;
    return themed(s, dark);
}

} // namespace tessera::test::chart_polar_golden
