// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/sparkline.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace tessera::ui::chart {
namespace {

constexpr float kCircleKappa = 0.5522847498f;

[[nodiscard]] std::size_t point_capacity(const SparklineConfig& config) noexcept {
    return decimated_capacity(static_cast<std::size_t>(config.width) + 2);
}

void validate(const SparklineConfig& c) {
    if (c.width == 0 || c.height == 0 || c.width > kMaxChartRasterWidth ||
        c.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(c.width) * c.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("sparkline raster size is zero or over the budget");
    }
    if (!std::isfinite(c.padding) || c.padding < 0.0f ||
        2.0f * c.padding >= static_cast<float>(std::min(c.width, c.height))) {
        throw std::invalid_argument("sparkline padding must leave a plot area");
    }
    if (!std::isfinite(c.stroke.width) || !(c.stroke.width > 0.0f) ||
        !std::isfinite(c.dot_radius) || !(c.dot_radius > 0.0f)) {
        throw std::invalid_argument("sparkline needs a positive stroke width and dot radius");
    }
}

// A filled circle as four cubic quarter arcs (the arc model of chart-node-v1.md section 11).
void build_dot(path::Path& out, float cx, float cy, float r) {
    const float k = kCircleKappa * r;
    out.segments.clear();
    const auto add = [&](path::SegmentKind kind, path::PointF a, path::PointF b, path::PointF c) {
        out.segments.push_back({kind, a, b, c});
    };
    add(path::SegmentKind::move_to, {cx + r, cy}, {}, {});
    add(path::SegmentKind::cubic_to, {cx + r, cy + k}, {cx + k, cy + r}, {cx, cy + r});
    add(path::SegmentKind::cubic_to, {cx - k, cy + r}, {cx - r, cy + k}, {cx - r, cy});
    add(path::SegmentKind::cubic_to, {cx - r, cy - k}, {cx - k, cy - r}, {cx, cy - r});
    add(path::SegmentKind::cubic_to, {cx + k, cy - r}, {cx + r, cy - k}, {cx + r, cy});
    add(path::SegmentKind::close, {}, {}, {});
}

} // namespace

std::uint64_t SparklineRaster::budget_bytes(const SparklineConfig& config) {
    const std::uint64_t points = point_capacity(config);
    return static_cast<std::uint64_t>(config.width) * config.height * 4ULL +
           points * sizeof(DecimatedPoint) + (points + 2) * sizeof(path::PathSegment) +
           6ULL * sizeof(path::PathSegment);
}

SparklineRaster::SparklineRaster(path::PathRasterizer& rasterizer, const SparklineConfig& config)
    : rasterizer_(&rasterizer),
      config_(config) {
    validate(config);
    pixels_.resize(static_cast<std::size_t>(config_.width) * config_.height * 4U);
    clear();
    points_.resize(point_capacity(config_));
    shapes_[0].path.segments.reserve(points_.size() + 2);
    shapes_[0].paint.stroke = config_.stroke;
    shapes_[1].path.segments.reserve(6);
    shapes_[1].paint.fill = config_.stroke.color;
}

void SparklineRaster::clear() noexcept {
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        pixels_[i] = bg.r;
        pixels_[i + 1] = bg.g;
        pixels_[i + 2] = bg.b;
        pixels_[i + 3] = bg.a;
    }
}

ChartRasterUpdate SparklineRaster::update(const ChartSeriesRing& ring) {
    ++stats_.updates;
    ChartRasterUpdate result;
    const bool empty = ring.empty();
    if (!invalid_ && rendered_ &&
        (empty ? rendered_size_ == 0
               : rendered_size_ == ring.size() && ring.newest().timestamp == rendered_newest_ts_ &&
                     ring.oldest().timestamp == rendered_oldest_ts_)) {
        return result;
    }
    if (empty && !rendered_ && !invalid_) {
        return result;
    }
    clear();
    result.changed = result.full = true;
    result.band_count = 1;
    result.bands[0] = ChartColumnBand{0, config_.width};
    rendered_ = true;
    invalid_ = false;
    rendered_size_ = ring.size();
    if (empty) {
        return result;
    }
    const double newest = ring.newest().timestamp;
    const double oldest = ring.oldest().timestamp;
    rendered_newest_ts_ = newest;
    rendered_oldest_ts_ = oldest;

    const float pad = config_.padding;
    const auto plot_w = static_cast<double>(config_.width) - 2.0 * pad;
    const double span = newest - oldest;
    const ChartColumnMap map{oldest, span > 0.0 ? plot_w / span : 1.0};
    const std::size_t emitted = decimate_min_max(ring, map, SampleRange{0, ring.size()}, points_);
    stats_.points_emitted += emitted;

    float vmin = 0.0f;
    float vmax = 0.0f;
    for (std::size_t i = 0; i < emitted; ++i) {
        vmin = i == 0 ? points_[i].value : std::min(vmin, points_[i].value);
        vmax = i == 0 ? points_[i].value : std::max(vmax, points_[i].value);
    }
    if (emitted == 0) {
        return result;
    }
    if (!(vmax > vmin)) {
        vmin -= 0.5f;
        vmax += 0.5f;
    }
    const ChartYMap y_map{vmin, vmax, pad, static_cast<float>(config_.height) - pad};
    // Timestamps strictly increase, so a zero span means one sample: it has no x extent, centre it.
    const bool single = !(span > 0.0);
    build_polyline(std::span<const DecimatedPoint>(points_.data(), emitted),
                   single ? -(pad + 0.5 * plot_w) : -static_cast<double>(pad), y_map,
                   shapes_[0].path);
    std::size_t shape_count = 1;
    if (config_.end_dot) {
        const auto cx = static_cast<float>(pad + (single ? 0.5 * plot_w : plot_w));
        build_dot(shapes_[1].path, cx, y_map.y(ring.newest().value), config_.dot_radius);
        shape_count = 2;
    }
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    if (!rasterizer_
             ->rasterize(std::span<const path::PathShape>(shapes_.data(), shape_count), target)
             .has_value()) {
        ++stats_.failures;
        result.failed = true;
        invalid_ = true;
    }
    ++stats_.rasters;
    return result;
}

} // namespace tessera::ui::chart
