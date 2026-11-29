// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/pie_chart.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::ui::chart {
namespace {

void validate(const PieChartConfig& c) {
    if (c.width == 0 || c.height == 0 || c.width > kMaxChartRasterWidth ||
        c.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(c.width) * c.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("pie chart raster size is zero or over the budget");
    }
    if (c.colors.empty()) {
        throw std::invalid_argument("pie chart needs at least one slice colour");
    }
    if (!std::isfinite(c.inner_ratio) || !std::isfinite(c.gap) || !std::isfinite(c.start_angle)) {
        throw std::invalid_argument("pie chart needs a finite ratio, gap and start angle");
    }
}

} // namespace

PieChartRaster::PieChartRaster(path::PathRasterizer& rasterizer, const PieChartConfig& config)
    : rasterizer_(&rasterizer),
      config_(config) {
    validate(config_);
    const auto w = static_cast<float>(config_.width);
    const auto h = static_cast<float>(config_.height);
    geometry_.center = {0.5f * w, 0.5f * h};
    geometry_.outer_radius = std::max(0.5f * std::min(w, h) - 1.0f, 1.0f);
    geometry_.inner_radius = geometry_.outer_radius * std::clamp(config_.inner_ratio, 0.0f, 0.99f);
    geometry_.start_angle = config_.start_angle;
    geometry_.gap = std::max(config_.gap, 0.0f);
    geometry_.clockwise = config_.clockwise;
    const std::size_t n = config_.colors.size();
    pixels_.resize(static_cast<std::size_t>(config_.width) * config_.height * 4U);
    slices_.resize(n);
    drawn_.assign(n, 0.0f);
    shapes_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        shapes_[i].path.fill_rule =
            geometry_.inner_radius > 0.0f ? path::FillRule::even_odd : path::FillRule::non_zero;
        shapes_[i].path.segments.reserve(32);
        shapes_[i].paint.fill = config_.colors[i];
    }
    invalid_ = true;
}

ChartRasterUpdate PieChartRaster::update(std::span<const float> values) {
    ChartRasterUpdate result;
    const std::size_t n = config_.colors.size();
    // Negative and non-finite values count as zero (chart_pie.hpp); compare the cleaned value so a
    // NaN does not look like a change on every call.
    const auto cleaned = [&](std::size_t i) {
        const float v = i < values.size() ? values[i] : 0.0f;
        return (std::isfinite(v) && v > 0.0f) ? v : 0.0f;
    };
    bool changed = invalid_ || !rendered_;
    for (std::size_t i = 0; i < n && !changed; ++i) {
        changed = cleaned(i) != drawn_[i];
    }
    if (!changed) {
        return result;
    }
    for (std::size_t i = 0; i < n; ++i) {
        drawn_[i] = cleaned(i);
    }
    (void)compute_pie_slices(drawn_, geometry_, slices_);
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        pixels_[i] = bg.r;
        pixels_[i + 1] = bg.g;
        pixels_[i + 2] = bg.b;
        pixels_[i + 3] = bg.a;
    }
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    result.changed = true;
    result.full = true;
    result.band_count = 1;
    result.bands[0] = ChartColumnBand{0, config_.width};
    for (std::size_t i = 0; i < n; ++i) {
        build_pie_slice_path(geometry_, slices_[i], shapes_[i].path);
        if (shapes_[i].path.segments.empty()) {
            continue; // a zero-sweep slice draws nothing
        }
        if (!rasterizer_->rasterize(std::span<const path::PathShape>(&shapes_[i], 1), target)
                 .has_value()) {
            result.failed = true;
        }
    }
    rendered_ = !result.failed;
    invalid_ = result.failed;
    return result;
}

std::optional<std::size_t> PieChartRaster::slice_at(path::PointF point) const noexcept {
    return pie_slice_at(geometry_, slices_, point);
}

} // namespace tessera::ui::chart
