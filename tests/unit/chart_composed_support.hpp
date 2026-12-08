// SPDX-License-Identifier: MIT
//
// Shared fixtures of the composed chart tests (chart_composed, chart_composed_anim,
// chart_composed_interact, chart_sync): the block-font text context, a mixed column, line and area
// spec with two value axes, and small scene queries.

#pragma once

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_composed.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace tessera::test::composed {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::test::chart_fill::expect;
using tessera::test::chart_fill::near;

inline int finish(const char* name) {
    if (tessera::test::chart_fill::g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", tessera::test::chart_fill::g_failures);
        return 1;
    }
    std::printf("%s: ok\n", name);
    return 0;
}

inline const tessera::test::chart_text::BlockBackend& backend() {
    static const tessera::test::chart_text::BlockBackend b;
    return b;
}

inline chart::ChartTextContext text_context(float scale = 1.0f) {
    return {&backend(), scale};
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

// Revenue as columns and a trend area on axis 0, a margin line on axis 1 (right side, own scale).
inline chart::ChartSpec combo() {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.series = {series("Revenue", {100, 150, 120, 180}),
                series("Margin", {12, 18, 15, 22}, chart::ChartType::Line, 1),
                series("Trend", {90, 110, 130, 150}, chart::ChartType::Area)};
    s.options.extra_yaxes.resize(1);
    s.options.extra_yaxes[0].opposite = true;
    s.options.extra_yaxes[0].title.text = "Margin %";
    s.options.yaxis.title.text = "Revenue";
    return s;
}

inline chart::ChartSpec plain_line(std::vector<double> data) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Line;
    for (std::size_t i = 0; i < data.size(); ++i) {
        s.options.xaxis.categories.push_back(std::string(1, static_cast<char>('A' + i)));
    }
    s.series = {series("S", std::move(data))};
    return s;
}

inline chart::OptionsChartScene scene_of(const chart::ChartSpec& spec, std::uint32_t w = 400,
                                         std::uint32_t h = 300, bool with_text = false) {
    const chart::ChartTextContext ctx = text_context();
    return chart::build_options_chart_scene(spec, w, h, with_text ? &ctx : nullptr);
}

// The y pixel of `value` on axis `axis` of a vertical composed scene.
inline float y_of(const chart::OptionsChartScene& scene, std::size_t axis, double value) {
    return scene.plot.bottom() -
           static_cast<float>(scene.axes[axis].fraction(value)) * scene.plot.height;
}

inline bool has_fill(const chart::OptionsChartScene& scene, path::Rgba8 c) {
    for (const path::PathShape& s : scene.shapes) {
        if (s.paint.fill && s.paint.fill->r == c.r && s.paint.fill->g == c.g &&
            s.paint.fill->b == c.b && s.paint.fill->a == c.a && !s.path.segments.empty()) {
            return true;
        }
    }
    return false;
}

inline bool has_diagnostic(const std::vector<chart::ChartDiagnostic>& d, const char* code,
                           chart::ChartDiagnosticSeverity severity) {
    for (const chart::ChartDiagnostic& x : d) {
        if (x.code == code && x.severity == severity) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::test::composed
