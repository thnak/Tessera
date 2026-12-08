// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_bar_layout.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

using rendering::rhi::Rect;

bool valid(const ChartBarLayoutInput& in) noexcept {
    return in.categories > 0 && in.series > 0 && in.plot.width > 0.0f && in.plot.height > 0.0f &&
           std::isfinite(in.value_min) && std::isfinite(in.value_max) &&
           in.value_max > in.value_min;
}

bool vertical(const ChartBarLayoutInput& in) noexcept {
    return in.orientation == ChartBarOrientation::Vertical;
}

// A value's pixel along the value axis. Vertical grows upward (y down in pixels), horizontal
// grows rightward.
float value_pixel(const ChartBarLayoutInput& in, double v) noexcept {
    const double t =
        (std::clamp(v, in.value_min, in.value_max) - in.value_min) / (in.value_max - in.value_min);
    if (vertical(in)) {
        return in.plot.bottom() - static_cast<float>(t) * in.plot.height;
    }
    return in.plot.x + static_cast<float>(t) * in.plot.width;
}

double sample(const ChartBarLayoutInput& in, std::size_t s, std::size_t c) noexcept {
    const std::size_t i = s * in.categories + c;
    return i < in.values.size() ? in.values[i] : std::nan("");
}

} // namespace

ChartBand chart_category_band(const ChartBarLayoutInput& in, std::size_t category) noexcept {
    if (in.categories == 0) {
        return {};
    }
    const float extent = vertical(in) ? in.plot.width : in.plot.height;
    const float origin = vertical(in) ? in.plot.x : in.plot.y;
    const float size = extent / static_cast<float>(in.categories);
    return {origin + size * static_cast<float>(category), size};
}

std::vector<ChartBarRect> layout_bars(const ChartBarLayoutInput& in) {
    std::vector<ChartBarRect> out;
    if (!valid(in)) {
        return out;
    }
    out.reserve(in.categories * in.series);
    const double base = std::clamp(in.baseline, in.value_min, in.value_max);
    const float padding = std::clamp(in.category_padding, 0.0f, 0.95f);
    const float gap = std::clamp(in.group_gap, 0.0f, 0.95f);
    const bool grouped = in.mode == ChartBarMode::Grouped;

    for (std::size_t c = 0; c < in.categories; ++c) {
        const ChartBand band = chart_category_band(in, c);
        const float usable = band.size * (1.0f - padding);
        const float slot = grouped ? usable / static_cast<float>(in.series) : usable;
        const float bar = slot * (1.0f - (grouped ? gap : 0.0f));
        double total = 0.0;
        if (in.mode == ChartBarMode::Stacked100) {
            for (std::size_t s = 0; s < in.series; ++s) {
                const double v = sample(in, s, c);
                total += std::isfinite(v) ? std::abs(v) : 0.0;
            }
        }
        double pos_run = base;
        double neg_run = base;
        for (std::size_t s = 0; s < in.series; ++s) {
            const double value = sample(in, s, c);
            if (!std::isfinite(value)) {
                continue;
            }
            double from = base;
            double to = value;
            if (!grouped) {
                const double v = in.mode == ChartBarMode::Stacked100
                                     ? (total > 0.0 ? value / total : 0.0)
                                     : value;
                double& run = v >= 0.0 ? pos_run : neg_run;
                from = run;
                to = run + v;
                run = to;
            }
            const float cat_start =
                band.start + (band.size - usable) * 0.5f +
                (grouped ? slot * static_cast<float>(s) + (slot - bar) * 0.5f : 0.0f);
            const float a = value_pixel(in, from);
            const float b = value_pixel(in, to);
            const float lo = std::min(a, b);
            const float len = std::abs(a - b);
            ChartBarRect r;
            r.rect = vertical(in) ? Rect{cat_start, lo, bar, len} : Rect{lo, cat_start, len, bar};
            r.series = s;
            r.category = c;
            r.value = value;
            r.from = from;
            r.to = to;
            const float mid = cat_start + bar * 0.5f;
            r.anchor =
                vertical(in) ? rendering::path::PointF{mid, b} : rendering::path::PointF{b, mid};
            out.push_back(r);
        }
    }
    return out;
}

} // namespace tessera::ui::chart
