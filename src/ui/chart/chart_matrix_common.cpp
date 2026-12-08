// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_matrix_common.hpp"
#include "tessera/ui/chart/chart_text.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

path::Rgba8 matrix_mix(path::Rgba8 a, path::Rgba8 b, float t) noexcept {
    const float k = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f;
    const auto mix = [k](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(std::lround(
            static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * k));
    };
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a)};
}

float matrix_luminance(path::Rgba8 c) noexcept {
    return (0.2126f * static_cast<float>(c.r) + 0.7152f * static_cast<float>(c.g) +
            0.0722f * static_cast<float>(c.b)) /
           255.0f;
}

path::Rgba8 matrix_contrast(path::Rgba8 background) noexcept {
    return matrix_luminance(background) > 0.55f ? path::Rgba8{20, 24, 31, 255}
                                                : path::Rgba8{245, 247, 250, 255};
}

std::string matrix_percent(double percent) {
    ChartNumberFormat f;
    f.decimals = 1;
    return format_chart_number(percent, f, 1);
}

path::Rgba8 matrix_with_opacity(path::Rgba8 c, float opacity) noexcept {
    const float keep = std::isfinite(opacity) ? std::clamp(opacity, 0.0f, 1.0f) : 1.0f;
    c.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(c.a) * keep));
    return c;
}

} // namespace tessera::ui::chart
