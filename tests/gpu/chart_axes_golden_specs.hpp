// SPDX-License-Identifier: MIT
//
// The chart specs of the axes and composition goldens (chart_axes_golden_tests.cpp): one builder
// per panel chart, each taking the theme so the light and dark sheets share the data.

#pragma once

#include "tessera/ui/chart/chart_options.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chart_axes_specs {

namespace chart = tessera::ui::chart;

inline chart::ChartSpec themed(chart::ChartSpec s, bool dark) {
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

inline chart::ChartSeriesSpec series(std::string name, std::vector<double> data,
                                     std::optional<chart::ChartType> type = std::nullopt,
                                     std::size_t axis = 0) {
    chart::ChartSeriesSpec s;
    s.name = std::move(name);
    s.data = std::move(data);
    s.type = type;
    s.y_axis = axis;
    return s;
}

inline std::vector<std::string> months(std::size_t n) {
    static const std::vector<std::string> kNames{"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return {kNames.begin(), kNames.begin() + static_cast<std::ptrdiff_t>(n)};
}

inline chart::ChartSpec log_line(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Line;
    s.options.xaxis.categories = months(6);
    s.series = {series("Requests", {12, 85, 640, 4100, 28000, 130000})};
    s.options.yaxis.scale = chart::ChartAxisScale::Log;
    s.options.markers.size = 3.5f;
    s.options.stroke.width = 2.5f;
    s.options.stroke.curve = chart::ChartCurve::Smooth;
    s.options.title.text = "Requests per minute";
    s.options.subtitle.text = "logarithmic axis";
    s.options.legend.show = false;
    return themed(s, dark);
}

inline chart::ChartSpec reversed_bars(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.series = {series("Depth", {18, 32, 25, 41})};
    s.options.yaxis.reversed = true;
    s.options.bar.border_radius = 4.0f;
    s.options.title.text = "Depth by quarter";
    s.options.subtitle.text = "reversed axis";
    s.options.legend.show = false;
    return themed(s, dark);
}

inline chart::ChartSpec opposite_line(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Line;
    s.options.xaxis.categories = months(6);
    s.series = {series("Load", {42, 55, 48, 71, 66, 80}), series("Cap", {60, 60, 62, 64, 70, 72})};
    s.options.yaxis.opposite = true;
    s.options.yaxis.title.text = "Percent";
    s.options.stroke.width = 2.5f;
    s.options.title.text = "Load against capacity";
    s.options.subtitle.text = "opposite axis";
    return themed(s, dark);
}

inline chart::ChartSpec combo(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = months(6);
    s.series = {series("Revenue", {120, 150, 135, 180, 165, 210}),
                series("Margin", {14, 18, 15, 22, 20, 25}, chart::ChartType::Line, 1),
                series("Trend", {100, 115, 130, 150, 160, 185}, chart::ChartType::Area)};
    s.options.extra_yaxes.resize(1);
    s.options.extra_yaxes[0].opposite = true;
    s.options.extra_yaxes[0].title.text = "Margin";
    s.options.extra_yaxes[0].labels.format.number.suffix = "%";
    s.options.yaxis.title.text = "Revenue";
    s.options.yaxis.labels.format.number.prefix = "$";
    s.options.markers.size = 4.0f;
    s.options.stroke.width = 2.5f;
    s.options.stroke.curve = chart::ChartCurve::Smooth;
    s.options.bar.border_radius = 3.0f;
    s.options.title.text = "Revenue and margin";
    s.options.subtitle.text = "columns, area and line on two axes";
    return themed(s, dark);
}

inline chart::ChartSpec stacked_mixed(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = months(5);
    s.options.bar.stacked = true;
    s.series = {series("Web", {40, 55, 48, 62, 58}), series("Store", {25, 30, 28, 35, 33}),
                series("Share", {38, 41, 40, 47, 45}, chart::ChartType::Line, 1)};
    s.options.extra_yaxes.resize(1);
    s.options.extra_yaxes[0].opposite = true;
    s.options.extra_yaxes[0].min = 0.0;
    s.options.extra_yaxes[0].max = 100.0;
    s.options.markers.size = 4.0f;
    s.options.stroke.width = 2.5f;
    s.options.title.text = "Stacked columns and a line";
    return themed(s, dark);
}

inline chart::ChartSpec stacked_areas(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Area;
    s.options.xaxis.categories = months(6);
    s.options.area_stacked = true;
    s.options.stroke.width = 2.0f;
    s.options.stroke.curve = chart::ChartCurve::Smooth;
    s.options.fill.opacity = 0.55f;
    s.series = {series("A", {20, 28, 24, 32, 30, 38}), series("B", {12, 15, 18, 16, 22, 20}),
                series("C", {8, 10, 9, 14, 12, 16})};
    s.options.title.text = "Stacked areas";
    return themed(s, dark);
}

inline chart::ChartSpec rtl_area(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Area;
    s.options.xaxis.categories = months(6);
    s.options.xaxis.reversed = true;
    s.options.xaxis.opposite = true;
    s.options.xaxis.tick_placement = chart::ChartTickPlacement::On;
    s.options.yaxis.opposite = true;
    s.options.fill.type = chart::ChartFillType::Gradient;
    s.options.stroke.width = 2.5f;
    s.series = {series("Signups", {30, 44, 38, 61, 55, 72})};
    s.options.title.text = "Reversed, opposite, On";
    s.options.legend.show = false;
    return themed(s, dark);
}

inline chart::ChartSpec point_colors(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = {"Mon", "Tue", "Wed", "Thu", "Fri"};
    s.series = {series("Sales", {32, 45, 28, 51, 39})};
    s.series[0].point_colors = {{239, 68, 68, 255},
                                {245, 158, 11, 255},
                                {34, 197, 94, 255},
                                {59, 130, 246, 255},
                                {168, 85, 247, 255}};
    s.options.bar.border_radius = 4.0f;
    s.options.title.text = "Per-point colours";
    s.options.legend.show = false;
    return themed(s, dark);
}

inline chart::ChartSpec distributed(bool dark) {
    chart::ChartSpec s = point_colors(dark);
    s.series[0].point_colors.clear();
    s.options.bar.distributed = true;
    s.options.title.text = "Distributed colours";
    return s;
}

inline chart::ChartSpec fill_options(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.series = {series("Plan", {40, 52, 47, 60}), series("Actual", {35, 58, 41, 66}),
                series("Gap", {14, 18, 16, 20}, chart::ChartType::Area)};
    s.options.fill.colors = {{14, 165, 233, 255}, {16, 185, 129, 255}, {244, 63, 94, 255}};
    s.options.fill.opacities = {0.45f, 0.9f, 1.0f};
    s.options.stroke.width = 2.0f;
    s.options.title.text = "Solid fill options";
    return themed(s, dark);
}

inline chart::ChartSpec monochrome_bars(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = months(5);
    s.options.bar.stacked = true;
    s.series = {series("One", {30, 36, 33, 42, 38}), series("Two", {22, 25, 28, 24, 30}),
                series("Three", {15, 18, 14, 20, 17}), series("Four", {8, 10, 12, 9, 11})};
    s.options.theme.monochrome.enabled = true;
    s.options.theme.monochrome.steps = 4;
    s.options.title.text = "Monochrome stack";
    return themed(s, dark);
}

inline chart::ChartSpec monochrome_mixed(bool dark) {
    chart::ChartSpec s = combo(dark);
    s.options.theme.monochrome.enabled = true;
    s.options.theme.monochrome.steps = 3;
    s.options.title.text = "Monochrome mixed";
    s.options.subtitle.text = {};
    return s;
}

inline chart::ChartSpec crosshair_chart(chart::ChartSpec s) {
    s.options.xaxis.crosshair.enabled = true;
    s.options.yaxis.crosshair.enabled = true;
    s.options.tooltip.shared = true;
    return s;
}

} // namespace chart_axes_specs
