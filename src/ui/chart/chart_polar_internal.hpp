// SPDX-License-Identifier: MIT
//
// Private helpers shared by the polar chart translation units (chart_polar_layout.cpp,
// chart_polar_stack.cpp, chart_polar_text.cpp, chart_polar_options.cpp). Not installed, not public
// API.

#pragma once

#include "tessera/ui/chart/chart_polar.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace tessera::ui::chart::detail {

inline constexpr float kPolarDegToRad = kPolarPi / 180.0f;
// 12 o'clock in screen angles.
inline constexpr float kPolarTop = -kPolarPi * 0.5f;

[[nodiscard]] inline bool polar_is_hidden(std::span<const bool> hidden, std::size_t i) noexcept {
    return i < hidden.size() && hidden[i];
}

[[nodiscard]] inline rendering::path::PointF polar_point(rendering::path::PointF center, float r,
                                                         float angle) noexcept {
    return {center.x + r * std::cos(angle), center.y + r * std::sin(angle)};
}

// The points of series[0] as sizes: a non-finite value is 0 (a gap), a negative one is 0 when
// `clamp_negative`. `raw` keeps the finite value as given (0 for a gap). At most kMaxPolarItems.
struct PolarValues {
    std::vector<double> size;
    std::vector<double> raw;
};
[[nodiscard]] PolarValues polar_point_values(const ChartSpec& spec, bool clamp_negative);

// The unit-radius bounding box of a ring segment's outer arc from a0 to a1.
struct PolarUnitBox {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
};

[[nodiscard]] inline PolarUnitBox polar_arc_box(float a0, float a1, float inner) {
    PolarUnitBox b{std::cos(a0), std::sin(a0), std::cos(a0), std::sin(a0)};
    const auto add = [&](float x, float y) {
        b.x0 = std::min(b.x0, x);
        b.x1 = std::max(b.x1, x);
        b.y0 = std::min(b.y0, y);
        b.y1 = std::max(b.y1, y);
    };
    add(std::cos(a1), std::sin(a1));
    add(inner * std::cos(a0), inner * std::sin(a0));
    add(inner * std::cos(a1), inner * std::sin(a1));
    // The quadrant extremes inside the sweep.
    const float lo = std::min(a0, a1);
    const float hi = std::max(a0, a1);
    const float first = std::ceil(lo / (kPolarPi * 0.5f)) * (kPolarPi * 0.5f);
    for (float a = first; a <= hi + 1e-5f; a += kPolarPi * 0.5f) {
        add(std::cos(a), std::sin(a));
    }
    return b;
}


// Funnel and pyramid, in chart_polar_stack.cpp.
void layout_polar_stack(PolarLayout& layout, const ChartSpec& spec,
                        const PolarLayoutParams& params);

} // namespace tessera::ui::chart::detail
