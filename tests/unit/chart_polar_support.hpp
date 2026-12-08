// SPDX-License-Identifier: MIT
//
// Shared fixtures of the polar chart unit tests (chart_polar, chart_polar_draw, chart_polar_text):
// spec and parameter builders and two predicates.

#pragma once

#include "chart_anim_support.hpp"
#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_polar.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace tessera::test::chart_polar {

using namespace tessera::ui::chart;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;
namespace fill = tessera::test::chart_fill;
namespace rp = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

inline constexpr double kPi = 3.14159265358979323846;

inline ChartSpec make(ChartType type, std::vector<std::vector<double>> series,
                      std::vector<std::string> categories = {}) {
    ChartSpec s;
    s.type = type;
    for (std::size_t i = 0; i < series.size(); ++i) {
        ChartSeriesSpec c;
        c.name = "S" + std::to_string(i + 1);
        c.data = std::move(series[i]);
        s.series.push_back(std::move(c));
    }
    s.options.xaxis.categories = std::move(categories);
    return s;
}

inline PolarLayoutParams params(float w = 200.0f, float h = 200.0f) {
    PolarLayoutParams p;
    p.plot = {0.0f, 0.0f, w, h};
    return p;
}

inline bool has_code(const std::vector<ChartDiagnostic>& d, const char* code,
                     ChartDiagnosticSeverity severity = ChartDiagnosticSeverity::Error) {
    return std::ranges::any_of(
        d, [&](const ChartDiagnostic& x) { return x.code == code && x.severity == severity; });
}

inline bool finite_marks(const PolarLayout& l) {
    return std::ranges::all_of(l.marks, [](const PolarMark& m) {
        return std::isfinite(m.a0) && std::isfinite(m.a1) && std::isfinite(m.r_in) &&
               std::isfinite(m.r_out) && std::isfinite(m.rect.x) && std::isfinite(m.rect.width) &&
               std::isfinite(m.rect.height) && std::isfinite(m.bottom_half) &&
               std::isfinite(m.anchor.x) && std::isfinite(m.anchor.y);
    });
}

} // namespace tessera::test::chart_polar
