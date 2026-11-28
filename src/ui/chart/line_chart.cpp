// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/line_chart.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::ui::chart {
namespace {

// Pixels around a vertex that its stroke can reach: half the width, widened by the miter limit for
// miter joins, plus a pixel of antialiasing and a pixel of slack.
[[nodiscard]] std::int64_t stroke_reach(const path::StrokeStyle& stroke) noexcept {
    const float widen =
        stroke.join == path::LineJoin::miter ? std::max(stroke.miter_limit, 1.0f) : 1.0f;
    return static_cast<std::int64_t>(std::ceil(0.5f * stroke.width * widen)) + 2;
}

// A band is rasterized in chunks of this many columns, each with kEdgeMargin extra columns of
// scratch on both sides that are rasterized but never copied (see line_chart.hpp).
constexpr std::uint32_t kChunkColumns = 64;
constexpr std::uint32_t kEdgeMargin = 4;
constexpr std::uint32_t kScratchColumns = kChunkColumns + 2 * kEdgeMargin;

[[nodiscard]] std::size_t point_capacity(const LineChartConfig& config) noexcept {
    return decimated_capacity(static_cast<std::size_t>(kScratchColumns) +
                              2 * static_cast<std::size_t>(stroke_reach(config.stroke)) + 2);
}

void validate(const LineChartConfig& c) {
    if (c.width == 0 || c.height == 0 || c.width > kMaxChartRasterWidth ||
        c.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(c.width) * c.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("line chart raster size is zero or over the budget");
    }
    if (!std::isfinite(c.pixels_per_second) || !(c.pixels_per_second > 0.0) ||
        !std::isfinite(c.origin_time)) {
        throw std::invalid_argument("line chart needs a finite origin and a positive scale");
    }
    if (!std::isfinite(c.value_min) || !std::isfinite(c.value_max) ||
        !(c.value_max > c.value_min)) {
        throw std::invalid_argument("line chart needs a finite, non-empty value domain");
    }
    if (!std::isfinite(c.stroke.width) || !(c.stroke.width > 0.0f)) {
        throw std::invalid_argument("line chart needs a positive stroke width");
    }
}

[[nodiscard]] ChartYMap make_y_map(const LineChartConfig& c) noexcept {
    const float inset = std::ceil(0.5f * c.stroke.width);
    return ChartYMap{c.value_min, c.value_max, inset, static_cast<float>(c.height) - inset};
}

} // namespace

std::uint64_t LineChartRaster::budget_bytes(const LineChartConfig& config) {
    const std::uint64_t pixels = static_cast<std::uint64_t>(config.width) * 4ULL * config.height;
    const std::uint64_t scratch =
        static_cast<std::uint64_t>(kScratchColumns) * 4ULL * config.height;
    const std::uint64_t points = point_capacity(config);
    const std::uint64_t fill_segments = config.fill.has_value() ? points + 3 : 0;
    return pixels + scratch + points * sizeof(DecimatedPoint) +
           (points + 2 + fill_segments) * sizeof(path::PathSegment);
}

LineChartRaster::LineChartRaster(path::PathRasterizer& rasterizer, const LineChartConfig& config)
    : rasterizer_(&rasterizer),
      config_(config),
      map_{config.origin_time, config.pixels_per_second},
      y_map_(make_y_map(config)),
      reach_(stroke_reach(config.stroke)) {
    validate(config);
    pixels_.resize(static_cast<std::size_t>(stride_bytes()) * config_.height);
    scratch_.resize(static_cast<std::size_t>(kScratchColumns) * 4U * config_.height);
    clear_columns(0, config_.width);
    points_.resize(point_capacity(config_));
    shapes_[1].path.segments.reserve(points_.size() + 2);
    shapes_[1].paint.stroke = config_.stroke;
    if (config_.fill.has_value()) {
        shapes_[0].path.segments.reserve(points_.size() + 3);
        shapes_[0].paint.fill = config_.fill;
    }
}

bool LineChartRaster::set_value_range(float value_min, float value_max) noexcept {
    if (!std::isfinite(value_min) || !std::isfinite(value_max) || !(value_max > value_min)) {
        return false;
    }
    config_.value_min = value_min;
    config_.value_max = value_max;
    y_map_ = make_y_map(config_);
    invalid_ = true;
    return true;
}

void LineChartRaster::clear_columns(std::uint32_t x, std::uint32_t count) noexcept {
    const path::Rgba8 bg = config_.background;
    for (std::uint32_t row = 0; row < config_.height; ++row) {
        std::uint8_t* out = pixels_.data() + static_cast<std::size_t>(row) * stride_bytes() +
                            static_cast<std::size_t>(x) * 4U;
        for (std::uint32_t i = 0; i < count; ++i) {
            out[0] = bg.r;
            out[1] = bg.g;
            out[2] = bg.b;
            out[3] = bg.a;
            out += 4;
        }
    }
}

void LineChartRaster::fill_scratch() noexcept {
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < scratch_.size(); i += 4) {
        scratch_[i] = bg.r;
        scratch_[i + 1] = bg.g;
        scratch_[i + 2] = bg.b;
        scratch_[i + 3] = bg.a;
    }
}

void LineChartRaster::raster_physical(const ChartSeriesRing& ring, std::int64_t abs_start,
                                      std::uint32_t x, std::uint32_t count,
                                      ChartRasterUpdate& update) {
    constexpr std::uint32_t kScratchStride = kScratchColumns * 4U;
    for (std::uint32_t done = 0; done < count; done += kChunkColumns) {
        const std::uint32_t chunk = std::min(kChunkColumns, count - done);
        const std::int64_t first = abs_start + done;
        const std::int64_t scratch_first = first - kEdgeMargin;
        const std::uint32_t scratch_width = chunk + 2 * kEdgeMargin;
        fill_scratch();
        const SampleRange range = sample_range_for_columns(
            ring, map_, scratch_first - reach_, scratch_first + scratch_width - 1 + reach_);
        const std::size_t emitted = decimate_min_max(ring, map_, range, points_);
        stats_.points_emitted += emitted;
        if (emitted != 0) {
            build_polyline(std::span<const DecimatedPoint>(points_.data(), emitted),
                           static_cast<double>(scratch_first), y_map_, shapes_[1].path);
            const bool filled = config_.fill.has_value();
            if (filled) {
                build_area_polygon(std::span<const DecimatedPoint>(points_.data(), emitted),
                                   static_cast<double>(scratch_first), y_map_,
                                   static_cast<float>(config_.height), shapes_[0].path);
            }
            const path::RasterTarget target{
                std::span<std::uint8_t>(scratch_.data(), scratch_.size()), scratch_width,
                config_.height, kScratchStride};
            ++stats_.band_rasters;
            if (!rasterizer_
                     ->rasterize(std::span<const path::PathShape>(shapes_.data() + (filled ? 0 : 1),
                                                                  filled ? 2 : 1),
                                 target)
                     .has_value()) {
                ++stats_.failures;
                update.failed = true;
                invalid_ = true;
            }
        }
        for (std::uint32_t row = 0; row < config_.height; ++row) {
            std::copy_n(scratch_.data() + static_cast<std::size_t>(row) * kScratchStride +
                            static_cast<std::size_t>(kEdgeMargin) * 4U,
                        static_cast<std::size_t>(chunk) * 4U,
                        pixels_.data() + static_cast<std::size_t>(row) * stride_bytes() +
                            static_cast<std::size_t>(x + done) * 4U);
        }
    }
    stats_.columns_rasterized += count;
    if (!update.full && update.band_count < 2) {
        update.bands[update.band_count++] = ChartColumnBand{x, count};
    }
}

void LineChartRaster::raster_columns(std::int64_t first, std::int64_t end,
                                     ChartRasterUpdate& update, const ChartSeriesRing& ring) {
    if (end <= first) {
        return;
    }
    const auto width = static_cast<std::int64_t>(config_.width);
    const auto x = static_cast<std::uint32_t>(first % width);
    const auto total = static_cast<std::uint32_t>(end - first);
    const std::uint32_t head = std::min(total, config_.width - x);
    raster_physical(ring, first, x, head, update);
    if (head < total) {
        raster_physical(ring, first + head, 0, total - head, update);
    }
}

ChartRasterUpdate LineChartRaster::update(const ChartSeriesRing& ring) {
    ++stats_.updates;
    ChartRasterUpdate result;
    if (ring.empty()) {
        if (rendered_) {
            clear_columns(0, config_.width);
            left_ = 0;
            rendered_ = false;
            result.changed = result.full = true;
            result.band_count = 1;
            result.bands[0] = ChartColumnBand{0, config_.width};
        }
        return result;
    }
    const double newest = ring.newest().timestamp;
    const double oldest = ring.oldest().timestamp;
    const std::int64_t newest_column = map_.column(newest);
    const auto width = static_cast<std::int64_t>(config_.width);
    const std::int64_t new_left = std::max<std::int64_t>(0, newest_column - width + 1);

    bool full = !rendered_ || invalid_;
    if (!full) {
        if (newest == rendered_newest_ts_ && oldest == rendered_oldest_ts_) {
            return result;
        }
        if (newest < rendered_newest_ts_ || oldest > rendered_newest_ts_ ||
            new_left - left_ >= width || rendered_newest_column_ + 1 < new_left) {
            full = true;
        } else if (oldest != rendered_oldest_ts_ && map_.column(oldest) > new_left) {
            full = true;
            ++stats_.truncation_rasters;
        }
    }

    result.changed = true;
    if (full) {
        ++stats_.full_rasters;
        result.full = true;
        clear_columns(0, config_.width);
        left_ = new_left;
        raster_columns(left_, newest_column + 1, result, ring);
        result.band_count = 1;
        result.bands[0] = ChartColumnBand{0, config_.width};
    } else {
        left_ = new_left;
        raster_columns(std::max(left_, rendered_newest_column_ - reach_), newest_column + 1, result,
                       ring);
    }
    rendered_ = !result.failed;
    if (!result.failed) {
        invalid_ = false; // a completed redraw satisfies invalidate(); only a failure keeps it set
    }
    rendered_newest_ts_ = newest;
    rendered_oldest_ts_ = oldest;
    rendered_newest_column_ = newest_column;
    return result;
}

} // namespace tessera::ui::chart
