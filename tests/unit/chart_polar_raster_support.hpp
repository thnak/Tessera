// SPDX-License-Identifier: MIT
//
// Shared fixtures of the polar raster tests (chart_polar_anim, chart_polar_ui): spec builders, the
// raster config, and a frame fingerprint taken through a recording rasterizer.

#pragma once

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/polar_chart.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace tessera::test::chart_polar_raster {

using namespace tessera::ui::chart;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::fingerprint;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::linear_animations;
using tessera::test::chart_anim::near;
using tessera::test::chart_anim::RecordingRasterizer;
namespace rp = tessera::rendering::path;

inline constexpr std::uint32_t kSize = 160;

inline ChartSpec make(ChartType type, std::vector<std::vector<double>> series,
                      std::vector<std::string> categories = {}, bool animated = true) {
    ChartSpec s;
    s.type = type;
    for (std::size_t i = 0; i < series.size(); ++i) {
        ChartSeriesSpec c;
        c.name = "S" + std::to_string(i + 1);
        c.data = std::move(series[i]);
        s.series.push_back(std::move(c));
    }
    s.options.xaxis.categories = std::move(categories);
    s.options.animations = animated ? linear_animations() : chart_animations_off();
    return s;
}

inline ChartSpec sample(ChartType type, bool animated = true) {
    switch (type) {
    case ChartType::Gauge:
        return make(type, {{72}}, {}, animated);
    case ChartType::Radar:
        return make(type, {{10, 30, 20, 40, 25}, {30, 10, 35, 15, 20}},
                    {"Speed", "Power", "Range", "Armor", "Cost"}, animated);
    case ChartType::RadialBar:
        return make(type, {{80, 55, 30}}, {"A", "B", "C"}, animated);
    default:
        return make(type, {{40, 25, 20, 10}}, {"A", "B", "C", "D"}, animated);
    }
}

inline PolarChartConfig config(ChartSpec spec, const ChartTextBackend* text = nullptr) {
    PolarChartConfig c;
    c.width = kSize;
    c.height = kSize;
    c.spec = std::move(spec);
    c.text = {text, 1.0f};
    return c;
}

inline std::vector<float> frame(PolarChartRaster& raster, RecordingRasterizer& rec) {
    rec.clear();
    raster.invalidate();
    (void)raster.update();
    return fingerprint(rec.drawn);
}

inline constexpr ChartType kAll[] = {ChartType::RadialBar, ChartType::Gauge,  ChartType::PolarArea,
                                     ChartType::Radar,     ChartType::Funnel, ChartType::Pyramid};

} // namespace tessera::test::chart_polar_raster
